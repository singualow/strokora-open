#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/configurable.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "modules/pen_pressure/contract.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/controls.h"

#include <atomic>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class PenPressurePlugin final : public GameModule {
public:
    explicit PenPressurePlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Pressure>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) {}

    Core::Result initialize() override {
        _hooks.after<GetAnyPressureContext>(
            100,
            [this](GetAnyPressureContext& context) {
                if (!context.hasReturnValue())
                    return;
                const float value =
                    context.resultOr(0.0f);
                if (value > 0.001f && value <= 0.05f)
                    context.overrideReturn(0.051f);
            });
        _hooks.after<CreateNewLineContext>(
            200,
            [this](CreateNewLineContext& context) {
                if (!context.isOriginalCalled() || !_game.isPenPressureEnabled())
                    return;
                _game.beginPressureStroke(
                    context.drawModule,
                    {
                        _optimizeStart.load(std::memory_order_acquire),
                        _optimizeEnd.load(std::memory_order_acquire),
                        _fillEndGap.load(std::memory_order_acquire),
                        _ignoreSingleClick.load(std::memory_order_acquire),
                    });
            });
        _hooks.after<TryAddPointContext>(
            200,
            [this](TryAddPointContext& context) {
                if (
                    !context.isOriginalCalled() ||
                    !_game.isPressureStrokeActive(context.drawModule)) {
                    return;
                }
                applyPointPressure(context);
            });
        return Core::Result::ok();
    }

    Core::Result configChanged(ConfigKey key, bool value) override {
        switch (key) {
        case ConfigKey::PenPressureOptimizeStart:
            _optimizeStart.store(value, std::memory_order_release);
            break;
        case ConfigKey::PenPressureOptimizeEnd:
            _optimizeEnd.store(value, std::memory_order_release);
            break;
        case ConfigKey::PenPressureFillEndGap:
            _fillEndGap.store(value, std::memory_order_release);
            break;
        case ConfigKey::PenPressureIgnoreSingleClick:
            _ignoreSingleClick.store(value, std::memory_order_release);
            break;
        default:
            return Core::Result::failure(
                "unknown pen-pressure boolean config");
        }
        return Core::Result::ok();
    }

    void tick(
        const Core::ModuleTick& event) override {
        if (!event.isUserInputAvailable)
            return;
        const InputFrame frame = _input.snapshot();
        if (isShortcutPressed(
                frame,
                _shortcuts.binding(ShortcutId::TogglePressure))) {
            _game.togglePenPressure();
        }
    }

    void suspendAfterFault() noexcept override {
        try { _game.finishEnhancedStroke(); } catch (...) {}
    }

protected:
    Core::Result disable() override {
        _game.finishEnhancedStroke();
        return Core::Result::ok();
    }

private:
    void applyPointPressure(TryAddPointContext& context) {
        const float sampledPressure =
            _game.readRawPressure();
        const float factor = _game.addPressureSample(
            context.drawModule,
            context.point,
            sampledPressure);
        if (factor >= 0.0f) {
            _game.setLastPointThickness(
                context.drawModule, factor);
        }
    }

    Capabilities::Pressure& _game;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::Shortcuts& _shortcuts;
    std::atomic<bool> _optimizeStart{
        Strokora::SwitchDefaults::PenPressureOptimizeStart};
    std::atomic<bool> _optimizeEnd{
        Strokora::SwitchDefaults::PenPressureOptimizeEnd};
    std::atomic<bool> _fillEndGap{
        Strokora::SwitchDefaults::PenPressureFillEndGap};
    std::atomic<bool> _ignoreSingleClick{
        Strokora::SwitchDefaults::PenPressureIgnoreSingleClick};
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::PenPressureEnabled,
    20,
    Capability::Pressure |
        Capability::Hooks | Capability::Input |
        Capability::Shortcuts,
    "enhancements",
    "数位板压感增强",
    "根据下笔轻重调整粗细，让画出的线条更自然流畅",
    "",
    20,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::PenPressurePlugin>(context))
