#include "modules/level_unlock/internal.h"
#include "runtime/game/module.h"
#include "runtime/defaults.h"

#include <memory>
#include <stdexcept>
#include <utility>

namespace Strokora::Game::LevelUnlock {
namespace {

class LevelUnlockModule final : public Core::IModule {
public:
    explicit LevelUnlockModule(Backend backend) : _backend(std::move(backend)) {}
    Core::Result initialize() override {
        return _backend ? Core::Result::ok()
            : Core::Result::failure("房间等级选择桥不可用");
    }

    Core::Result enable() override {
        _needsRestore = true;
        return _backend.apply(true);
    }

    Core::Result disable() override {
        if (!_needsRestore)
            return Core::Result::ok();
        const Core::Result result = _backend.apply(false);
        if (result)
            _needsRestore = false;
        return result;
    }

    void tick(const Core::ModuleTick&) override {
        const Core::Result result = _backend.apply(true);
        if (!result)
            throw std::runtime_error(result.message);
    }

    void suspendAfterFault() noexcept override {
        try { disable(); } catch (...) {}
    }

    void shutdown() override {
        disable();
        _backend = {};
    }

private:
    Backend _backend;
    bool _needsRestore = false;
};

}

std::unique_ptr<Core::IModule> createModule(Backend backend) {
    return std::make_unique<LevelUnlockModule>(std::move(backend));
}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::LevelUnlockEnabled,
    30,
    Capability::None,
    "settings",
    "跨等级创建房间",
    "无视自身等级，可以创建任意等级的房间",
    "",
    60,
    Strokora::Core::ModuleControl::Toggle,
    Strokora::Game::LevelUnlock::createModule(context.service<Strokora::Game::LevelUnlock::Backend>()))
