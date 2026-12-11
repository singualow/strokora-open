#include "modules/button_limits/internal.h"
#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include <stdexcept>
#include <utility>

namespace Strokora::Game::ButtonLimits {
namespace {

class ButtonLimitsModule final : public Core::IModule {
public:
    explicit ButtonLimitsModule(Backend backend) : _backend(std::move(backend)) {}
    Core::Result initialize() override {
        return _backend ? Core::Result::ok() : Core::Result::failure("游戏按钮冷却桥不可用");
    }
    Core::Result enable() override {
        _needsRestore = true;
        return _backend.apply(true);
    }
    void tick(const Core::ModuleTick&) override {
        const auto result = _backend.apply(true);
        if (!result) throw std::runtime_error(result.message);
    }
    Core::Result disable() override {
        if (!_needsRestore) return Core::Result::ok();
        const auto result = _backend.apply(false);
        if (result) _needsRestore = false;
        return result;
    }
    void suspendAfterFault() noexcept override { try { disable(); } catch (...) {} }
    void shutdown() override { disable(); _backend = {}; }
private:
    Backend _backend;
    bool _needsRestore = false;
};

}

std::unique_ptr<Core::IModule> createModule(Backend backend) {
    return std::make_unique<ButtonLimitsModule>(std::move(backend));
}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle, Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::ButtonLimitsEnabled, 31, Capability::None,
    "settings", "取消游戏按钮点击限制", "取消准备就绪按钮的限时锁定和刷新房间后的等待时间", "", 70,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::ButtonLimits::createModule(context.service<Strokora::Game::ButtonLimits::Backend>()))
