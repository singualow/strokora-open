#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/drawing.h"
#include "modules/color_mixing/contract.h"
#include "runtime/game/contract/ui.h"
#include "runtime/game/contract/controls.h"
#include "modules/fill_management/internal.h"
#include "modules/fill_management/contract.h"
#include "modules/lobby_fullscreen/contract.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {
std::atomic<bool> enabled{true}, optimizationEnabled{true}, clickTargetEnabled{true};
std::atomic<int> gapToleranceValue{40};
std::atomic<float> tolerancePixelScale{0};

class FillManagementModule final : public Core::IModule {
public:
    explicit FillManagementModule(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Palette>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _overlay(context.service<Capabilities::Ui>()),
          _backend(context.service<FillManagement::Backend>()) {}

    std::vector<Core::SettingDefinition> settings() const override { return FillSettings::definitions(); }
    Core::Result applySetting(Core::SettingId id, const Core::SettingValue& value) override {
        const auto definitions = FillSettings::definitions();
        const auto found = std::find_if(definitions.begin(), definitions.end(), [&](const auto& item) { return item.id == id; });
        if (found == definitions.end() || !found->accepts(value)) return Core::Result::failure("无效的油漆桶设置");
        if ((id == FillSettings::ConEnabled.id || id == FillSettings::ConDrag.id) && !std::get<bool>(value)) {
            if (!_game.setPaletteFillDragEnabled(false)) return Core::Result::failure("无法结束颜色拖动手势");
            _isBridgeEnabled = false; _isSuppressPrimaryDown.store(false); hideSwatch();
        }
        if (id == FillSettings::ConEnabled.id) enabled.store(std::get<bool>(value));
        else if (id == FillSettings::ConVector.id) optimizationEnabled.store(std::get<bool>(value));
        else if (id == FillSettings::ConDrag.id) _dragEnabled = std::get<bool>(value);
        else if (id == FillSettings::ConCursorPreview.id) _cursorPreviewEnabled = std::get<bool>(value);
        else if (id == FillSettings::ConClickTarget.id) clickTargetEnabled.store(std::get<bool>(value));
        else gapToleranceValue.store(std::get<int>(value));
        return Core::Result::ok();
    }
    Core::Result initialize() override {
        if (!_backend.ready || !_backend.ready() || !_backend.stop)
            return Core::Result::failure("填色桥不可用");
        _hooks.before<ActivateToolContext>(10, [this](ActivateToolContext& context) {
            if (context.shouldCallOriginal() && _backend.toolTransition)
                _backend.toolTransition(context.drawModule, context.tool, context.force);
        });
        const auto beforeHistory = [this](auto& context) {
            if (context.shouldCallOriginal()) _backend.toolHistory(context.drawModule, false);
        };
        const auto afterHistory = [this](auto& context) {
            if (context.isOriginalCalled()) _backend.toolHistory(context.drawModule, true);
        };
        _hooks.before<DrawUndoContext>(210, beforeHistory);
        _hooks.before<DrawRedoContext>(210, beforeHistory);
        _hooks.after<DrawUndoContext>(230, afterHistory);
        _hooks.after<DrawRedoContext>(230, afterHistory);
        _hooks.before<DrawUpdateContext>(20, [this](DrawUpdateContext& context) {
            if (context.shouldCallOriginal() && _backend.central(context.drawModule)) context.cancelOriginal();
        });
        _hooks.before<CreateNewFillContext>(20, [this](CreateNewFillContext& context) {
            if (context.shouldCallOriginal() && _backend.fill(context.drawModule, context.point)) context.cancelOriginal();
        });
        _hooks.before<FillPointerEnterContext>(20, [this](FillPointerEnterContext& context) {
            if (context.shouldCallOriginal() && _backend.suppressPublishedHover(context.selector)) context.cancelOriginal();
        });
        _hooks.before<FillSelectedColorContext>(20, [this](FillSelectedColorContext& context) {
            if (_backend.suppressRecolor(context.selector)) context.cancelOriginal();
        });
        _hooks.after<FillSelectedColorContext>(220, [this](FillSelectedColorContext& context) {
            if (context.isOriginalCalled()) _backend.recolored(context.selector);
        });
        _hooks.before<LoadBlockedLinesContext>(20, [this](LoadBlockedLinesContext& context) {
            const auto lines = _backend.boundaries(_game.drawModule(), context.existingLines);
            if (lines) context.existingLines = lines;
        });

        if (!_game.isPaletteFillDragReady())
            return Core::Result::failure("调色盘拖拽填充桥不可用");
        _hooks.before<GetPrimaryDownContext>(
            50,
            [this](GetPrimaryDownContext& context) {
                if (
                    FillManagement::isEnabled() && _dragEnabled && !LobbyFullscreen::isActive() &&
                    _isSuppressPrimaryDown.load(
                        std::memory_order_acquire)) {
                    context.overrideReturn(false);
                }
            });
        _hooks.after<GetPrimaryDownContext>(
            50,
            [this](GetPrimaryDownContext& context) {
                if (
                    FillManagement::isEnabled() && _dragEnabled && !LobbyFullscreen::isActive() &&
                    context.resultOr(false) &&
                    _game.shouldSuppressPalettePrimaryDown()) {
                    context.overrideReturn(false);
                }
            });
        return Core::Result::ok();
    }

    void tick(
        const Core::ModuleTick& event) override {
        tolerancePixelScale.store(_backend.tick(_game.drawModule(), FillManagement::isEnabled() && _cursorPreviewEnabled), std::memory_order_release);
        const bool dragEnabled = FillManagement::isEnabled() && _dragEnabled && !LobbyFullscreen::isActive();
        if (dragEnabled != _isBridgeEnabled) {
            if (!_game.setPaletteFillDragEnabled(dragEnabled))
                throw std::runtime_error("无法同步颜色拖动填充状态");
            _isBridgeEnabled = dragEnabled;
        }
        if (!dragEnabled) {
            _isSuppressPrimaryDown.store(false, std::memory_order_release);
            hideSwatch();
            return;
        }
        Capabilities::PaletteFillDragSnapshot snapshot;
        const bool isInputAllowed =
            event.isUserInputAvailable &&
            !_overlay.isGameMouseBlocked();
        if (!_game.tickPaletteFillDrag(
                _game.drawModule(),
                isInputAllowed,
                snapshot) ||
            !snapshot.isActive) {
            _isSuppressPrimaryDown.store(
                false, std::memory_order_release);
            hideSwatch();
            return;
        }

        _isSuppressPrimaryDown.store(
            true, std::memory_order_release);
        _swatchRgb.store(
            snapshot.packedRgb, std::memory_order_release);
        _swatchX.store(
            snapshot.normalizedX, std::memory_order_release);
        _swatchY.store(
            snapshot.normalizedY, std::memory_order_release);
        _isSwatchVisible.store(true, std::memory_order_release);
    }

    void overlay() override {
        if (FillManagement::isEnabled() && _dragEnabled && !LobbyFullscreen::isActive() && _isSwatchVisible.load(std::memory_order_acquire)) {
            _overlay.renderDragSwatch(
                _swatchRgb.load(std::memory_order_acquire),
                static_cast<std::uint16_t>(
                    _swatchX.load(std::memory_order_acquire)),
                static_cast<std::uint16_t>(
                    _swatchY.load(std::memory_order_acquire)));
        }
    }

    void shutdown() override {
        _backend.reset();
        _game.setPaletteFillDragEnabled(false);
        _isBridgeEnabled = false;
        _isSuppressPrimaryDown.store(
            false, std::memory_order_release);
        hideSwatch();
    }

    void prepareShutdown() noexcept override {
        enabled.store(false, std::memory_order_release);
        tolerancePixelScale.store(0, std::memory_order_release);
        try { if (_backend.stop) _backend.stop(); } catch (...) {}
        try { _game.setPaletteFillDragEnabled(false); } catch (...) {}
        _isBridgeEnabled = false; _isSuppressPrimaryDown.store(false); hideSwatch();
    }
    void suspendAfterFault() noexcept override {
        prepareShutdown();
    }

protected:
    Core::Result enable() override {
        _isSuppressPrimaryDown.store(
            false, std::memory_order_release);
        if (!_game.isPaletteFillDragReady()) {
            return Core::Result::failure(
                "调色盘拖拽填充桥不可用");
        }
        _isBridgeEnabled = FillManagement::isEnabled() && _dragEnabled && !LobbyFullscreen::isActive();
        if (!_game.setPaletteFillDragEnabled(_isBridgeEnabled)) {
            return Core::Result::failure(
                "无法启用调色盘拖拽输入桥");
        }
        return Core::Result::ok();
    }

    Core::Result disable() override {
        hideSwatch();
        const bool isDisabled =
            _game.setPaletteFillDragEnabled(false);
        _isBridgeEnabled = false;
        _isSuppressPrimaryDown.store(
            false, std::memory_order_release);
        if (!isDisabled) {
            return Core::Result::failure(
                "无法停用调色盘拖拽输入桥");
        }
        return Core::Result::ok();
    }

private:
    void hideSwatch() noexcept {
        _isSwatchVisible.store(false, std::memory_order_release);
    }

    bool _dragEnabled = true;
    bool _cursorPreviewEnabled = true;
    FillManagement::Backend& _backend;
    Capabilities::Palette& _game;
    Capabilities::Hooks& _hooks;
    Capabilities::Ui& _overlay;
    std::atomic<bool> _isSuppressPrimaryDown{false};
    bool _isBridgeEnabled = false;
    std::atomic<std::uint32_t> _swatchRgb{0};
    std::atomic<std::uint32_t> _swatchX{0};
    std::atomic<std::uint32_t> _swatchY{0};
    std::atomic<bool> _isSwatchVisible{false};
};

}

namespace FillManagement {
bool isEnabled() noexcept { return enabled.load(std::memory_order_acquire); }
bool isOptimizationEnabled() noexcept { return isEnabled() && !LobbyFullscreen::isActive() && optimizationEnabled.load(std::memory_order_acquire); }
bool isClickTargetEnabled() noexcept { return isEnabled() && clickTargetEnabled.load(std::memory_order_acquire); }
int gapTolerance() noexcept { return gapToleranceValue.load(std::memory_order_acquire); }
float tolerancePixelsPerUnit() noexcept { return tolerancePixelScale.load(std::memory_order_acquire); }
}
}

STROKORA_MODULE_ENTRY(
    Strokora::Core::ActivationPolicy::Automatic,
    Strokora::Core::PersistencePolicy::Persistent,
    true, 5,
    Strokora::Game::Capability::Palette | Strokora::Game::Capability::Hooks | Strokora::Game::Capability::Ui,
    "enhancements", "油漆桶涂色优化", "管理独立矢量填色与颜色拖动填充", "", 39,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::FillManagementModule>(context))
