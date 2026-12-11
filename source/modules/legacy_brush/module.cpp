#include "modules/legacy_brush/internal.h"
#include "runtime/game/module.h"

#include <stdexcept>

namespace Strokora::Game::LegacyBrush {
class Module final : public Core::IModule {
public:
    explicit Module(const Backend& backend) : _backend(backend) {}
    Core::Result initialize() override {
        return _backend.ready() ? Core::Result::ok() : Core::Result::failure("旧版画笔光标不可用");
    }
    Core::Result enable() override {
        _active = true;
        return _backend.apply(true);
    }
    void tick(const Core::ModuleTick&) override {
        const auto result = _backend.apply(true);
        if (!result) throw std::runtime_error(result.message);
    }
    Core::Result disable() override {
        if (!_active) return Core::Result::ok();
        const auto result = _backend.apply(false);
        if (result) _active = false;
        return result;
    }
    void suspendAfterFault() noexcept override { try { disable(); } catch (...) {} }
    void shutdown() override { disable(); }
private:
    Backend _backend;
    bool _active = false;
};
}

STROKORA_MODULE_ENTRY(Strokora::Core::ActivationPolicy::Toggle, Strokora::Core::PersistencePolicy::Persistent,
    false, 40, Strokora::Game::Capability::None, "enhancements", "将圆圈画笔还原为正常画笔",
    "在画布上使用笔尖光标，已应用的皮肤继续生效", "", 46, Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::LegacyBrush::Module>(context.service<Strokora::Game::LegacyBrush::Backend>()))
