#include <stdexcept>
#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "runtime/game/contract/tools.h"
#include "modules/drag_scissors/contract.h"
#include "runtime/game/contract/drawing.h"

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class DragScissorsPlugin final : public Core::IModule {
public:
    explicit DragScissorsPlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Scissors>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _undoCapture(context.service<Capabilities::Undo>()) {}

    Core::Result initialize() override {
        _hooks.after<
            ScissorPointerEnterContext>(
            100,
            [this](ScissorPointerEnterContext& context) {
                if (!context.isOriginalCalled() ||
                    !_input.isLiveDown(InputKeys::ConMouseLeft)) {
                    return;
                }

                DrawModuleRef module;
                DrawableRef drawable;
                if (!_game.readScissorTarget(
                        context.lineEraser,
                        module,
                        drawable)) {
                    return;
                }

                Capabilities::Scissors::EraseResult result;
                {
                    auto capture = _undoCapture.begin();
                    result = _game.deletePressureGroup(module, drawable);
                }
                if (result == Capabilities::Scissors::EraseResult::NotGrouped)
                    _game.deleteDrawable(module, drawable);
                else if (!_game.commitCapturedUndo(module) || result == Capabilities::Scissors::EraseResult::Failed)
                    throw std::runtime_error("压感笔画擦除未完成");
            });
        return Core::Result::ok();
    }

private:
    Capabilities::Scissors& _game;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::Undo& _undoCapture;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::DragScissorsEnabled,
    90,
    Capability::Scissors | Capability::Hooks | Capability::Input | Capability::Undo,
    "enhancements",
    "橡皮工具连续擦线",
    "按住左键划过多条线条，就能轻松地连续删除",
    "",
    100,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::DragScissorsPlugin>(context))
