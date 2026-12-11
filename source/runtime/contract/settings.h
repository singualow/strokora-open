#pragma once

#include "runtime/module_id.generated.h"

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace Strokora::Core {

class Result;

struct SettingId {
    std::uint16_t value = 0;
    friend constexpr bool operator==(SettingId a, SettingId b) noexcept { return a.value == b.value; }
    friend constexpr bool operator!=(SettingId a, SettingId b) noexcept { return !(a == b); }
};

template <typename T> struct SettingKey { SettingId id; };
using SettingValue = std::variant<bool, int>;
enum class SettingType : std::uint8_t { Boolean, Integer };
enum class SettingStorage : std::uint8_t { Persistent, Session };

struct SettingDefinition {
    ModuleId owner{};
    SettingId id{};
    std::string storageKey;
    SettingType type = SettingType::Boolean;
    SettingValue defaultValue = false;
    int minimum = 0;
    int maximum = 1;
    std::string label;
    std::string description;
    SettingStorage storage = SettingStorage::Persistent;

    bool accepts(const SettingValue& value) const noexcept {
        if (type == SettingType::Boolean)
            return std::holds_alternative<bool>(value);
        const auto* integer = std::get_if<int>(&value);
        return type == SettingType::Integer && integer && *integer >= minimum && *integer <= maximum;
    }
};

struct SettingState {
    SettingDefinition definition;
    SettingValue value = false;
    bool editable = false;
    bool pending = false;
    std::string error;
};

struct SettingsSnapshot {
    std::uint64_t revision = 0;
    std::vector<SettingState> values;

    template <typename T> T valueOr(SettingKey<T> key, T fallback) const {
        for (const auto& setting : values)
            if (setting.definition.id == key.id)
                if (const auto* value = std::get_if<T>(&setting.value)) return *value;
        return fallback;
    }
};

class SettingsPort {
public:
    virtual ~SettingsPort() = default;
    virtual SettingsSnapshot snapshot() const = 0;
    virtual Result submit(SettingId key, SettingValue value) = 0;
};

}
