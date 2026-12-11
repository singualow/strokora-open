#include "modules/ending_guard/contract.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/subscriptions.h"

#include <memory>

namespace Strokora::Game::EndingGuard {
namespace {

class EndingGuardModule final : public Core::IModule {
public:
    explicit EndingGuardModule(const Core::ModuleServices& services)
        : _backend(services.service<Backend>()),
          _hooks(services.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        if (!_backend.ready || !_backend.configure || !_backend.setup || !_backend.reset || !_backend.ready())
            return Core::Result::failure("接龙颁奖展示桥不可用");
        _hooks.before<SetupContext>(100, [this](auto& event) {
            if (!event.shouldCallOriginal())
                return;
            try {
                if (_backend.setup(event.manager))
                    event.cancelOriginal();
            } catch (...) {
                event.cancelOriginal();
                throw;
            }
        });
        return Core::Result::ok();
    }

    Core::Result enable() override {
        return _backend.configure(true) ? Core::Result::ok()
            : Core::Result::failure("无法启用颁奖防卡顿");
    }
    Core::Result disable() override {
        return _backend.configure(false) ? Core::Result::ok()
            : Core::Result::failure("无法关闭颁奖防卡顿");
    }
    void suspendAfterFault() noexcept override { retire(); }
    void shutdown() override { retire(); }

private:
    void retire() noexcept {
        try { _backend.reset(); } catch (...) {}
    }
    Backend& _backend;
    Capabilities::Hooks& _hooks;
};

}
}

STROKORA_MODULE_ENTRY(
    Strokora::Core::ActivationPolicy::Toggle,
    Strokora::Core::PersistencePolicy::Persistent,
    true, 116,
    Strokora::Game::Capability::Hooks,
    "enhancements", "防止长时间绘画返回房间时卡死",
    "在长时间的房间内，彻底消除颁奖界面的卡顿，再也不用强制关闭游戏了",
    "", 121, Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::EndingGuard::EndingGuardModule>(context))
