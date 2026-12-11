#pragma once

#include "runtime/game/contract/objects.h"
#include "runtime/game/contract/context.h"

namespace Strokora::Game::Events {

class GamePausedContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::GamePaused;
};

class GameShortcutInputContext final
    : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::GameShortcutInput;
    GameShortcutInputContext(std::uint8_t action, bool hold)
        : shortcutAction(action), isHold(hold) {}
    std::uint8_t shortcutAction = 0;
    bool isHold = false;
};

class GetPrimaryDownContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::GetPrimaryDown;
};

class GetAnyPressureContext final : public ReturningHookInvocation<float> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::GetAnyPressure;
};

}
