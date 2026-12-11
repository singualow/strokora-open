#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "modules/reconnect_drawing/internal.h"
#include "modules/reconnect_drawing/contract.h"
#include "runtime/game/contract/controls.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/subscriptions.h"

#include <memory>
#include <mutex>

namespace Strokora::Game::ReconnectDrawing {
namespace {
std::mutex noticeMutex;
std::string publishedNotice;
}

void publishNotice(std::string text) {
    std::lock_guard<std::mutex> lock(noticeMutex);
    publishedNotice = std::move(text);
}

std::string notice() {
    std::lock_guard<std::mutex> lock(noticeMutex);
    return publishedNotice;
}

}

namespace Strokora::Game {

using namespace Capabilities;

namespace {

class ReconnectDrawingPlugin final : public Core::IModule {
public:
    explicit ReconnectDrawingPlugin(
        const Core::ModuleServices& context)
        : _hooks(context.service<Capabilities::Hooks>()),
          _backend(context.service<ReconnectDrawing::Backend>()) {}

    Core::Result initialize() override {
        if (!_backend.isReady || !_backend.tick || !_backend.reset ||
            !_backend.shouldIgnorePause || !_backend.beginDrawing || !_backend.endDrawing || !_backend.isReady())
            return Core::Result::failure("掉线暂停绘画桥不可用");
        _hooks.before<Events::DrawUpdateContext>(0, [this](Events::DrawUpdateContext& context) {
            if (!context.shouldCallOriginal()) return;
            const auto action = _backend.beginDrawing(context.drawModule);
            if (action == ReconnectDrawing::Backend::Drawing::Block)
                context.cancelOriginal();
            else if (action == ReconnectDrawing::Backend::Drawing::Scoped)
                context.onExit(&_backend, [](void* owner, bool completed) noexcept {
                    try { static_cast<ReconnectDrawing::Backend*>(owner)->endDrawing(completed); }
                    catch (...) {}
                });
        });
        _hooks.after<Events::GamePausedContext>(100, [this](Events::GamePausedContext& context) {
            if (context.resultOr(false) && _backend.shouldIgnorePause())
                context.overrideReturn(false);
        });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick&) override {
        if (auto notice = _backend.tick()) ReconnectDrawing::publishNotice(std::move(*notice));
    }

    void shutdown() override {
        ReconnectDrawing::publishNotice({});
        _backend.reset();
    }

    void prepareShutdown() noexcept override {
        ReconnectDrawing::publishNotice({});
    }

    void suspendAfterFault() noexcept override {
        ReconnectDrawing::publishNotice({});
    }

protected:
    Core::Result disable() override {
        ReconnectDrawing::publishNotice({});
        _backend.reset();
        return Core::Result::ok();
    }

private:
    Capabilities::Hooks& _hooks;
    ReconnectDrawing::Backend& _backend;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    Strokora::SwitchDefaults::ReconnectDrawingEnabled,
    4,
    Capability::Hooks,
    "enhancements",
    "忽略玩家掉线提示",
    "当自己不是房主时，在玩家掉线时仍能继续绘画",
    "",
    55,
    Strokora::Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::ReconnectDrawingPlugin>(context))
