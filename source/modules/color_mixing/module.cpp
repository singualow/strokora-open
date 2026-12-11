#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/configurable.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "modules/brush_controls/contract.h"
#include "modules/color_mixing/contract.h"
#include "runtime/game/contract/ui.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/controls.h"
#include "modules/color_mixing/internal.h"
#include "modules/lobby_fullscreen/contract.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

std::atomic<bool> colorManagementEnabled{false};
class ColorMixingPlugin;
ColorMixingPlugin* pickerOwner = nullptr;

class ColorMixingPlugin final : public GameModule {
public:
    explicit ColorMixingPlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Palette>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _frame(context.service<Capabilities::Ui>()),
          _rightClick(context.service<Capabilities::Ui>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) { pickerOwner = this; }

    ~ColorMixingPlugin() override {
        if (pickerOwner == this)
            pickerOwner = nullptr;
    }

    void suspendPicking() noexcept {
        _fullscreenSuspended = true;
        _awaitPickRelease.store(true, std::memory_order_release);
        clearGesture();
        _rightClick.reserveRightClick(RightClickReservation::ColorPicker, false);
        exitOptimizedDropper();
    }

    std::vector<Core::SettingDefinition> settings() const override { return {ColorMixing::paletteDefinition(), ColorMixing::rightClickDefinition()}; }
    Core::Result applySetting(Core::SettingId id, const Core::SettingValue& value) override {
        const auto rightClick = ColorMixing::rightClickDefinition();
        if (id == rightClick.id && rightClick.accepts(value)) {
            _rightClickPickEnabled.store(std::get<bool>(value), std::memory_order_release);
            bool cancelRightClick = false;
            {
                std::lock_guard<std::mutex> lock(_gestureMutex);
                cancelRightClick = _didUseRightButton;
                if (cancelRightClick && _isPickInputHeld)
                    _rightClick.suppressNextRightClickToggle();
            }
            if (cancelRightClick) {
                clearGesture();
                _rightClick.reserveRightClick(RightClickReservation::ColorPicker, false);
            }
            return Core::Result::ok();
        }
        const auto definition = ColorMixing::paletteDefinition();
        if (id != definition.id || !definition.accepts(value)) return Core::Result::failure("无效的快捷调色盘设置");
        if (!std::get<bool>(value)) _game.resetQuickPalette();
        _quickPaletteEnabled = std::get<bool>(value);
        _paletteFrames.synchronize(_input);
        return Core::Result::ok();
    }

    Core::Result initialize() override {
        if (!_game.isQuickPaletteBridgeReady()) return Core::Result::failure("快捷调色桥不可用");
        if (!_game.isDropperBridgeReady())
            return Core::Result::failure("取色桥不可用");
        const auto activateDropper = [this](ActivateToolContext& context, bool allowComic) {
            if (!context.shouldCallOriginal() || LobbyFullscreen::isActive() ||
                !_optimizeGameDropper.load(std::memory_order_acquire)) return;
            if (const auto changed = _game.tryActivateOptimizedDropper(
                    context.drawModule, context.tool, context.force, context.allowColorReset, allowComic))
                context.overrideReturn(*changed);
        };
        _hooks.before<ActivateToolContext>(100, [activateDropper](auto& context) { activateDropper(context, false); });
        _hooks.before<ComicActivateToolContext>(100, [activateDropper](auto& context) { activateDropper(context, true); });
        _hooks.after<GetPrimaryDownContext>(
            100,
            [this](GetPrimaryDownContext& context) {
                if (LobbyFullscreen::isActive())
                    return;
                if (!context.resultOr(false))
                    return;

                const bool optimizesGameDropper =
                    _optimizeGameDropper.load(
                        std::memory_order_acquire);
                const bool modifiesDropper =
                    _modifyDropper.load(std::memory_order_acquire);
                if (!optimizesGameDropper && !modifiesDropper)
                    return;

                const DrawModuleRef drawModule = _game.drawModule();
                if (drawModule &&
                    _game.tryApplyNativePick(
                        drawModule,
                        _emptyFallback.load(
                            std::memory_order_acquire),
                        optimizesGameDropper,
                        modifiesDropper)) {
                    context.overrideReturn(false);
                }
            });
        return Core::Result::ok();
    }

    void tick(
        const Core::ModuleTick& event) override {
        const auto paletteFrame = _paletteFrames.consume(_input);
        if (_quickPaletteEnabled) {
            const bool toggle = paletteFrame && event.isUserInputAvailable && !_game.isGameTextInputFocused() &&
                isShortcutPressed(*paletteFrame, _shortcuts.binding(ShortcutId::ToggleQuickPalette));
            _game.tickQuickPalette(_game.drawModule(), toggle);
        }
        if (LobbyFullscreen::isActive()) {
            if (!_fullscreenSuspended)
                suspendPicking();
            return;
        }
        _fullscreenSuspended = false;
        _isKeyboardPickDown.store(
            event.isUserInputAvailable &&
                _keyboardPickEnabled.load(std::memory_order_acquire) &&
                isShortcutLiveDown(
                    _input,
                    _shortcuts.binding(ShortcutId::HoldColorPicker)),
            std::memory_order_release);
        const DrawModuleRef drawModule = _game.drawModule();

        bool shouldProbeSurface = false;
        std::uint64_t probeGeneration = 0;
        {
            std::lock_guard<std::mutex> lock(_gestureMutex);
            if (_isSurfaceProbePending) {
                _isSurfaceProbePending = false;
                _isSurfaceProbeInFlight = true;
                shouldProbeSurface = true;
                probeGeneration = _gestureGeneration;
            }
        }

        if (shouldProbeSurface) {
            const bool isOverDrawableSurface =
                drawModule &&
                _game.isPointerOverDrawableSurface(drawModule);
            std::lock_guard<std::mutex> lock(_gestureMutex);
            _isSurfaceProbeInFlight = false;
            if (probeGeneration == _gestureGeneration &&
                _isPickInputHeld &&
                !_isPickerActive &&
                isOverDrawableSurface) {
                _isPickerActive = true;
                _shouldPickOnMainThread = true;
                resetAccumulatorLocked();
                _rightClick.reserveRightClick(
                    RightClickReservation::ColorPicker,
                    true);
            }
        }

        bool shouldPick = false;
        std::uint64_t pickGeneration = 0;
        {
            std::lock_guard<std::mutex> lock(_gestureMutex);
            if (_shouldPickOnMainThread) {
                _shouldPickOnMainThread = false;
                _isPickInFlight = true;
                shouldPick = true;
                pickGeneration = _gestureGeneration;
            }
        }
        if (!shouldPick)
            return;

        std::uint32_t color = 0;
        const bool didPick =
            drawModule &&
            _game.tryPickDrawableColor(
                drawModule,
                _emptyFallback.load(std::memory_order_acquire),
                color);
        bool shouldApplyAverage = false;
        std::uint32_t averageColor = 0;
        {
            std::lock_guard<std::mutex> lock(_gestureMutex);
            _isPickInFlight = false;
            if (pickGeneration == _gestureGeneration) {
                if (didPick && _distinctColors.insert(color).second) {
                    _redSum += (color >> 16) & 0xffu;
                    _greenSum += (color >> 8) & 0xffu;
                    _blueSum += color & 0xffu;
                    averageColor = averageLocked();
                    shouldApplyAverage = true;
                }
                if (_finishAfterPendingPick) {
                    _finishAfterPendingPick = false;
                    resetAccumulatorLocked();
                    ++_gestureGeneration;
                }
            }
        }
        if (shouldApplyAverage)
            _game.setRgbColor(drawModule, averageColor);
    }

    void present() override {
        if (LobbyFullscreen::isActive())
            return;
        const bool isPhysicalRightButtonDown = _frame.isRightButtonDown();
        if (_awaitPickRelease.load(std::memory_order_acquire)) {
            if (isPhysicalRightButtonDown || _isKeyboardPickDown.load(std::memory_order_acquire))
                return;
            _awaitPickRelease.store(false, std::memory_order_release);
        }
        int cursorX = 0;
        int cursorY = 0;
        const bool isCursorValid =
            _frame.tryGetCursorClientPosition(cursorX, cursorY);

        bool requestMainThreadTick = false;
        bool releaseRightClick = false;
        bool suppressRightClickToggle = false;
        {
            std::lock_guard<std::mutex> lock(_gestureMutex);
            const bool isRightButtonDown = _rightClickPickEnabled.load(std::memory_order_acquire) && isPhysicalRightButtonDown;
            const bool isPickInputDown = isRightButtonDown || _isKeyboardPickDown.load(std::memory_order_acquire);
            if (isPickInputDown) {
                _isPickInputHeld = true;
                _didUseRightButton =
                    _didUseRightButton || isRightButtonDown;
                if (_isPickerActive) {
                    if (isCursorValid) {
                        _shouldPickOnMainThread = true;
                        requestMainThreadTick = true;
                    }
                } else if (!_isSurfaceProbePending &&
                           !_isSurfaceProbeInFlight &&
                           !_isPickInFlight &&
                           !_finishAfterPendingPick &&
                           isCursorValid &&
                           !_frame.isGameMouseBlocked()) {
                    ++_gestureGeneration;
                    _isSurfaceProbePending = true;
                    requestMainThreadTick = true;
                }
            } else {
                const bool wasPickInputHeld = _isPickInputHeld;
                _isPickInputHeld = false;
                if (_isPickerActive) {
                    _isPickerActive = false;
                    _isSurfaceProbePending = false;
                    suppressRightClickToggle = _didUseRightButton;
                    _didUseRightButton = false;
                    releaseRightClick = true;
                    if (_shouldPickOnMainThread || _isPickInFlight) {
                        _finishAfterPendingPick = true;
                        requestMainThreadTick =
                            requestMainThreadTick ||
                            _shouldPickOnMainThread;
                    } else {
                        resetAccumulatorLocked();
                        ++_gestureGeneration;
                    }
                } else if (wasPickInputHeld ||
                           _isSurfaceProbePending ||
                           _isSurfaceProbeInFlight) {
                    _isSurfaceProbePending = false;
                    _shouldPickOnMainThread = false;
                    _finishAfterPendingPick = false;
                    resetAccumulatorLocked();
                    ++_gestureGeneration;
                    _didUseRightButton = false;
                    releaseRightClick = true;
                }
            }
        }

        if (suppressRightClickToggle)
            _rightClick.suppressNextRightClickToggle();
        if (releaseRightClick) {
            _rightClick.reserveRightClick(
                RightClickReservation::ColorPicker,
                false);
        }
        if (requestMainThreadTick)
            _frame.requestMainThreadTick();
    }

    void shutdown() override {
        try { _game.resetQuickPalette(); } catch (...) {}
        colorManagementEnabled.store(false, std::memory_order_release);
        _fullscreenSuspended = false;
        clearGesture();
        _rightClick.reserveRightClick(
            RightClickReservation::ColorPicker,
            false);
    }

    void suspendAfterFault() noexcept override {
        try { _game.resetQuickPalette(); } catch (...) {}
        colorManagementEnabled.store(false, std::memory_order_release);
        _fullscreenSuspended = false;
        clearGesture();
        _rightClick.reserveRightClick(
            RightClickReservation::ColorPicker,
            false);
    }

protected:
    Core::Result configChanged(
        ConfigKey key,
        bool value) override {
        if (key == ConfigKey::ColorMixingModifyDropper) {
            _modifyDropper.store(value, std::memory_order_release);
            return Core::Result::ok();
        }
        if (key == ConfigKey::ColorMixingOptimizeGameDropper) {
            _optimizeGameDropper.store(value, std::memory_order_release);
            if (!value)
                exitOptimizedDropper();
            return Core::Result::ok();
        }
        if (key == ConfigKey::ColorMixingKeyboardPick) {
            _keyboardPickEnabled.store(value, std::memory_order_release);
            if (!value)
                _isKeyboardPickDown.store(false, std::memory_order_release);
            return Core::Result::ok();
        }
        return Core::Result::failure(
            "unknown color-mixing boolean config");
    }

    Core::Result integerConfigChanged(
        ConfigKey key,
        int value) override {
        if (key != ConfigKey::ColorMixingEmptyFallback) {
            return Core::Result::failure(
                "unknown color-mixing integer config");
        }
        if (value != static_cast<int>(ColorPickFallback::Background) &&
            value != static_cast<int>(ColorPickFallback::White)) {
            return Core::Result::failure(
                "invalid empty color-pick fallback");
        }
        _emptyFallback.store(
            static_cast<ColorPickFallback>(value),
            std::memory_order_release);
        return Core::Result::ok();
    }

    Core::Result enable() override {
        _paletteFrames.synchronize(_input);
        _game.resetQuickPalette();
        colorManagementEnabled.store(true, std::memory_order_release);
        _fullscreenSuspended = false;
        clearGesture();
        _rightClick.reserveRightClick(
            RightClickReservation::ColorPicker,
            false);
        return Core::Result::ok();
    }

    Core::Result disable() override {
        try { _game.resetQuickPalette(); } catch (...) {}
        colorManagementEnabled.store(false, std::memory_order_release);
        _fullscreenSuspended = false;
        clearGesture();
        _rightClick.reserveRightClick(
            RightClickReservation::ColorPicker,
            false);
        exitOptimizedDropper();
        return Core::Result::ok();
    }

private:
    void exitOptimizedDropper() noexcept {
        try {
            const DrawModuleRef drawModule = _game.drawModule();
            if (drawModule) {
                _game.tryActivateOptimizedDropper(
                    drawModule,
                    0,
                    true,
                    false,
                    true);
            }
        } catch (...) {}
    }

    void clearGesture() noexcept {
        try {
            std::lock_guard<std::mutex> lock(_gestureMutex);
            _isKeyboardPickDown.store(false, std::memory_order_release);
            _isPickInputHeld = false;
            _didUseRightButton = false;
            _isPickerActive = false;
            _isSurfaceProbePending = false;
            _isSurfaceProbeInFlight = false;
            _shouldPickOnMainThread = false;
            _isPickInFlight = false;
            _finishAfterPendingPick = false;
            resetAccumulatorLocked();
            ++_gestureGeneration;
        } catch (...) {}
    }

    void resetAccumulatorLocked() noexcept {
        _distinctColors.clear();
        _redSum = 0;
        _greenSum = 0;
        _blueSum = 0;
    }

    std::uint32_t averageLocked() const noexcept {
        const std::uint64_t count =
            static_cast<std::uint64_t>(_distinctColors.size());
        const auto red =
            static_cast<std::uint32_t>(_redSum / count);
        const auto green =
            static_cast<std::uint32_t>(_greenSum / count);
        const auto blue =
            static_cast<std::uint32_t>(_blueSum / count);
        return (red << 16) | (green << 8) | blue;
    }

    Capabilities::Palette& _game;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::Ui& _frame;
    Capabilities::Ui& _rightClick;
    Capabilities::Shortcuts& _shortcuts;

    InputCursor _paletteFrames;
    bool _quickPaletteEnabled = Strokora::SwitchDefaults::QuickPaletteEnabled;
    std::atomic<bool> _rightClickPickEnabled{true};
    std::atomic<ColorPickFallback> _emptyFallback{
        DefaultColorPickFallback};
    std::atomic<bool> _modifyDropper{
        ColorMixingModifyDropper};
    std::atomic<bool> _optimizeGameDropper{
        ColorMixingOptimizeGameDropper};
    std::atomic<bool> _keyboardPickEnabled{
        ColorMixingKeyboardPick};
    std::atomic<bool> _isKeyboardPickDown{false};
    bool _fullscreenSuspended = false;

    std::mutex _gestureMutex;
    bool _isPickInputHeld = false;
    bool _didUseRightButton = false;
    bool _isPickerActive = false;
    std::atomic<bool> _awaitPickRelease{false};
    bool _isSurfaceProbePending = false;
    bool _isSurfaceProbeInFlight = false;
    bool _shouldPickOnMainThread = false;
    bool _isPickInFlight = false;
    bool _finishAfterPendingPick = false;
    std::uint64_t _gestureGeneration = 0;
    std::unordered_set<std::uint32_t> _distinctColors;
    std::uint64_t _redSum = 0;
    std::uint64_t _greenSum = 0;
    std::uint64_t _blueSum = 0;
};

}

bool ColorMixing::isEnabled() noexcept {
    return colorManagementEnabled.load(std::memory_order_acquire);
}

void ColorMixing::suspendPickingForFullscreen() {
    if (pickerOwner)
        pickerOwner->suspendPicking();
}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::ColorMixingEnabled,
    40,
    Capability::Palette | Capability::Hooks | Capability::Input |
        Capability::Ui | Capability::Shortcuts,
    "enhancements",
    "快速取色与混色",
    "管理右键取色、拖动混色与快捷调节色彩",
    "",
    40,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::ColorMixingPlugin>(context))
