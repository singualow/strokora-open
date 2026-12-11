#include "modules/sketchbook_layers/contract.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/module.h"

#include <memory>

namespace Strokora::Game::SketchbookLayers {
namespace {

class SketchbookLayersModule final : public Core::IModule {
public:
    explicit SketchbookLayersModule(const Core::ModuleServices& context)
        : _hooks(context.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        _hooks.before<SaveDuplicateContext>(100, [](SaveDuplicateContext& event) {
            if (!event.isPixelArt)
                event.matchDrawingLayerOverride = false;
        });
        return Core::Result::ok();
    }

private:
    Capabilities::Hooks& _hooks;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    true, 16, Capability::Hooks,
    "enhancements", "按图层顺序保存佳作",
    "修复原版游戏在比赛记录中保存佳作时导致图层错乱的问题",
    "", 45, Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::SketchbookLayers::SketchbookLayersModule>(context))
