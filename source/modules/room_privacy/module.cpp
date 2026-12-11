#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/privacy.h"

#include <memory>
#include <string>

namespace Strokora::Game {
namespace {

class RoomPrivacyPlugin final : public Core::IModule {
public:
    explicit RoomPrivacyPlugin(Capabilities::Privacy& privacy)
        : _privacy(privacy) {}

    Core::Result enable() override {
        return _privacy.setRoomCodeHidden(true);
    }

    Core::Result disable() override {
        if (_isShuttingDown)
            return Core::Result::ok();
        return _privacy.setRoomCodeHidden(false);
    }

    void prepareShutdown() noexcept override {
        _isShuttingDown = true;
    }

private:
    Capabilities::Privacy& _privacy;
    bool _isShuttingDown = false;
};

std::unique_ptr<Core::IModule> createRoomPrivacy(
    const Core::ModuleServices& context) {
    return std::make_unique<RoomPrivacyPlugin>(context.service<Capabilities::Privacy>());
}

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::NativeGameSetting,
    Strokora::SwitchDefaults::RoomPrivacyEnabled,
    30,
    Capability::Privacy,
    "settings",
    "隐藏房间号",
    "使用游戏原生房间号隐藏设置",
    "",
    40,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::createRoomPrivacy(context))
