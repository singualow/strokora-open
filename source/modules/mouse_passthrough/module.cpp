#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/ui.h"

#include <memory>
#include <string>

namespace Strokora::Game {
namespace {

class MousePassthroughPlugin final : public Core::IModule {
public:
    explicit MousePassthroughPlugin(Capabilities::Ui& ui) : _ui(ui) {}

    Core::Result enable() override {
        return _ui.setMousePassthrough(true);
    }

    Core::Result disable() override {
        return _ui.setMousePassthrough(false);
    }

private:
    Capabilities::Ui& _ui;
};

std::unique_ptr<Core::IModule> createMousePassthrough(
    const Core::ModuleServices& context) {
    return std::make_unique<MousePassthroughPlugin>(context.service<Capabilities::Ui>());
}

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::SessionOnly,
    Strokora::SwitchDefaults::MousePassthroughEnabled,
    10,
    Capability::Ui,
    "settings",
    "鼠标穿透",
    "让展开的插件界面不再拦截游戏鼠标输入",
    "",
    10,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::createMousePassthrough(context))
