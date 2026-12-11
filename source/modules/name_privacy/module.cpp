#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/privacy.h"

#include <memory>
#include <string>

namespace Strokora::Game {
namespace {

class NamePrivacyPlugin final : public Core::IModule {
public:
    explicit NamePrivacyPlugin(Capabilities::Privacy& privacy)
        : _privacy(privacy) {}

    Core::Result enable() override {
        return _privacy.setNameHidden(true);
    }

    Core::Result disable() override {
        return _privacy.setNameHidden(false);
    }

private:
    Capabilities::Privacy& _privacy;
};

std::unique_ptr<Core::IModule> createNamePrivacy(
    const Core::ModuleServices& context) {
    return std::make_unique<NamePrivacyPlugin>(context.service<Capabilities::Privacy>());
}

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::NamePrivacyEnabled,
    40,
    Capability::Privacy,
    "settings",
    "隐藏游戏名称",
    "只替换本机渲染，不修改昵称或网络数据",
    "",
    50,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::createNamePrivacy(context))
