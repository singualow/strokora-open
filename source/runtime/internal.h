#pragma once

#include "runtime/runtime.h"
#include "runtime/game/adapter.h"
#include "runtime/game/hooks.h"
#include "runtime/game/undo.h"
#include "runtime/manager.h"
#include "runtime/input.h"
#include "runtime/ui.h"
#include "runtime/persistence.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <tuple>
#include <vector>

namespace Strokora::Game::Internal {

using namespace Events;

class RuntimeCore final {
public:
    explicit RuntimeCore(HostCallbacks callbacks);
    ~RuntimeCore();
    RuntimeCore(const RuntimeCore&) = delete;
    RuntimeCore& operator=(const RuntimeCore&) = delete;

    bool initialize();
    void notifySceneStartupComplete() noexcept;
    void publishShutdown() noexcept;
    void disableHooks();
    void tick(bool isUserInputAvailable);
    std::optional<Core::ModuleStatus> status(Core::ModuleId id) const;
    std::vector<Core::ModuleStatus> statuses() const;
    bool setEnabled(Core::ModuleId id, bool enabled);
    Core::SettingsSnapshot settings(Core::ModuleId id) const;
    Core::Result requestSetting(Core::ModuleId id, Core::SettingId key, Core::SettingValue value);
    std::optional<bool> config(Core::ModuleId id, ConfigKey key) const;
    Core::Result config(Core::ModuleId id, ConfigKey key, bool value);
    std::optional<int> integerConfig(Core::ModuleId id, ConfigKey key) const;
    Core::Result config(Core::ModuleId id, ConfigKey key, int value);
    ShortcutBinding shortcut(ShortcutId id) const;
    ShortcutSnapshot shortcutSnapshot() const;
    Core::Result setShortcut(ShortcutId id, ShortcutBinding binding);
    Core::Result resetShortcuts();
    void onInputMessage(
        std::uint32_t message,
        std::uintptr_t wordParameter,
        std::intptr_t longParameter);
    Core::Result setGameMouseBlocked(bool isBlocked, bool finishReleasedStroke);
    void present(RenderFrame frame);
    void overlay();
    RuntimeState state() const noexcept;
    const char* statusText() const;
    const char* currentSceneText() const noexcept;
    bool shouldSuppressModuleUi() const;
    bool shouldToggleOnRightClick() const;
    bool isRightClickReserved() const;
    bool consumeRightClickToggleSuppression();
    bool isOverlayActive(OverlayKind kind) const;
    bool isOverlayHit(OverlayKind kind, float x, float y) const;

private:
    bool activateOnMainThread();
    void installPrivacyHooks();
    void installShortcutSuppressionHook();
    void installHooks(HookTargetPlan& plan);
    void drainCommands();
    bool drainPersistence();
    void drainPersistenceForShutdown();
    void finalizeShutdown();
    bool shouldSuppressGameShortcut(std::uint8_t action) const;
    void log(std::string_view message) const;

    HostCallbacks _callbacks;
    MonoApi _game;
    HookBus _hookBus;
    std::unique_ptr<HookRegistry> _hookRegistry;
    InputService _input;
    UndoService _undo;
    UiService _ui;
    PersistenceService _persistence;
    std::unique_ptr<ModuleBackendServices> _moduleBackends;
    ModuleManager _modules;
    std::atomic<RuntimeState> _state{RuntimeState::Starting};
    std::atomic<bool> _initialized{false};
    std::atomic<bool> _activated{false};
    std::atomic<bool> _activationAttempted{false};
    std::atomic<bool> _shuttingDown{false};
    std::atomic<bool> _shutdownFinalized{false};
    std::atomic<bool> _isUserInputAvailable{false};
    std::atomic<bool> _sceneStartupComplete{false};
    std::chrono::steady_clock::time_point _nextShortcutRefresh{};
    mutable std::mutex _commandMutex;
    std::vector<std::tuple<Core::ModuleId, ConfigKey, bool>> _pendingConfigs;
    std::vector<std::tuple<Core::ModuleId, ConfigKey, int>> _pendingIntegerConfigs;
    mutable std::mutex _statusMutex;
    std::string _statusText{"等待安装插件"};
};

}
