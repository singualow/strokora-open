#pragma once

#include "runtime/game/contract/objects.h"
#include "runtime/game/contract/context.h"

namespace Strokora::Game::Events {

class MinPlayersContext final : public ReturningHookInvocation<int> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::MinPlayers;
    explicit MinPlayersContext(std::uint8_t gameMode) : mode(gameMode) {}
    std::uint8_t mode = 0;
};

}
