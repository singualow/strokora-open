#pragma once

#if defined(STROKORA_MODULE_BUILD)
#error Module implementations must include their domain contracts, not the runtime facade.
#endif

#include "runtime/module.h"
#include "runtime/failure.h"
#include "runtime/config.h"
#include "runtime/game/contract/input.h"
#include "runtime/game/contract/gameplay.h"
#include "runtime/contract/modules.h"
#include "runtime/contract/options.h"
#include "runtime/contract/info.h"
#include "runtime/game/contract/shortcuts.h"
#include "runtime/contract/host.h"
#include "runtime/contract/render.h"
#include "runtime/contract/window.h"
#include "runtime/contract/click.h"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Strokora::Game {

struct HostCallbacks {
    std::function<void(std::string_view)> log;
    std::function<void(const HookFailure&)> reportHookFailure;
    std::function<void()> requestMainThreadTick;
    std::function<void()> beginShutdown;
    std::function<void()> waitForRenderHooks;
    std::function<void(bool)> setMousePassthrough;
    std::uintptr_t resourceModule = 0;
};

class ModuleRuntime final {
public:
    static Core::ModuleAdmin& moduleAdmin();
    static LegacyOptions& legacyOptions();
    static ShortcutEditor& shortcutEditor();
    static RuntimeInfoSource& runtimeInfo();
    static WindowRuntime& windowRuntime();
    static RenderHost& renderHost();
    static LifecycleHost& lifecycleHost();
    static RightClickPolicy& rightClickPolicy();
    static void initialize(HostCallbacks callbacks);
    static void publishStartupFailure(std::string detail);
    static std::unique_ptr<Core::SettingsPort> makeSettingsPort(Core::ModuleId id);

private:
    static void notifySceneStartupComplete();
    static void beginShutdown();
    static void disableRuntimeHooks();
    static void tick(bool isUserInputAvailable);

    static std::optional<Core::ModuleStatus> status(Core::ModuleId id);
    static std::vector<Core::ModuleStatus> statuses();
    static std::vector<Core::ModuleDescriptor> descriptors();
    static bool setEnabled(Core::ModuleId id, bool isEnabled);
    static std::optional<bool> config(Core::ModuleId id, ConfigKey key);
    static Core::Result config(Core::ModuleId id, ConfigKey key, bool value);
    static std::optional<int> integerConfig(Core::ModuleId id, ConfigKey key);
    static Core::Result config(Core::ModuleId id, ConfigKey key, int value);
    static ShortcutBinding shortcut(ShortcutId id);
    static ShortcutSnapshot shortcutSnapshot();
    static Core::Result setShortcut(
        ShortcutId id,
        ShortcutBinding binding);
    static Core::Result resetShortcuts();
    static RuntimeState startupState() noexcept;
    static const char* statusText();
    static const char* currentSceneText();
    static void publishInputMessage(
        std::uint32_t message,
        std::uintptr_t wordParameter,
        std::intptr_t longParameter);
    static Core::Result setGameMouseBlocked(bool isBlocked, bool finishReleasedStroke);
    static void present(RenderFrame frame);
    static void overlay();
    static bool shouldSuppressModuleUi();
    static bool shouldToggleOnRightClick();
    static bool isRightClickReserved();
    static bool consumeRightClickToggleSuppression();
    static bool isOverlayActive(OverlayKind kind);
    static bool isOverlayHit(OverlayKind kind, float x, float y);
};

}
