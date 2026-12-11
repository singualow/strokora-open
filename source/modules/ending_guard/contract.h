#pragma once

#include "runtime/game/contract/context.h"
#include "runtime/game/contract/objects.h"

#include <functional>

namespace Strokora::Game::EndingGuard {

struct ManagerTag;
using ManagerRef = Events::ObjectRef<ManagerTag>;

class SetupContext final : public Events::HookInvocation {
public:
    static constexpr Events::HookPoint ConHookPoint = Events::HookPoint::EndingAccolades;
    explicit SetupContext(ManagerRef target) noexcept : manager(target) {}
    ManagerRef manager;
};

struct Backend {
    std::function<bool()> ready;
    std::function<bool(bool)> configure;
    std::function<bool(ManagerRef)> setup;
    std::function<void()> reset;
};

}
