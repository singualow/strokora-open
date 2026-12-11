#pragma once

#include "runtime/contract/lifecycle.h"
#include "runtime/contract/settings.h"

#include <stdexcept>
#include <typeinfo>

namespace Strokora::Core {

class IModule {
public:
    virtual ~IModule() = default;
    virtual std::vector<SettingDefinition> settings() const { return {}; }
    virtual Result applySetting(SettingId, const SettingValue&) {
        return Result::failure("module has no declared setting");
    }
    virtual Result initialize() { return Result::ok(); }
    virtual Result enable() { return Result::ok(); }
    virtual Result disable() { return Result::ok(); }
    virtual void suspendAfterFault() noexcept {}
    virtual void prepareShutdown() noexcept {}
    virtual void tick(const ModuleTick&) {}
    virtual void present() {}
    virtual void overlay() {}
    virtual void shutdown() {}
};

class ModuleServices final {
public:
    ModuleServices(const ModuleDescriptor& descriptor, void* access) noexcept;

    template <typename Service>
    Service& service() const {
        void* value = resolve(typeid(Service));
        if (!value)
            throw std::logic_error("requested module service is unavailable");
        return *static_cast<Service*>(value);
    }

private:
    void* resolve(const std::type_info& type) const;

    const ModuleDescriptor* _descriptor = nullptr;
    void* _access = nullptr;
};

}
