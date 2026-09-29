#pragma once

#include "runtime/module_id.generated.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace Strokora::Core {

class Result {
public:
    bool isSuccess = true;
    std::string message;

    static Result ok(std::string message = {}) {
        return {true, std::move(message)};
    }
    static Result failure(std::string message) {
        return {false, std::move(message)};
    }
    explicit operator bool() const noexcept { return isSuccess; }
};

enum class ActivationPolicy : std::uint8_t {
    Toggle,
    Automatic,
};

enum class PersistencePolicy : std::uint8_t {
    None,
    Persistent,
    SessionOnly,
    NativeGameSetting,
};

enum class ModuleControl : std::uint8_t {
    None,
    Toggle,
    Snapshot,
};

struct ModuleDescriptor {
    ModuleId id{};
    ActivationPolicy activation = ActivationPolicy::Toggle;
    PersistencePolicy persistence = PersistencePolicy::None;
    std::uint64_t requirements = 0;
    bool defaultEnabled = false;
    int lifecycleOrder = 0;
    std::string_view page;
    std::string_view title;
    std::string_view description;
    std::string_view warning;
    int uiOrder = 0;
    ModuleControl control = ModuleControl::None;
};

enum class ModuleState : std::uint8_t {
    Registered,
    Initializing,
    Disabled,
    Enabling,
    Enabled,
    Disabling,
    Unavailable,
    Faulted,
    ShuttingDown,
    Stopped,
};

struct ModuleStatus {
    ModuleDescriptor descriptor{};
    ModuleState state = ModuleState::Registered;
    std::string error;

    bool isEnabled() const noexcept {
        return state == ModuleState::Enabled;
    }
    bool isAvailable() const noexcept {
        return state == ModuleState::Disabled ||
               state == ModuleState::Enabling ||
               state == ModuleState::Enabled ||
               state == ModuleState::Disabling;
    }
};

struct ModuleTick {
    bool isUserInputAvailable = false;
};

}
