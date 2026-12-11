#pragma once

#include "runtime/config.h"
#include "runtime/contract/lifecycle.h"
#include <optional>

namespace Strokora::Game {

class LegacyOptions {
public:
    virtual ~LegacyOptions() = default;
    virtual std::optional<bool> config(Core::ModuleId owner, ConfigKey key) const = 0;
    virtual std::optional<int> integerConfig(Core::ModuleId owner, ConfigKey key) const = 0;
    virtual Core::Result config(Core::ModuleId owner, ConfigKey key, bool value) = 0;
    virtual Core::Result config(Core::ModuleId owner, ConfigKey key, int value) = 0;
};

}
