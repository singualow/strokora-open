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
}
