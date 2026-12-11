#include "runtime/game/undo.h"
#include "runtime/game/adapter.h"
#include "runtime/game/contract/drawing.h"

namespace Strokora::Game::Internal {

void UndoService::initialize(HookBus& hooks, MonoApi& game) {
    shutdown();
    _hooks = &hooks;
    _game = &game;
    _subscription = hooks.subscribeCore(
        HookPoint::UndoAdd,
        HookPhase::Before,
        50,
        [this](HookInvocation& invocation) {
            auto& context = static_cast<UndoAddContext&>(invocation);
            if (!context.undo || !_game) {
                return;
            }
            if (_game->captureUndo(context.undoSystem, context.undo,
                    _depth.load(std::memory_order_acquire) != 0))
                context.cancelOriginal();
        });
}

void UndoService::shutdown() noexcept {
    if (_hooks && _subscription)
        _hooks->unsubscribe(_subscription);
    _subscription = {};
    _hooks = nullptr;
    _game = nullptr;
    _depth.store(0, std::memory_order_release);
}

Capabilities::Undo::Scope UndoService::begin() noexcept {
    _depth.fetch_add(1, std::memory_order_acq_rel);
    return Scope([this] {
        _depth.fetch_sub(1, std::memory_order_acq_rel);
    });
}


}
