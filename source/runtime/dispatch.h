#pragma once

#include "runtime/game/contract/subscriptions.h"
#include "runtime/contract/lifecycle.h"
#include <array>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Strokora::Game::Internal {

using namespace Events;

struct HookDispatchError {
    HookPoint point = HookPoint::MinPlayers;
    HookPhase phase = HookPhase::Before;
    Core::ModuleId owner{};
    std::string message;
};

class HookBus final {
public:
    using Callback = std::function<void(HookInvocation&)>;
    using ErrorHandler = std::function<void(const HookDispatchError&)>;
    using EnabledQuery = std::function<bool(Core::ModuleId)>;

    SubscriptionToken subscribe(
        Core::ModuleId owner,
        HookPoint point,
        HookPhase phase,
        int priority,
        Callback callback);
    SubscriptionToken subscribeCore(
        HookPoint point,
        HookPhase phase,
        int priority,
        Callback callback);
    bool unsubscribe(SubscriptionToken token);
    void clear(Core::ModuleId owner);
    void clear();
    void setErrorHandler(ErrorHandler handler);
    void setEnabledQuery(EnabledQuery query);
    void waitForOwner(Core::ModuleId owner);
    HookMask requiredHooks() const;
    HookMask ownerHooks(Core::ModuleId owner) const;
    void sealHookSelection(HookMask selected);

    template <typename TContext>
    void dispatchBefore(TContext& context) const noexcept {
        dispatch(
            TContext::ConHookPoint,
            HookPhase::Before,
            context);
    }

    template <typename TContext>
    void dispatchAfter(TContext& context) const noexcept {
        dispatch(
            TContext::ConHookPoint,
            HookPhase::After,
            context);
    }

private:
    struct Entry {
        std::uint64_t id = 0;
        bool isCore = false;
        Core::ModuleId owner{};
        HookPoint point = HookPoint::MinPlayers;
        int priority = 0;
        Callback callback;
    };

    static constexpr std::size_t ConPointCount =
        static_cast<std::size_t>(HookPoint::AppQuit);

    void dispatch(
        HookPoint point,
        HookPhase phase,
        HookInvocation& context) const noexcept;

    mutable std::mutex _mutex;
    mutable std::condition_variable _ownerDrained;
    std::array<std::vector<Entry>, ConPointCount> _before;
    std::array<std::vector<Entry>, ConPointCount> _after;
    std::uint64_t _nextId = 1;
    ErrorHandler _errorHandler;
    EnabledQuery _enabledQuery;
    mutable std::array<std::size_t, Core::ConModuleCount> _ownerDispatches{};
    HookMask _selectedHooks = ConAllHookTargets;
};

class HookAccess final : public Capabilities::Hooks {
public:
    HookAccess(HookBus& bus, Core::ModuleId owner) noexcept
        : _bus(&bus), _owner(owner) {}

private:
    SubscriptionToken subscribe(
        HookPoint point,
        HookPhase phase,
        int priority,
        Callback callback) override;

    HookBus* _bus = nullptr;
    Core::ModuleId _owner{};
};

}
