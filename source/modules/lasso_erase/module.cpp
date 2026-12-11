#include "modules/lasso_erase/internal.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/drawing.h"
#include <stdexcept>

namespace Strokora::Game::LassoErase {
class Module final : public Core::IModule {
public:
    explicit Module(const Core::ModuleServices& services)
        : backend(services.service<Backend>()), hooks(services.service<Capabilities::Hooks>()) {}
    Core::Result initialize() override {
        if (!backend.ready()) return Core::Result::failure("套索删除桥不可用");
        hooks.before<Events::MultiEraserActivateContext>(10, [this](auto& event) {
            if (event.shouldCallOriginal() && backend.activate(event.eraser)) event.cancelOriginal();
        });
        hooks.before<Events::EraseDrawableContext>(200, [this](auto& event) {
            if (!updating || !event.shouldCallOriginal()) return;
            try {
                if (backend.eraseBatchItem(event.drawModule, event.drawable)) event.cancelOriginal();
            } catch (...) {
                event.cancelOriginal();
                throw;
            }
        });
        hooks.before<Events::MultiEraserUpdateContext>(10, [this](auto& event) {
            if (!event.shouldCallOriginal()) return;
            struct Updating { bool& flag; ~Updating() { flag = false; } } guard{updating};
            updating = true;
            try {
                if (backend.update(event.eraser, available)) event.cancelOriginal();
            } catch (...) {
                event.cancelOriginal();
                throw;
            }
        });
        hooks.after<Events::ActivateToolContext>(200, [this](auto& event) {
            if (event.isOriginalCalled()) backend.reset();
        });
        return Core::Result::ok();
    }
    void tick(const Core::ModuleTick& frame) override { available = frame.isUserInputAvailable; }
    Core::Result disable() override { backend.restore(); return Core::Result::ok(); }
    void suspendAfterFault() noexcept override { try { backend.restore(); } catch (...) {} }
    void shutdown() override { backend.reset(); }
private:
    Backend backend;
    Capabilities::Hooks& hooks;
    bool available = false, updating = false;
};
}
STROKORA_MODULE_ENTRY(Core::ActivationPolicy::Toggle, Core::PersistencePolicy::Persistent, false, 90,
    Capability::Hooks, "enhancements", "替换线条删除工具为套索", "松开后整笔删除与套索选区相交的笔画", "", 115, Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::LassoErase::Module>(context))
