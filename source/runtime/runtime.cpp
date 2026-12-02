#include "runtime/internal.h"
#include "runtime/game/backends.h"
#include "runtime/game/persistence.h"
#include "interface/interface.h"
#include "modules/immersive_mode/internal.h"
#include "modules/lobby_fullscreen/contract.h"
#include <algorithm>
#include <new>
#include <sstream>
#include <stdexcept>

namespace Strokora::Game::Internal {

RuntimeCore::RuntimeCore(HostCallbacks callbacks)
    : _callbacks(std::move(callbacks)),
      _game(),
      _hookRegistry(std::make_unique<HookRegistry>(_hookBus)) {
    _game.setLogger(_callbacks.log);
    _game.setResourceModule(
        reinterpret_cast<void*>(_callbacks.resourceModule));
    _game.setPersistenceService(&_persistence);
    _hookBus.setEnabledQuery(
        [this](Core::ModuleId id) { return _modules.isEnabled(id); });
    _hookBus.setErrorHandler([this](const HookDispatchError& error) {
        std::string message = "hook callback failed (";
        message += hookPointName(error.point);
        message += error.phase == HookPhase::Before ? ", before): " : ", after): ";
        message += error.message;
        _modules.reportFault(error.owner, message);
        log(message);
    });
}

RuntimeCore::~RuntimeCore() = default;

bool RuntimeCore::initialize() {
    if (_initialized.exchange(true, std::memory_order_acq_rel))
        return true;
    _isUserInputAvailable.store(false, std::memory_order_release);
    _game.reset();
    _input.reset();
    _ui.initialize(_callbacks);
    _ui.reset();
    _modules.setStateObserver(
        [this](const Core::ModuleDescriptor& manifest, bool enabled) {
            _persistence.moduleStateChanged(manifest, enabled);
        });
    _modules.setSettingObserver([this](const Core::SettingDefinition& setting, const Core::SettingValue& value) {
        return _persistence.storeSetting(setting, value);
    });

    CapabilityAccess access;
    _moduleBackends = makeModuleBackends(_game, _ui, _modules);
    access.moduleBackends = _moduleBackends.get();
    access.input = &_input;
    access.undo = &_undo;
    access.brush = &_game;
    access.pressure = &_game;
    access.palette = &_game;
    access.scissors = &_game;
    access.shapes = &_game;
    access.immersive = &_game;
    access.chain = &_game;
    access.canvas = &_game;
    access.privacy = &_game;
    access.ui = &_ui;
    access.shortcuts = &_persistence;
    HookAccess placeholder(_hookBus, Core::ModuleId{});
    access.hooks = &placeholder;

    const Core::Result registration =
        _modules.registerBuiltins(access, _hookBus);
    if (!registration) {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _statusText = "插件注册失败：" + registration.message;
        _state.store(RuntimeState::Failed, std::memory_order_release);
        return false;
    }
    if (!registration.message.empty())
        log(registration.message);
    return true;
}

bool RuntimeCore::activateOnMainThread() {
    if (_activated.load(std::memory_order_acquire))
        return true;
    if (_activationAttempted.exchange(true, std::memory_order_acq_rel))
        return false;
    if (!_game.resolve()) {
        _activationAttempted.store(false, std::memory_order_release);
        return false;
    }

    log("Game startup ready on the window main thread; activating modules");
    _persistence.initialize(makeGamePersistenceBackend(_game));
    _persistence.updateGameShortcuts(_game.gameShortcutBindings());
    _nextShortcutRefresh =
        std::chrono::steady_clock::now() + std::chrono::seconds(1);
    _undo.initialize(_hookBus, _game);
    installPrivacyHooks();
    installShortcutSuppressionHook();
    HookTargetPlan hookPlan([this](HookPoint point) { return _game.resolveHookTarget(point); });
    const Core::Result initialization = _modules.initialize(
        [this](const Core::ModuleDescriptor& manifest) {
            return _persistence.initialEnabled(manifest);
        },
        [this](const Core::SettingDefinition& setting) {
            return _persistence.loadSetting(setting);
        },
        [this](Capability required) {
            return _game.validateBindings(required);
        },
        [this, &hookPlan](Core::ModuleId owner) {
            return hookPlan.require(_hookBus.ownerHooks(owner));
        });
    if (!initialization) {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _statusText = "插件初始化失败：" + initialization.message;
        _state.store(RuntimeState::Failed, std::memory_order_release);
        return false;
    }
    if (!initialization.message.empty()) {
        log(initialization.message);
        for (const Core::ModuleStatus& status : _modules.statuses()) {
            if (status.error.empty())
                continue;
            std::string detail = "Module ";
            detail += Core::moduleIdName(status.descriptor.id);
            detail += ": ";
            detail += status.error;
            log(detail);
        }
    }

    for (ConfigKey key : {
             ConfigKey::PenPressureOptimizeStart,
             ConfigKey::PenPressureOptimizeEnd,
             ConfigKey::PenPressureFillEndGap,
             ConfigKey::PenPressureIgnoreSingleClick}) {
        const auto value = _persistence.config(Core::ModuleIds::ConPenPressure, key);
        if (value) {
            const Core::Result result = _modules.configChanged(
                Core::ModuleIds::ConPenPressure, key, *value);
            if (!result)
                log("Failed to restore a pen-pressure configuration value");
        }
    }
    for (ConfigKey key : {
             ConfigKey::VirtualLayerNumberShortcuts,
             ConfigKey::VirtualLayerReverseNumberShortcuts}) {
        const auto value = _persistence.config(
            Core::ModuleIds::ConNativeLayers, key);
        if (value) {
            const Core::Result result = _modules.configChanged(
                Core::ModuleIds::ConNativeLayers, key, *value);
            if (!result)
                log("Failed to restore a native-layer configuration value");
        }
    }
    if (const auto value = _persistence.integerConfig(
            Core::ModuleIds::ConColorMixing,
            ConfigKey::ColorMixingEmptyFallback)) {
        const Core::Result result = _modules.integerConfigChanged(
            Core::ModuleIds::ConColorMixing,
            ConfigKey::ColorMixingEmptyFallback,
            *value);
        if (!result)
            log("Failed to restore the empty color-pick fallback");
    }
    for (ConfigKey key : {
             ConfigKey::ColorMixingModifyDropper,
             ConfigKey::ColorMixingOptimizeGameDropper,
             ConfigKey::ColorMixingKeyboardPick}) {
        if (const auto value = _persistence.config(
                Core::ModuleIds::ConColorMixing, key)) {
            const Core::Result result = _modules.configChanged(
                Core::ModuleIds::ConColorMixing, key, *value);
            if (!result)
                log("Failed to restore a native Dropper setting");
        }
    }

    installHooks(hookPlan);
    const HookRegistryStatus hookStatus = _hookRegistry->status();
    if (!hookStatus.isHooksReady) {
        if (_callbacks.reportHookFailure) {
            try { _callbacks.reportHookFailure(hookStatus.failure); } catch (...) {}
        }
        _modules.prepareShutdown();
        _modules.shutdown();
        _undo.shutdown();
        _hookBus.clear();
        _input.clearAllState();
        _game.resetPrivacyPresentation();
        _game.resetPressureSession();
        _ui.reset();
        _persistence.prepareShutdown();
        drainPersistenceForShutdown();
        _game.beginShutdown();
        _persistence.reset();
        const std::string failureText = describeHookFailure(hookStatus.failure);
        std::lock_guard<std::mutex> lock(_statusMutex);
        _statusText = failureText;
        _state.store(RuntimeState::Failed, std::memory_order_release);
        return false;
    }

    _activated.store(true, std::memory_order_release);
    _state.store(RuntimeState::Ready, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _statusText = "插件已加载（" +
            std::to_string(hookStatus.installedBusinessHooks) + "/" +
            std::to_string(hookStatus.expectedBusinessHooks) + "）";
    }
    return true;
}
}
