#pragma once

#include "runtime/game/bindings/contract.h"
#include "runtime/game/contract/hooks.h"

namespace Strokora::Game::Bindings {

struct HookContract { Events::HookPoint point; MethodContract method; };

inline constexpr HookContract ConHookContracts[]{
#define STROKORA_HOOK(POINT, ...) {Events::HookPoint::POINT, method("Assembly-CSharp", __VA_ARGS__)},
#include "runtime/game/bindings/hooks.inc"
#undef STROKORA_HOOK
};

static_assert(std::size(ConHookContracts) == static_cast<std::size_t>(Events::HookPoint::AppQuit) + 1);

constexpr const MethodContract* hook(Events::HookPoint point) noexcept {
    const auto index = static_cast<std::size_t>(point);
    return index < std::size(ConHookContracts) && ConHookContracts[index].point == point ? &ConHookContracts[index].method : nullptr;
}

}
