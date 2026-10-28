#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "modules/brush_controls/contract.h"
#include "modules/canvas_transform/contract.h"
#include "runtime/game/contract/drawing.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class BrushControlsPlugin final : public Core::IModule {
public:
    explicit BrushControlsPlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Brush>()),
          _canvas(context.service<Capabilities::Canvas>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) {}

    Core::Result initialize() override {

        _hooks.before<PersistentIntSetContext>(
            ConDefaultPriority,
            [this](PersistentIntSetContext& context) {
                if (!_game.isBrushSize(context.object))
                    return;

                context.value = std::clamp(
                    context.value, ConMinimumBrush, ConMaximumBrush);
                _game.rememberBrushValue(context.value);
            });

        _hooks.before<ScrollBrushUpdateContext>(
            ConDefaultPriority,
            [this](ScrollBrushUpdateContext& context) {

                _game.configureBrushSlider(context.object);
                context.cancelOriginal();
            });

        _hooks.after<CreateNewLineContext>(
            ConDrawablePriority,
            [this](CreateNewLineContext& context) {
                if (context.isOriginalCalled())
                    _game.applyBrushToCurrentLine(context.drawModule);
            });

        return Core::Result::ok();
    }

    void tick(
        const Core::ModuleTick& event) override {
        const auto frame = _inputFrames.consume(_input);
        if (!frame)
            return;

        if (!event.isUserInputAvailable)
            return;

        const int wheelSteps =
            frame->wheelDelta / InputKeys::ConWheelDelta;
        const bool isCanvasZoomWheel =
            _canvas.isCanvasTransformActive() &&
            hasShortcutModifier(
                shortcutModifiersDown(*frame),
                ShortcutModifier::Control);
        if (wheelSteps != 0 && !isCanvasZoomWheel) {
            _game.setBrushSize(
                std::clamp(
                    _game.brushSize() + wheelSteps,
                    ConMinimumBrush,
                    ConMaximumBrush));
        }

        for (std::size_t slot = 0; slot < ConLoadShortcuts.size(); ++slot) {
            ensureSlotLoaded(slot);
            if (isShortcutPressed(
                    *frame,
                    _shortcuts.binding(ConSaveShortcuts[slot]))) {
                _savedBrush[slot] = std::clamp(
                    _game.brushSize(), ConMinimumBrush, ConMaximumBrush);
                _game.saveBrushSlot(
                    static_cast<int>(slot), _savedBrush[slot]);
            } else if (isShortcutPressed(
                           *frame,
                           _shortcuts.binding(ConLoadShortcuts[slot]))) {
                _game.setBrushSize(_savedBrush[slot]);
            }
        }
    }

    void shutdown() override {
        _game.setBrushRangeEnabled(false);
    }

protected:
    Core::Result enable() override {
        _inputFrames.synchronize(_input);
        if (!_game.setBrushRangeEnabled(true)) {
            return Core::Result::failure(
                "failed to enable the extended brush range");
        }
        return Core::Result::ok();
    }

    Core::Result disable() override {
        if (!_game.setBrushRangeEnabled(false)) {
            return Core::Result::failure(
                "failed to restore the native brush range");
        }
        return Core::Result::ok();
    }

private:
    void ensureSlotLoaded(std::size_t slot) {
        if (_isSavedBrushLoaded[slot])
            return;

        _savedBrush[slot] = std::clamp(
            _game.loadBrushSlot(
                static_cast<int>(slot), _savedBrush[slot]),
            ConMinimumBrush,
            ConMaximumBrush);
        _isSavedBrushLoaded[slot] = true;
    }

    static constexpr int ConDefaultPriority = 100;
    static constexpr int ConDrawablePriority = 100;
    static constexpr int ConMinimumBrush = 1;
    static constexpr int ConMaximumBrush = 99;
    static constexpr std::array<ShortcutId, 3> ConLoadShortcuts{
        ShortcutId::LoadBrushSlot1,
        ShortcutId::LoadBrushSlot2,
        ShortcutId::LoadBrushSlot3,
    };
    static constexpr std::array<ShortcutId, 3> ConSaveShortcuts{
        ShortcutId::SaveBrushSlot1,
        ShortcutId::SaveBrushSlot2,
        ShortcutId::SaveBrushSlot3,
    };

    Capabilities::Brush& _game;
    Capabilities::Canvas& _canvas;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::Shortcuts& _shortcuts;
    std::array<int, 3> _savedBrush{10, 20, 30};
    std::array<bool, 3> _isSavedBrushLoaded{};
    Capabilities::InputCursor _inputFrames;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::BrushControlsEnabled,
    40,
    Capability::Brush | Capability::Canvas | Capability::Hooks |
        Capability::Input | Capability::Shortcuts,
    "enhancements",
    "快速切换画笔粗细",
    "滚轮调节粗细，按 J / K / L 切换，按 Ctrl + J K L 保存尺寸，同时扩大笔刷范围",
    "",
    60,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::BrushControlsPlugin>(context))
