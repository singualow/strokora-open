#include "runtime/manager.h"
#include <system_error>
#include "runtime/persistence.h"
#include "modules/native_layers/contract/session.h"
#include "modules/native_layers/contract/editing.h"
#include "modules/native_layers/contract/presentation.h"
#include "modules/native_layers/contract/settings.h"
#include "runtime/game/contract/scene.h"
#include "modules/immersive_mode/internal.h"
#include "modules/immersive_mode/contract.h"
#include <algorithm>
#include <exception>
#include <sstream>
#include <stdexcept>

namespace Strokora::Game::Internal {

namespace {

std::string callbackFailure(const char* callback, const char* detail) {
    std::string message = callback ? callback : "module callback";
    message += " failed";
    if (detail && *detail) {
        message += ": ";
        message += detail;
    }
    return message;
}

Capability availableCapabilities(const CapabilityAccess& access) {
    Capability result = Capability::None;
    if (access.hooks) result |= Capability::Hooks;
    if (access.input) result |= Capability::Input;
    if (access.undo) result |= Capability::Undo;
    if (access.brush) result |= Capability::Brush;
    if (access.moduleBackends &&
        access.moduleBackends->resolve(Core::ModuleIds::ConNativeLayers, typeid(Capabilities::LayerSession)) &&
        access.moduleBackends->resolve(Core::ModuleIds::ConNativeLayers, typeid(Capabilities::LayerEditing)) &&
        access.moduleBackends->resolve(Core::ModuleIds::ConNativeLayers, typeid(Capabilities::LayerPresentation)))
        result |= Capability::Layers;
    if (access.pressure) result |= Capability::Pressure;
    if (access.palette) result |= Capability::Palette;
    if (access.scissors) result |= Capability::Scissors;
    if (access.shapes) result |= Capability::Shapes;
    if (access.immersive) result |= Capability::Immersive;
    if (access.chain) result |= Capability::Chain;
    if (access.canvas) result |= Capability::Canvas;
    if (access.privacy) result |= Capability::Privacy;
    if (access.ui) result |= Capability::Ui;
    if (access.shortcuts) result |= Capability::Shortcuts;
    return result;
}

}

ModuleManager::DispatchLease::DispatchLease(
    ModuleManager& owner,
    std::vector<Record*> records) noexcept
    : _owner(&owner), _records(std::move(records)) {}

ModuleManager::DispatchLease::~DispatchLease() noexcept {
    if (_owner)
        _owner->endDispatch();
}

ModuleManager::DispatchLease::DispatchLease(
    DispatchLease&& other) noexcept
    : _owner(std::exchange(other._owner, nullptr)),
      _records(std::move(other._records)) {}

Core::Result ModuleManager::registerBuiltins(
    CapabilityAccess capabilities,
    HookBus& hooks) {
    const auto& factories = builtinModuleFactories();
    return registerFactories(
        capabilities,
        hooks,
        factories.data(),
        factories.size(),
        true);
}

Core::Result ModuleManager::registerFactories(
    CapabilityAccess capabilities,
    HookBus& hooks,
    const ModuleFactoryEntry* factories,
    std::size_t factoryCount,
    bool requireCompleteCatalog) {
    std::lock_guard<std::mutex> lock(_mutex);
    if (_phase != Phase::Collecting)
        return Core::Result::failure("module registration is closed");
    _hooks = &hooks;

    const Capability available = availableCapabilities(capabilities);
    std::array<bool, Core::ConModuleCount> seen{};
    std::size_t isolatedFailures = 0;

    for (std::size_t factoryIndex = 0;
         factoryIndex < factoryCount;
         ++factoryIndex) {
        const ModuleFactoryEntry& factory = factories[factoryIndex];
        auto record = std::make_unique<Record>();
        record->manifest.id = factory.id;
        const std::size_t index = static_cast<std::size_t>(factory.id);
        if (index >= Core::ConModuleCount || seen[index] ||
            !factory.manifest || !factory.create) {
            record->state = Core::ModuleState::Unavailable;
            record->error = "invalid or duplicate build in factory";
            _records.push_back(std::move(record));
            ++isolatedFailures;
            continue;
        }
        seen[index] = true;

        try {
            record->manifest = factory.manifest();
            if (record->manifest.id != factory.id) {
                throw std::logic_error("factory manifest ID mismatch");
            }
            if (!containsCapabilities(
                    available,
                    static_cast<Capability>(
                        record->manifest.requirements))) {
                throw std::logic_error(
                    "manifest requests an unavailable capability");
            }

            record->hookAccess =
                std::make_unique<HookAccess>(hooks, factory.id);
            record->capabilityAccess = capabilities;
            record->capabilityAccess.hooks = record->hookAccess.get();
            Core::ModuleServices context(
                record->manifest,
                &record->capabilityAccess);
            record->module = factory.create(context);
            if (!record->module)
                throw std::logic_error("factory returned null");
            registerSettings(*record);
        } catch (const std::exception& error) {
            hooks.clear(factory.id);
            record->module.reset();
            record->settings = {};
            record->state = Core::ModuleState::Unavailable;
            record->error = callbackFailure("factory", error.what());
            ++isolatedFailures;
        } catch (...) {
            hooks.clear(factory.id);
            record->module.reset();
            record->settings = {};
            record->state = Core::ModuleState::Unavailable;
            record->error = callbackFailure("factory", "unknown exception");
            ++isolatedFailures;
        }
        _records.push_back(std::move(record));
    }

    std::stable_sort(
        _records.begin(),
        _records.end(),
        [](const auto& left, const auto& right) {
            if (left->manifest.lifecycleOrder !=
                right->manifest.lifecycleOrder) {
                return left->manifest.lifecycleOrder <
                       right->manifest.lifecycleOrder;
            }
            return static_cast<std::size_t>(left->manifest.id) <
                   static_cast<std::size_t>(right->manifest.id);
        });

    if (requireCompleteCatalog && _records.size() != Core::ConModuleCount) {
        return Core::Result::failure(
            "build in factory catalog is incomplete");
    }
    return isolatedFailures == 0
        ? Core::Result::ok()
        : Core::Result::ok(
              std::to_string(isolatedFailures) +
              " module factory failure(s) isolated");
}


void ModuleManager::registerSettings(Record& record) {
    const auto definitions = record.module->settings();
    if (definitions.size() > 64) throw std::logic_error("too many module settings");
    const std::string prefix = "STROKORA_PluginConfig_" + std::string(record.manifest.id.name()) + ".";
    for (const auto& definition : definitions) {
        const bool legacyLayerCollapse = record.manifest.id == Core::ModuleIds::ConNativeLayers &&
            definition.id == NativeLayerSettings::ConCollapsed.id && definition.type == Core::SettingType::Boolean &&
            definition.storageKey == NativeLayerSettings::ConCollapsedStorageKey;
        if (definition.owner != record.manifest.id || definition.id.value == 0 ||
            definition.label.empty() || !definition.accepts(definition.defaultValue) ||
            definition.minimum > definition.maximum ||
            (definition.type == Core::SettingType::Boolean && (definition.minimum != 0 || definition.maximum != 1)) ||
            (definition.storage != Core::SettingStorage::Persistent && definition.storage != Core::SettingStorage::Session) ||
            (definition.storage == Core::SettingStorage::Persistent &&
                (record.manifest.persistence != Core::PersistencePolicy::Persistent ||
                 (!legacyLayerCollapse && (definition.storageKey.size() <= prefix.size() || definition.storageKey.substr(0, prefix.size()) != prefix)))) ||
            (definition.storage == Core::SettingStorage::Session && !definition.storageKey.empty())) {
            throw std::logic_error("invalid setting owner, type, default or storage policy");
        }
        for (const auto& existing : record.settings.values) {
            if (existing.definition.id == definition.id ||
                (!definition.storageKey.empty() && existing.definition.storageKey == definition.storageKey))
                throw std::logic_error("duplicate setting ID or storage key");
        }
        record.settings.values.push_back({definition, definition.defaultValue});
    }
}

Core::SettingsSnapshot ModuleManager::settings(Core::ModuleId id) const {
    std::lock_guard<std::mutex> lock(_mutex);
    const auto* record = findLocked(id);
    if (!record) return {};
    auto snapshot = record->settings;
    const bool available = _phase == Phase::Running && record->module &&
        (record->state == Core::ModuleState::Disabled || record->state == Core::ModuleState::Enabled);
    for (auto& value : snapshot.values) {
        value.editable = available && !value.pending;
        if (!available && value.error.empty()) value.error = record->error.empty() ? "设置尚未就绪" : record->error;
    }
    return snapshot;
}

Core::Result ModuleManager::requestSetting(Core::ModuleId id, Core::SettingId key, Core::SettingValue value) {
    std::lock_guard<std::mutex> lock(_mutex);
    auto* record = findLocked(id);
    if (_phase != Phase::Running || !record || !record->module ||
        (record->state != Core::ModuleState::Disabled && record->state != Core::ModuleState::Enabled))
        return Core::Result::failure("module is unavailable");
    for (auto& setting : record->settings.values) {
        if (setting.definition.id != key) continue;
        if (!setting.definition.accepts(value)) return Core::Result::failure("invalid setting type or range");
        if (setting.pending) return Core::Result::failure("setting already has a pending request");
        if (_pendingSettings.size() >= 64) return Core::Result::failure("setting request queue is full");
        _pendingSettings.push_back({id, key, std::move(value)});
        setting.pending = true;
        setting.error.clear();
        ++record->settings.revision;
        return Core::Result::ok("setting queued on the game main thread");
    }
    return Core::Result::failure("setting does not belong to module");
}

void ModuleManager::setSettingObserver(SettingObserver observer) {
    std::lock_guard<std::mutex> lock(_mutex);
    _settingObserver = std::move(observer);
}

void ModuleManager::drainSettings() {
    std::vector<PendingSetting> requests;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        requests.swap(_pendingSettings);
    }
    for (const auto& request : requests) {
        DispatchLease lease = [this, &request] {
            std::lock_guard<std::mutex> lock(_mutex);
            auto* record = findLocked(request.owner);
            if (_phase != Phase::Running || !record || !record->module ||
                (record->state != Core::ModuleState::Disabled && record->state != Core::ModuleState::Enabled))
                return DispatchLease{};
            DispatchLease lease(*this, {record});
            ++_activeDispatches;
            return lease;
        }();
        Core::Result result = Core::Result::failure("module is unavailable");
        if (!lease.records().empty()) {
            auto& record = *lease.records().front();
            bool canceled = false;
            try { result = record.module->applySetting(request.key, request.value); }
            catch (const std::system_error& error) {
                canceled = error.code() == std::errc::operation_canceled;
                result = Core::Result::failure(error.what());
            }
            catch (const std::exception& error) { result = Core::Result::failure(error.what()); }
            catch (...) { result = Core::Result::failure("unknown setting exception"); }
            if (!result && !canceled) markFault(record, "setting", result.message.c_str());
        }
        Core::SettingDefinition definition;
        SettingObserver observer;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            auto* record = findLocked(request.owner);
            if (!record) continue;
            for (auto& setting : record->settings.values) {
                if (setting.definition.id != request.key) continue;
                definition = setting.definition;
                if (result) setting.value = request.value;
                setting.error = result ? std::string{} : result.message;
                ++record->settings.revision;
            }
            observer = _settingObserver;
        }
        if (result && observer) {
            try { result = observer(definition, request.value); }
            catch (const std::exception& error) { result = Core::Result::failure(error.what()); }
            catch (...) { result = Core::Result::failure("unknown setting persistence exception"); }
        }
        {
            std::lock_guard<std::mutex> lock(_mutex);
            auto* record = findLocked(request.owner);
            if (!record) continue;
            for (auto& setting : record->settings.values) {
                if (setting.definition.id != request.key) continue;
                setting.pending = false;
                if (!result) setting.error = result.message;
                ++record->settings.revision;
            }
        }
    }
}

Core::Result ModuleManager::initialize(
    const EnabledResolver& enabledResolver, const SettingLoader& settingLoader, const BindingValidator& bindingValidator,
    const HookValidator& hookValidator) {
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_phase != Phase::Collecting)
            return Core::Result::failure("module runtime already initialized");
        _phase = Phase::Initializing;
        ++_activeDispatches;
    }

    std::size_t isolatedFailures = 0;
    for (const auto& owned : _records) {
        Record& record = *owned;
        if (!record.module)
            continue;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if (_phase != Phase::Initializing)
                break;
            record.state = Core::ModuleState::Initializing;
            record.error.clear();
        }

        Core::Result result;
        try {
            if (bindingValidator) result = bindingValidator(static_cast<Capability>(record.manifest.requirements));
            if (result) result = record.module->initialize();
            if (result && hookValidator) result = hookValidator(record.manifest.id);
            if (result) {
                for (auto& setting : record.settings.values) {
                    const auto value = settingLoader ? settingLoader(setting.definition) : setting.definition.defaultValue;
                    if (!setting.definition.accepts(value)) {
                        result = Core::Result::failure("invalid restored setting type or range");
                        break;
                    }
                    result = record.module->applySetting(setting.definition.id, value);
                    if (!result) break;
                    std::lock_guard<std::mutex> lock(_mutex);
                    setting.value = value;
                    ++record.settings.revision;
                }
            }
        } catch (const std::exception& error) {
            result = Core::Result::failure(error.what());
        } catch (...) {
            result = Core::Result::failure("unknown initialize exception");
        }
        if (!result) {
            std::lock_guard<std::mutex> lock(_mutex);
            record.state = Core::ModuleState::Unavailable;
            record.error = callbackFailure("initialize", result.message.c_str());
            ++isolatedFailures;
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(_mutex);
            record.state = Core::ModuleState::Disabled;
        }
        bool shouldEnable =
            record.manifest.activation == Core::ActivationPolicy::Automatic;
        if (!shouldEnable &&
            record.manifest.activation == Core::ActivationPolicy::Toggle &&
            enabledResolver) {
            try {
                shouldEnable = enabledResolver(record.manifest);
            } catch (const std::exception& error) {
                std::lock_guard<std::mutex> lock(_mutex);
                record.state = Core::ModuleState::Unavailable;
                record.error = callbackFailure(
                    "enabled-state restore", error.what());
                ++isolatedFailures;
                continue;
            } catch (...) {
                std::lock_guard<std::mutex> lock(_mutex);
                record.state = Core::ModuleState::Unavailable;
                record.error = callbackFailure(
                    "enabled-state restore", "unknown exception");
                ++isolatedFailures;
                continue;
            }
        }
        if (shouldEnable && !applyEnabled(record, true))
            ++isolatedFailures;
    }

    if (_hooks) {
        for (const auto& record : _records) {
            bool available = false;
            {
                std::lock_guard<std::mutex> lock(_mutex);
                available = record->state == Core::ModuleState::Disabled || record->state == Core::ModuleState::Enabled;
            }
            if (!available) _hooks->clear(record->manifest.id);
        }
    }

    bool wasInterrupted = false;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        wasInterrupted = _phase != Phase::Initializing;
        if (!wasInterrupted)
            _phase = Phase::Running;
        if (_activeDispatches != 0)
            --_activeDispatches;
        if (_activeDispatches <= 1)
            _dispatchDrained.notify_all();
    }
    if (wasInterrupted)
        return Core::Result::failure("module initialization was interrupted");
    return isolatedFailures == 0
        ? Core::Result::ok()
        : Core::Result::ok(
              std::to_string(isolatedFailures) +
              " module initialization failure(s) isolated");
}

Core::Result ModuleManager::applyEnabled(Record& record, bool isEnabled) {
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!record.module ||
            record.state == Core::ModuleState::Unavailable ||
            record.state == Core::ModuleState::Faulted) {
            return Core::Result::failure("module is unavailable");
        }
        if (record.state == (isEnabled
                ? Core::ModuleState::Enabled
                : Core::ModuleState::Disabled)) {
            return Core::Result::ok();
        }
        record.state = isEnabled
            ? Core::ModuleState::Enabling
            : Core::ModuleState::Disabling;
        ++_activeDispatches;
    }

    if (!isEnabled) {
        std::unique_lock<std::mutex> lock(_mutex);
        _dispatchDrained.wait(lock, [this] { return _activeDispatches == 1; });
        lock.unlock();
        if (_hooks)
            _hooks->waitForOwner(record.manifest.id);
    }

    Core::Result result;
    try {
        result = isEnabled
            ? record.module->enable()
            : record.module->disable();
    } catch (const std::exception& error) {
        result = Core::Result::failure(error.what());
    } catch (...) {
        result = Core::Result::failure("unknown lifecycle exception");
    }

    StateObserver observer;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (result) {
            record.state = isEnabled
                ? Core::ModuleState::Enabled
                : Core::ModuleState::Disabled;
            record.error.clear();
            observer = _stateObserver;
        } else {
            record.state = Core::ModuleState::Faulted;
            record.needsFaultDisable = true;
            record.error = callbackFailure(
                isEnabled ? "enable" : "disable",
                result.message.c_str());
        }
        if (_activeDispatches != 0)
            --_activeDispatches;
        if (_activeDispatches <= 1)
            _dispatchDrained.notify_all();
    }
    if (!result) {
        try { record.module->suspendAfterFault(); } catch (...) {}
    } else if (observer) {
        observer(record.manifest, isEnabled);
    }
    return result;
}

Core::Result ModuleManager::setEnabled(Core::ModuleId id, bool isEnabled) {
    Record* record = nullptr;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_phase != Phase::Running)
            return Core::Result::failure("module runtime is not running");
        record = findLocked(id);
        if (!record)
            return Core::Result::failure("unknown module ID");
        if (record->manifest.activation != Core::ActivationPolicy::Toggle)
            return Core::Result::failure("module does not expose a toggle");
    }
    return applyEnabled(*record, isEnabled);
}

Core::Result ModuleManager::requestEnabled(Core::ModuleId id, bool isEnabled) {
    std::lock_guard<std::mutex> lock(_mutex);
    if (_phase != Phase::Running)
        return Core::Result::failure("module runtime is not running");
    const Record* record = findLocked(id);
    if (!record || record->manifest.activation != Core::ActivationPolicy::Toggle)
        return Core::Result::failure("module does not expose a toggle");
    const auto match = std::find_if(
        _pending.begin(), _pending.end(),
        [id](const PendingEnable& pending) { return pending.id == id; });
    if (match == _pending.end())
        _pending.push_back({id, isEnabled});
    else
        match->enabled = isEnabled;
    return Core::Result::ok();
}

bool ModuleManager::isEnabled(Core::ModuleId id) const {
    std::lock_guard<std::mutex> lock(_mutex);
    const Record* record = findLocked(id);
    return record && record->state == Core::ModuleState::Enabled;
}

void ModuleManager::reportFault(Core::ModuleId id, std::string message) {
    Record* record = nullptr;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        record = findLocked(id);
    }
    if (!record)
        return;
    markFault(*record, "hook callback", message.c_str());
}

void ModuleManager::tick(const Core::ModuleTick& event) {
    for (const PendingEnable& request : takePending())
        setEnabled(request.id, request.enabled);
    drainFaultCleanup();

    DispatchLease lease = beginDispatch();
    for (Record* record : lease.records()) {
        try {
            record->module->tick(event);
        } catch (const std::exception& error) {
            markFault(*record, "tick", error.what());
        } catch (...) {
            markFault(*record, "tick", "unknown exception");
        }
    }
}

void ModuleManager::present() {
    DispatchLease lease = beginDispatch();
    for (Record* record : lease.records()) {
        try {
            record->module->present();
        } catch (const std::exception& error) {
            markFault(*record, "present", error.what());
        } catch (...) {
            markFault(*record, "present", "unknown exception");
        }
    }
}

void ModuleManager::overlay() {
    DispatchLease lease = beginDispatch();
    for (Record* record : lease.records()) {
        try {
            record->module->overlay();
        } catch (const std::exception& error) {
            markFault(*record, "overlay", error.what());
        } catch (...) {
            markFault(*record, "overlay", "unknown exception");
        }
    }
}

Core::Result ModuleManager::configChanged(
    Core::ModuleId id,
    ConfigKey key,
    bool value) {
    DispatchLease lease = [this, id] {
        std::lock_guard<std::mutex> lock(_mutex);
        Record* record = findLocked(id);
        if (_phase != Phase::Running || !record || !record->module ||
            (record->state != Core::ModuleState::Disabled &&
             record->state != Core::ModuleState::Enabled)) {
            return DispatchLease{};
        }
        DispatchLease lease(*this, {record});
        ++_activeDispatches;
        return lease;
    }();
    if (lease.records().empty())
        return Core::Result::failure("module is unavailable");
    Record* record = lease.records().front();
    auto* module = dynamic_cast<GameModule*>(record->module.get());
    if (!module)
        return Core::Result::failure("module has no configurable value");
    try {
        const Core::Result result = module->configChanged(key, value);
        if (!result)
            markFault(*record, "config", result.message.c_str());
        return result;
    } catch (const std::exception& error) {
        markFault(*record, "config", error.what());
        return Core::Result::failure(error.what());
    } catch (...) {
        markFault(*record, "config", "unknown exception");
        return Core::Result::failure("unknown config exception");
    }
}

Core::Result ModuleManager::integerConfigChanged(
    Core::ModuleId id,
    ConfigKey key,
    int value) {
    DispatchLease lease = [this, id] {
        std::lock_guard<std::mutex> lock(_mutex);
        Record* record = findLocked(id);
        if (_phase != Phase::Running || !record || !record->module ||
            (record->state != Core::ModuleState::Disabled &&
             record->state != Core::ModuleState::Enabled)) {
            return DispatchLease{};
        }
        DispatchLease lease(*this, {record});
        ++_activeDispatches;
        return lease;
    }();
    if (lease.records().empty())
        return Core::Result::failure("module is unavailable");
    Record* record = lease.records().front();
    auto* module = dynamic_cast<GameModule*>(record->module.get());
    if (!module)
        return Core::Result::failure("module has no integer configurable value");
    try {
        const Core::Result result =
            module->integerConfigChanged(key, value);
        if (!result)
            markFault(*record, "integer config", result.message.c_str());
        return result;
    } catch (const std::exception& error) {
        markFault(*record, "integer config", error.what());
        return Core::Result::failure(error.what());
    } catch (...) {
        markFault(*record, "integer config", "unknown exception");
        return Core::Result::failure("unknown integer config exception");
    }
}


std::optional<Core::ModuleStatus> ModuleManager::status(Core::ModuleId id) const {
    std::lock_guard<std::mutex> lock(_mutex);
    const Record* record = findLocked(id);
    if (!record)
        return std::nullopt;
    return Core::ModuleStatus{record->manifest, record->state, record->error};
}

std::vector<Core::ModuleStatus> ModuleManager::statuses() const {
    std::lock_guard<std::mutex> lock(_mutex);
    std::vector<Core::ModuleStatus> result;
    result.reserve(_records.size());
    for (const auto& record : _records) {
        result.push_back({
            record->manifest,
            record->state,
            record->error});
    }
    return result;
}

void ModuleManager::prepareShutdown() noexcept {
    std::vector<Record*> records;
    {
        std::unique_lock<std::mutex> lock(_mutex);
        if (_phase == Phase::ShuttingDown || _phase == Phase::Stopped)
            return;
        _phase = Phase::ShuttingDown;
        _dispatchDrained.wait(lock, [this] { return _activeDispatches == 0; });
        _pendingSettings.clear();
        for (auto& record : _records) {
            for (auto& setting : record->settings.values) {
                if (!setting.pending) continue;
                setting.pending = false;
                setting.error = "setting request cancelled by shutdown";
                ++record->settings.revision;
            }
        }
        records.reserve(_records.size());
        for (const auto& record : _records)
            records.push_back(record.get());
    }
    for (auto iterator = records.rbegin(); iterator != records.rend(); ++iterator) {
        if (!(*iterator)->module)
            continue;
        try { (*iterator)->module->prepareShutdown(); } catch (...) {}
    }
}

void ModuleManager::shutdown() {
    prepareShutdown();
    std::vector<Record*> records;
    {
        std::unique_lock<std::mutex> lock(_mutex);
        _dispatchDrained.wait(lock, [this] { return _activeDispatches == 0; });
        for (const auto& record : _records)
            records.push_back(record.get());
        _pending.clear();
    }

    for (auto iterator = records.rbegin(); iterator != records.rend(); ++iterator) {
        Record& record = **iterator;
        if (!record.module)
            continue;
        const bool shouldDisable =
            record.state == Core::ModuleState::Enabled || record.needsFaultDisable;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            record.state = Core::ModuleState::ShuttingDown;
        }
        if (shouldDisable) {
            constexpr int ConShutdownDisableAttempts = 3;
            for (int attempt = 0;
                 attempt < ConShutdownDisableAttempts;
                 ++attempt) {
                Core::Result result;
                try {
                    result = record.module->disable();
                } catch (const std::exception& error) {
                    result = Core::Result::failure(error.what());
                } catch (...) {
                    result = Core::Result::failure(
                        "unknown shutdown disable exception");
                }
                if (result)
                    break;
            }
        }
        try { record.module->shutdown(); } catch (...) {}
        {
            std::lock_guard<std::mutex> lock(_mutex);
            record.state = Core::ModuleState::Stopped;
        }
    }
    std::lock_guard<std::mutex> lock(_mutex);
    _phase = Phase::Stopped;
}

void ModuleManager::setStateObserver(StateObserver observer) {
    std::lock_guard<std::mutex> lock(_mutex);
    _stateObserver = std::move(observer);
}

ModuleManager::Record* ModuleManager::findLocked(Core::ModuleId id) {
    const auto match = std::find_if(
        _records.begin(), _records.end(),
        [id](const auto& record) { return record->manifest.id == id; });
    return match == _records.end() ? nullptr : match->get();
}

const ModuleManager::Record* ModuleManager::findLocked(Core::ModuleId id) const {
    const auto match = std::find_if(
        _records.begin(), _records.end(),
        [id](const auto& record) { return record->manifest.id == id; });
    return match == _records.end() ? nullptr : match->get();
}

ModuleManager::DispatchLease ModuleManager::beginDispatch() {
    std::lock_guard<std::mutex> lock(_mutex);
    if (_phase != Phase::Running)
        return {};
    std::vector<Record*> records;
    for (const auto& record : _records) {
        if (record->module && record->state == Core::ModuleState::Enabled)
            records.push_back(record.get());
    }
    ++_activeDispatches;
    return DispatchLease(*this, std::move(records));
}

void ModuleManager::endDispatch() noexcept {
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_activeDispatches != 0)
            --_activeDispatches;
        if (_activeDispatches <= 1)
            _dispatchDrained.notify_all();
    } catch (...) {}
}

void ModuleManager::markFault(
    Record& record,
    const char* callback,
    const char* detail) noexcept {
    bool suspend = false;
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        if (record.state != Core::ModuleState::Faulted &&
            record.state != Core::ModuleState::Unavailable &&
            record.state != Core::ModuleState::Stopped) {
            record.needsFaultDisable =
                record.state == Core::ModuleState::Enabled;
            record.state = Core::ModuleState::Faulted;
            record.error = callbackFailure(callback, detail);
            suspend = true;
        }
    } catch (...) { return; }
    if (suspend) {
        try { record.module->suspendAfterFault(); } catch (...) {}
    }
}

void ModuleManager::drainFaultCleanup() {
    std::vector<std::pair<Record*, Core::Result>> results;
    std::optional<DispatchLease> lease;
    {
        std::unique_lock<std::mutex> lock(_mutex);
        std::vector<Record*> records;
        for (const auto& record : _records) {
            if (record->state == Core::ModuleState::Faulted &&
                record->needsFaultDisable) {
                records.push_back(record.get());
            }
        }
        if (records.empty())
            return;
        _dispatchDrained.wait(lock, [this] { return _activeDispatches == 0; });
        if (_phase != Phase::Running)
            return;
        results.reserve(records.size());
        lease.emplace(*this, std::move(records));
        ++_activeDispatches;
    }
    for (Record* record : lease->records()) {
        if (_hooks)
            _hooks->waitForOwner(record->manifest.id);
        Core::Result result;
        try {
            result = record->module->disable();
        } catch (const std::exception& error) {
            result = Core::Result::failure(error.what());
        } catch (...) {
            result = Core::Result::failure(
                "unknown fault cleanup exception");
        }
        results.emplace_back(record, std::move(result));
    }
    {
        std::lock_guard<std::mutex> lock(_mutex);
        for (auto& [record, result] : results) {
            record->needsFaultDisable = !result;
            if (!result) {
                record->error = callbackFailure(
                    "fault cleanup", result.message.c_str());
            }
        }
    }
    if (_hooks) {
        for (Record* record : lease->records())
            _hooks->clear(record->manifest.id);
    }
}

std::vector<ModuleManager::PendingEnable> ModuleManager::takePending() {
    std::lock_guard<std::mutex> lock(_mutex);
    std::vector<PendingEnable> result;
    result.swap(_pending);
    return result;
}

}
