#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/events.h"

#include <memory>
#include <string>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

class MinimumPlayersPlugin final : public Core::IModule {
public:
    explicit MinimumPlayersPlugin(const Core::ModuleServices& context)
        : _hooks(context.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        _hooks.before<MinPlayersContext>(
            ConPriority,
            [](MinPlayersContext& context) {

                if (context.mode == 0 || context.mode == 1 || context.mode == 5)
                    context.overrideReturn(1);
            });
        return Core::Result::ok();
    }

private:
    static constexpr int ConPriority = 100;

    Capabilities::Hooks& _hooks;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::MinimumPlayersEnabled,
    30,
    Capability::Hooks,
    "enhancements",
    "解锁任意人数开局",
    "无需等待其他玩家，也能直接开始支持的游戏模式",
    "",
    50,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::MinimumPlayersPlugin>(context))
