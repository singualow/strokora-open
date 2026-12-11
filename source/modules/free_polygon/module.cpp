#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "modules/free_polygon/contract.h"
#include "runtime/game/contract/drawing.h"

#include <memory>
#include <string>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class FreePolygonPlugin final : public Core::IModule {
public:
    explicit FreePolygonPlugin(const Core::ModuleServices& context)
        : _game(context.service<Capabilities::Shapes>()),
          _hooks(context.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        _hooks.before<ShapeUpdateContext>(
            ConPriority,
            [this](ShapeUpdateContext& context) {
                _game.setPolygonMinimumDistance(
                    context.shapeCreator, ConMinimumDistance);
            });
        _hooks.before<LineIntersectsItselfContext>(
            ConPriority,
            [](LineIntersectsItselfContext& context) {
                context.overrideReturn(false);
            });
        return Core::Result::ok();
    }

private:
    static constexpr int ConPriority = 100;
    static constexpr float ConMinimumDistance = 0.05f;

    Capabilities::Shapes& _game;
    Capabilities::Hooks& _hooks;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::FreePolygonEnabled,
    100,
    Capability::Shapes | Capability::Hooks,
    "enhancements",
    "解除多边形工具限制",
    "画多边图形时可以自由加点，不再限制间隔和数量",
    "",
    110,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::FreePolygonPlugin>(context))
