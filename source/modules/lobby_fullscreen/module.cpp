#include "modules/lobby_fullscreen/contract.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/ui.h"

#include <atomic>
#include <memory>
#include <stdexcept>

namespace Strokora::Game::LobbyFullscreen {
namespace {

std::atomic<bool> active{false};

class FullscreenModule final : public Core::IModule {
public:
    explicit FullscreenModule(const Core::ModuleServices& context)
        : _backend(context.service<Backend>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _ui(context.service<Capabilities::Ui>()) {}

    Core::Result initialize() override {
        if (!_backend.ready || !_backend.tick || !_backend.activate ||
            !_backend.reset || !_backend.point || !_backend.ready())
            return Core::Result::failure("茶绘全屏绘画桥不可用");
        _hooks.before<Events::DrawWorldCoordsContext>(25, [this](auto& event) {
            if (!isActive() || !event.shouldCallOriginal())
                return;
            const int result = _backend.point(event.drawModule, event.point);
            if (result >= 0)
                event.overrideReturn(result != 0);
        });
        _hooks.before<Events::DrawSurfaceHitContext>(25, [this](auto& event) {
            if (!isActive() || !event.shouldCallOriginal())
                return;
            Events::Vector2 point{};
            const int result = _backend.point({}, point);
            if (result >= 0)
                event.overrideReturn(result != 0);
        });
        return Core::Result::ok();
    }

    Core::Result enable() override {
        refresh(false);
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick& event) override {
        refresh(event.isUserInputAvailable && !_ui.isGameMouseBlocked());
    }

    Core::Result disable() override {
        releaseRightClick();
        active.store(false, std::memory_order_release);
        _backend.reset();
        return Core::Result::ok();
    }

    void prepareShutdown() noexcept override {
        active.store(false, std::memory_order_release);
    }
    void suspendAfterFault() noexcept override { retire(); }
    void shutdown() override { retire(); }

private:
    void refresh(bool inputAvailable) {
        const int state = _backend.tick(inputAvailable);
        if (state < 0)
            throw std::runtime_error("无法读取活动茶绘画布");
        if (state == 0) {
            releaseRightClick();
            active.store(false, std::memory_order_release);
            return;
        }
        if (state == 2 || !isActive()) {
            active.store(false, std::memory_order_release);
            if (!_backend.activate())
                throw std::runtime_error("无法暂停互斥功能，茶绘全屏绘画未启用");
            active.store(true, std::memory_order_release);
        }
    }

    void retire() noexcept {
        releaseRightClick();
        active.store(false, std::memory_order_release);
        try { if (_backend.reset) _backend.reset(); } catch (...) {}
    }

    void releaseRightClick() noexcept {
        if (isActive() && _ui.isRightButtonDown())
            _ui.suppressNextRightClickToggle();
    }

    Backend& _backend;
    Capabilities::Hooks& _hooks;
    Capabilities::Ui& _ui;
};

}

bool isActive() noexcept { return active.load(std::memory_order_acquire); }

}

STROKORA_MODULE_ENTRY(
    Strokora::Core::ActivationPolicy::Toggle,
    Strokora::Core::PersistencePolicy::SessionOnly,
    false, 3,
    Strokora::Game::Capability::Hooks | Strokora::Game::Capability::Ui,
    "enhancements", "茶绘全屏绘画（临时）",
    "仅茶绘生效，放开画板输入范围，临时暂停互斥功能，退出后恢复",
    Strokora::Game::LobbyFullscreen::ConConfirmation, 47,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::LobbyFullscreen::FullscreenModule>(context))
