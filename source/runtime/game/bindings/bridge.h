#pragma once

#include "runtime/game/bindings/contract.h"

#include <cstdint>

namespace Strokora::Game::Bindings {

enum class BridgeGroup : std::uint8_t {
#define STROKORA_BINDING_GROUP(GROUP, DEPENDENCIES) GROUP,
#include "runtime/game/bindings/groups.inc"
#undef STROKORA_BINDING_GROUP
    Count
};

enum class BridgeMethod : std::size_t {
#define STROKORA_BRIDGE(SLOT, ...) SLOT,
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
    Count
};

enum class BindingUse { Required, Optional, Validator };
struct BridgeContract { BridgeGroup group; BindingUse use; MethodContract method; };

inline constexpr BridgeContract ConBridgeContracts[]{
#define STROKORA_BRIDGE(SLOT, GROUP, USE, ...) {BridgeGroup::GROUP, BindingUse::USE, method("Strokora.GameBridge", __VA_ARGS__)},
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
};

using GroupMask = std::uint32_t;
inline constexpr GroupMask groupBit(BridgeGroup group) noexcept { return GroupMask{1} << static_cast<unsigned>(group); }
inline constexpr std::size_t ConBridgeGroupCount = static_cast<std::size_t>(BridgeGroup::Count);
inline constexpr std::size_t ConBridgeMethodCount = static_cast<std::size_t>(BridgeMethod::Count);
static_assert(ConBridgeGroupCount < 32 && std::size(ConBridgeContracts) == ConBridgeMethodCount);

inline constexpr GroupMask ConGroupDependencies[]{
#define STROKORA_BINDING_GROUP(GROUP, DEPENDENCIES) DEPENDENCIES,
#include "runtime/game/bindings/groups.inc"
#undef STROKORA_BINDING_GROUP
};

inline constexpr const char* groupName(BridgeGroup group) noexcept {
    switch (group) {
#define STROKORA_BINDING_GROUP(GROUP, DEPENDENCIES) case BridgeGroup::GROUP: return #GROUP;
#include "runtime/game/bindings/groups.inc"
#undef STROKORA_BINDING_GROUP
    default: return "Unknown";
    }
}

constexpr bool validGroupGraph() noexcept {
    const GroupMask known = (GroupMask{1} << ConBridgeGroupCount) - 1;
    for (std::size_t i = 0; i < ConBridgeGroupCount; ++i) {
        GroupMask visited = ConGroupDependencies[i];
        if ((visited & ~known) != 0) return false;
        for (std::size_t pass = 0; pass < ConBridgeGroupCount; ++pass)
            for (std::size_t j = 0; j < ConBridgeGroupCount; ++j)
                if ((visited & groupBit(static_cast<BridgeGroup>(j))) != 0) visited |= ConGroupDependencies[j];
        if ((visited & groupBit(static_cast<BridgeGroup>(i))) != 0) return false;
    }
    return true;
}
static_assert(validGroupGraph(), "binding dependencies must be known and acyclic");

constexpr bool validValidators() noexcept {
    for (const auto& entry : ConBridgeContracts) {
        if (entry.use == BindingUse::Validator && (!entry.method.isStatic ||
            entry.method.parameterCount != 0 || entry.method.result != "System.Boolean")) return false;
    }
    return true;
}
static_assert(validValidators(), "binding validators must be static parameterless Boolean methods");

inline GroupMask availableGroups(const std::array<bool, ConBridgeMethodCount>& methods) noexcept {
    const GroupMask known = (GroupMask{1} << ConBridgeGroupCount) - 1;
    GroupMask available = known;
    for (std::size_t i = 0; i < ConBridgeMethodCount; ++i)
        if (!methods[i] && ConBridgeContracts[i].use != BindingUse::Optional)
            available &= ~groupBit(ConBridgeContracts[i].group);
    for (std::size_t pass = 0; pass < ConBridgeGroupCount; ++pass) {
        const auto before = available;
        for (std::size_t i = 0; i < ConBridgeGroupCount; ++i) {
            const auto dependencies = ConGroupDependencies[i];
            if ((dependencies & ~known) != 0 || (dependencies & available) != dependencies)
                available &= ~groupBit(static_cast<BridgeGroup>(i));
        }
        if (before == available) break;
    }
    return available;
}

template <typename Validate>
GroupMask validatedGroups(std::array<bool, ConBridgeMethodCount> methods, Validate validate) {
    const auto eligible = availableGroups(methods);
    for (std::size_t i = 0; i < ConBridgeMethodCount; ++i)
        if (ConBridgeContracts[i].use == BindingUse::Validator &&
            (eligible & groupBit(ConBridgeContracts[i].group)) != 0 && !validate(i)) methods[i] = false;
    return availableGroups(methods);
}

}
