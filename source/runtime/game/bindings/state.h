#pragma once

#include "runtime/game/bindings/contract.h"
#include <cstdint>

namespace Strokora::Game::Bindings {

enum class StateGroup { Common, Chain, Guessing, Phase, Drawing };
inline constexpr std::uint32_t stateGroupBit(StateGroup group) { return 1u << static_cast<unsigned>(group); }
inline constexpr std::uint32_t ConAllStateGroups = (1u << 5) - 1;
enum class StateField {
#define STROKORA_STATE_FIELD(ID, ...) ID,
#include "runtime/game/bindings/state.inc"
#undef STROKORA_STATE_FIELD
};
struct StateFieldContract { StateGroup group; FieldContract field; };
inline constexpr StateFieldContract ConStateFields[]{
#define STROKORA_STATE_FIELD(ID, GROUP, ...) {StateGroup::GROUP, {"Assembly-CSharp", __VA_ARGS__}},
#include "runtime/game/bindings/state.inc"
#undef STROKORA_STATE_FIELD
};
enum class StateGetter {
#define STROKORA_STATE_GETTER(ID, ...) ID,
#include "runtime/game/bindings/getters.inc"
#undef STROKORA_STATE_GETTER
};
struct StateGetterContract { StateGroup group; std::string_view receiver; MethodContract method; };
inline constexpr StateGetterContract ConStateGetters[]{
#define STROKORA_STATE_GETTER(ID, GROUP, RECEIVER, ...) {StateGroup::GROUP, RECEIVER, method("Assembly-CSharp", __VA_ARGS__)},
#include "runtime/game/bindings/getters.inc"
#undef STROKORA_STATE_GETTER
};

}
