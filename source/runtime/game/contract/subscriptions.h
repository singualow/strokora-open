#pragma once

#include "runtime/game/contract/context.h"
#include <functional>
#include <utility>

namespace Strokora::Game::Capabilities {

class Hooks {
public:
    virtual ~Hooks() = default;

    template <typename TContext, typename TCallback>
    Events::SubscriptionToken before(
        int priority,
        TCallback&& callback) {
        return subscribe(
            TContext::ConHookPoint,
            Events::HookPhase::Before,
            priority,
            [handler = std::forward<TCallback>(callback)](
                Events::HookInvocation& invocation) mutable {
                handler(static_cast<TContext&>(invocation));
            });
    }

    template <typename TContext, typename TCallback>
    Events::SubscriptionToken after(
        int priority,
        TCallback&& callback) {
        return subscribe(
            TContext::ConHookPoint,
            Events::HookPhase::After,
            priority,
            [handler = std::forward<TCallback>(callback)](
                Events::HookInvocation& invocation) mutable {
                handler(static_cast<TContext&>(invocation));
            });
    }

protected:
    using Callback = std::function<void(Events::HookInvocation&)>;
    virtual Events::SubscriptionToken subscribe(
        Events::HookPoint point,
        Events::HookPhase phase,
        int priority,
        Callback callback) = 0;
};

}
