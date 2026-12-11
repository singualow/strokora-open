#pragma once

#include "runtime/contract/lifecycle.h"
#include <optional>
#include <vector>

namespace Strokora::Core {

class ModuleAdmin {
public:
    virtual ~ModuleAdmin() = default;
    virtual std::optional<ModuleStatus> status(ModuleId id) const = 0;
    virtual std::vector<ModuleStatus> statuses() const = 0;
    virtual std::vector<ModuleDescriptor> descriptors() const = 0;
    virtual bool setEnabled(ModuleId id, bool enabled) = 0;
};

}
