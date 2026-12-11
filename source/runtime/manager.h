#pragma once

#include "runtime/catalog.h"
#include "runtime/services.h"
#include "runtime/dispatch.h"
#include "runtime/game/configurable.h"
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace Strokora::Game::Internal {

using namespace Events;

class ModuleManager final {
public:
    using EnabledResolver =
        std::function<bool(const Core::ModuleDescriptor&)>;
    using StateObserver =
        std::function<void(const Core::ModuleDescriptor&, bool)>;
    using SettingLoader = std::function<Core::SettingValue(const Core::SettingDefinition&)>;
    using SettingObserver = std::function<Core::Result(const Core::SettingDefinition&, const Core::SettingValue&)>;
    using BindingValidator = std::function<Core::Result(Capability)>;
    using HookValidator = std::function<Core::Result(Core::ModuleId)>;

    ModuleManager() = default;
    ~ModuleManager() = default;
    ModuleManager(const ModuleManager&) = delete;
    ModuleManager& operator=(const ModuleManager&) = delete;

    Core::Result registerBuiltins(
        CapabilityAccess capabilities,
        HookBus& hooks);
    Core::Result initialize(const EnabledResolver& enabledResolver, const SettingLoader& settingLoader = {},
        const BindingValidator& bindingValidator = {}, const HookValidator& hookValidator = {});
    Core::SettingsSnapshot settings(Core::ModuleId id) const;
    Core::Result requestSetting(Core::ModuleId id, Core::SettingId key, Core::SettingValue value);
    void drainSettings();
    void setSettingObserver(SettingObserver observer);
    Core::Result setEnabled(Core::ModuleId id, bool isEnabled);
    Core::Result requestEnabled(Core::ModuleId id, bool isEnabled);
    bool isEnabled(Core::ModuleId id) const;
    void reportFault(Core::ModuleId id, std::string message);
    void tick(const Core::ModuleTick& event);
    void present();
    void overlay();
    Core::Result configChanged(Core::ModuleId id, ConfigKey key, bool value);
    Core::Result integerConfigChanged(Core::ModuleId id, ConfigKey key, int value);
    std::optional<Core::ModuleStatus> status(Core::ModuleId id) const;
    std::vector<Core::ModuleStatus> statuses() const;
    void prepareShutdown() noexcept;
    void shutdown();
    void setStateObserver(StateObserver observer);

private:
    enum class Phase : std::uint8_t {
        Collecting,
        Initializing,
        Running,
        ShuttingDown,
        Stopped,
    };

    struct Record {
        Core::ModuleDescriptor manifest{};
        std::unique_ptr<HookAccess> hookAccess;
        CapabilityAccess capabilityAccess{};
        std::unique_ptr<Core::IModule> module;
        Core::ModuleState state = Core::ModuleState::Registered;
        std::string error;
        bool needsFaultDisable = false;
        Core::SettingsSnapshot settings;
    };

    struct PendingEnable {
        Core::ModuleId id{};
        bool enabled = false;
    };

    struct PendingSetting {
        Core::ModuleId owner;
        Core::SettingId key;
        Core::SettingValue value;
    };

    class DispatchLease final {
    public:
        DispatchLease() noexcept = default;
        DispatchLease(
            ModuleManager& owner,
            std::vector<Record*> records) noexcept;
        ~DispatchLease() noexcept;
        DispatchLease(DispatchLease&& other) noexcept;
        DispatchLease(const DispatchLease&) = delete;
        DispatchLease& operator=(const DispatchLease&) = delete;
        DispatchLease& operator=(DispatchLease&&) = delete;
        const std::vector<Record*>& records() const noexcept {
            return _records;
        }

    private:
        ModuleManager* _owner = nullptr;
        std::vector<Record*> _records;
    };

    Record* findLocked(Core::ModuleId id);
    void registerSettings(Record& record);
    const Record* findLocked(Core::ModuleId id) const;
    Core::Result registerFactories(
        CapabilityAccess capabilities,
        HookBus& hooks,
        const ModuleFactoryEntry* factories,
        std::size_t factoryCount,
        bool requireCompleteCatalog);
    DispatchLease beginDispatch();
    void endDispatch() noexcept;
    void markFault(Record& record, const char* callback, const char* detail) noexcept;
    void drainFaultCleanup();
    Core::Result applyEnabled(Record& record, bool isEnabled);
    std::vector<PendingEnable> takePending();

    mutable std::mutex _mutex;
    std::condition_variable _dispatchDrained;
    std::vector<std::unique_ptr<Record>> _records;
    std::vector<PendingEnable> _pending;
    std::vector<PendingSetting> _pendingSettings;
    Phase _phase = Phase::Collecting;
    std::size_t _activeDispatches = 0;
    StateObserver _stateObserver;
    SettingObserver _settingObserver;
    HookBus* _hooks = nullptr;
};


}
