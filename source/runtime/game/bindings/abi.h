#pragma once

#include "runtime/game/bindings/contract.h"

#include <cstdint>

namespace Strokora::Game::Bindings {

struct ValueLayoutContract {
    std::string_view assembly, type;
    int size = 0;
    unsigned alignment = 0;
    std::string_view enumBase;
};

struct ValueFieldContract {
    std::string_view owner, name, type;
    unsigned offset = 0;
};

namespace ValueLayouts {
#define STROKORA_VALUE(ID, ...) inline constexpr ValueLayoutContract ID{__VA_ARGS__};
#define STROKORA_VALUE_FIELD(...)
#include "runtime/game/bindings/abi.inc"
#undef STROKORA_VALUE_FIELD
#undef STROKORA_VALUE
}
inline constexpr ValueLayoutContract ConValueLayoutsList[]{
#define STROKORA_VALUE(ID, ...) ValueLayouts::ID,
#define STROKORA_VALUE_FIELD(...)
#include "runtime/game/bindings/abi.inc"
#undef STROKORA_VALUE_FIELD
#undef STROKORA_VALUE
};
inline constexpr ValueFieldContract ConValueFields[]{
#define STROKORA_VALUE(...)
#define STROKORA_VALUE_FIELD(ID, ...) {ValueLayouts::ID.type, __VA_ARGS__},
#include "runtime/game/bindings/abi.inc"
#undef STROKORA_VALUE_FIELD
#undef STROKORA_VALUE
};

static_assert(sizeof(void*) == 8 && sizeof(bool) == 1 && sizeof(float) == 4 &&
    sizeof(int) == 4 && sizeof(std::int64_t) == 8, "unsupported native ABI");

}
