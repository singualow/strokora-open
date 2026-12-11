#pragma once

#include "runtime/game/contract/tools.h"
#include "runtime/dispatch.h"
#include <atomic>

namespace Strokora::Game::Internal {

using namespace Events;

class MonoApi;

class UndoService final : public Capabilities::Undo {
public:
    void initialize(HookBus& hooks, MonoApi& game);
    void shutdown() noexcept;
    Scope begin() noexcept override;

private:
    std::atomic<unsigned int> _depth{0};
    HookBus* _hooks = nullptr;
    MonoApi* _game = nullptr;
    SubscriptionToken _subscription{};
};

}
