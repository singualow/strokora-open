#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "modules/straight_lines/contract.h"
#include "modules/pen_pressure/contract.h"
#include "runtime/game/contract/drawing.h"

#include <memory>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class StraightLinesPlugin final : public Core::IModule {
public:
    explicit StraightLinesPlugin(const Core::ModuleServices& context)
        : _lines(context.service<StraightLines::Backend>()),
          _pressure(context.service<Capabilities::Pressure>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()) {}

    Core::Result initialize() override {
        if (!_lines.ready || !_lines.begin || !_lines.straighten || !_lines.reset || !_lines.ready())
            return Core::Result::failure("直线桥不可用");
        _hooks.after<CreateNewLineContext>(
            ConPriority,
            [this](CreateNewLineContext& context) {
                reset();
                if (context.isOriginalCalled() &&
                    isShortcutLiveDown(
                        _input,
                        _shortcuts.binding(ShortcutId::StraightLine)) &&
                    _lines.begin(
                        context.drawModule)) {
                    _pressure.cancelPressureStroke();
                    _activeModule = context.drawModule;
                }
            });
        _hooks.after<TryAddPointContext>(
            ConPriority,
            [this](TryAddPointContext& context) {
                if (!context.isOriginalCalled() ||
                    !_activeModule ||
                    context.drawModule != _activeModule) {
                    return;
                }
                if (!_lines.straighten(
                        context.drawModule)) {
                    reset();
                }
            });
        _hooks.after<FinishLineContext>(
            ConPriority,
            [this](FinishLineContext& context) {
                if (context.drawModule == _activeModule)
                    reset();
            });
        return Core::Result::ok();
    }

    void shutdown() override {
        reset();
    }

    void suspendAfterFault() noexcept override {
        try { reset(); } catch (...) {}
    }

protected:
    Core::Result disable() override {
        reset();
        return Core::Result::ok();
    }

private:
    void reset() {
        _activeModule = {};
        if (_lines.reset) _lines.reset();
    }

    static constexpr int ConPriority = 300;

    StraightLines::Backend& _lines;
    Capabilities::Pressure& _pressure;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::Shortcuts& _shortcuts;
    DrawModuleRef _activeModule;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::StraightLinesEnabled,
    65,
    Capability::Pressure |
        Capability::Hooks | Capability::Input | Capability::Shortcuts,
    "enhancements",
    "快速绘制直线",
    "按住左 Shift 落笔，以当前画笔粗细画出一条直线",
    "",
    75,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::StraightLinesPlugin>(context))
