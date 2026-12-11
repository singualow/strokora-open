#pragma once

#include "runtime/game/contract/hooks.h"
#include <cstdint>
#include <optional>
#include <utility>

namespace Strokora::Game::Events {

class HookInvocation {
public:
    bool shouldCallOriginal() const noexcept { return _isCallOriginal; }
    bool isOriginalCalled() const noexcept { return _isOriginalCalled; }
    void cancelOriginal() noexcept { _isCallOriginal = false; }
    void recordOriginalCalled() noexcept { _isOriginalCalled = true; }

protected:
    HookInvocation() = default;

private:
    bool _isCallOriginal = true;
    bool _isOriginalCalled = false;
};

template <typename TReturn>
class ReturningHookInvocation : public HookInvocation {
public:
    bool hasReturnValue() const noexcept { return _value.has_value(); }
    const std::optional<TReturn>& returnValue() const noexcept { return _value; }

    void recordOriginalResult(TReturn value) {
        recordOriginalCalled();
        _value = std::move(value);
    }

    void overrideReturn(TReturn value) {
        cancelOriginal();
        _value = std::move(value);
    }

    TReturn resultOr(TReturn fallback) const {
        return _value.value_or(std::move(fallback));
    }

private:
    std::optional<TReturn> _value;
};

class SubscriptionToken {
public:
    HookPoint point = HookPoint::MinPlayers;
    HookPhase phase = HookPhase::Before;
    std::uint64_t id = 0;

    explicit operator bool() const noexcept { return id != 0; }
};

}
