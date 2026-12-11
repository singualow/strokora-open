#include "host/app.h"
#include "host/platform.h"
#include "host/views.h"
#include "host/version.h"
#include "interface/interface.h"
#include "host/diagnostics.h"
#include "host/failure.h"
#include "runtime/mono/api.h"
#include "runtime/runtime.h"
#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <thread>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

namespace Strokora::App {

HMODULE moduleHandle = nullptr;

using Strokora::Ui::ClickGui;
using Strokora::Platform::Windows::UniqueComPtr;

namespace {

std::atomic<bool> isRuntimeBootstrapStarted{false};

class StartupRollback final {
public:
    ~StartupRollback() noexcept {
        if (!_isArmed)
            return;

        try {
            if (_isHooksInstalled)
                Strokora::Platform::Windows::Hooks::rollbackStartup();
        } catch (...) {
        }
        try {
            if (_isClickGuiInitialized)
                ClickGui::instance().shutdown();
        } catch (...) {
        }
        try {
            if (_isImguiDx11Initialized)
                ImGui_ImplDX11_Shutdown();
            if (_isImguiWin32Initialized)
                ImGui_ImplWin32_Shutdown();
            if (_isImguiContextCreated)
                ImGui::DestroyContext();
        } catch (...) {
        }
        try {
            if (_isDiagnosticsStarted) {
                Strokora::Diagnostics::shutdown();
            }
        } catch (...) {
        }
    }

    void markDiagnosticsStarted() noexcept {
        _isDiagnosticsStarted = true;
    }
    void markHooksInstalled() noexcept {
        _isHooksInstalled = true;
    }
    void markImGuiContextCreated() noexcept {
        _isImguiContextCreated = true;
    }
    void markImGuiWin32Initialized() noexcept {
        _isImguiWin32Initialized = true;
    }
    void markImGuiDx11Initialized() noexcept {
        _isImguiDx11Initialized = true;
    }
    void markClickGuiInitialized() noexcept {
        _isClickGuiInitialized = true;
    }
    void commit() noexcept {
        _isArmed = false;
    }

private:
    bool _isArmed = true;
    bool _isDiagnosticsStarted = false;
    bool _isHooksInstalled = false;
    bool _isImguiContextCreated = false;
    bool _isImguiWin32Initialized = false;
    bool _isImguiDx11Initialized = false;
    bool _isClickGuiInitialized = false;
};

class RuntimeCleanup final {
public:
    ~RuntimeCleanup() noexcept {
        run();
    }

    void run() noexcept {
        if (!_isArmed)
            return;
        _isArmed = false;

        try {
            Strokora::Platform::Windows::Hooks::shutdownRuntimeOnWindowThread(
                10000);
        } catch (...) {
        }
        Strokora::Platform::Windows::Hooks::beginShutdown();
        try {
            Strokora::Platform::Windows::Hooks::waitForRuntimeHooksToDrain();
        } catch (...) {
        }
        try {
            ClickGui::instance().shutdown();
        } catch (...) {
        }
        try {
            if (ImGui::GetCurrentContext() != nullptr) {
                ImGui_ImplDX11_Shutdown();
                ImGui_ImplWin32_Shutdown();
                ImGui::DestroyContext();
            }
        } catch (...) {
        }
        try {
            Strokora::Platform::Windows::Hooks::releaseRuntimeResources();
        } catch (...) {
        }
        try {
            Strokora::Diagnostics::shutdown();
        } catch (...) {
        }
    }

private:
    bool _isArmed = true;
};

static void reportBootstrapException(const char* detail) noexcept {
    (void)detail;
    Strokora::Diagnostics::productionEvent(
        Strokora::Diagnostics::ProductionEvent::FatalError);
}

static void showStartupHookFailure(const Strokora::Game::HookFailure& failure) {
    Strokora::Diagnostics::hookFailure(failure);
    const std::wstring text = Strokora::Platform::Windows::utf8ToWide(
        Strokora::Game::describeHookFailure(failure));
    Strokora::Platform::Windows::showPluginPrompt(
        Strokora::Platform::Windows::pluginHookFailureMessage(text));
}


static void mainThreadImpl() {
    StartupRollback startupRollback;
    Strokora::Ui::initializeRuntimeVersion(
        Strokora::Platform::Windows::runtimeDllCreationTime(Strokora::App::moduleHandle));
    Strokora::Diagnostics::init();
    startupRollback.markDiagnosticsStarted();
    Strokora::Diagnostics::productionEvent(
        Strokora::Diagnostics::ProductionEvent::RuntimeStarting);
    Strokora::Diagnostics::log("[咕咕插件] Runtime bootstrap started");


    while (!Strokora::Platform::Windows::Hooks::isShuttingDown() &&
           !GetModuleHandleA("mono-2.0-bdwgc.dll")) {
        Sleep(100);
    }
    if (Strokora::Platform::Windows::Hooks::isShuttingDown())
        return;
    Strokora::Diagnostics::log("[咕咕插件] Mono runtime found; installing graphics hooks");

    Strokora::Game::HookFailure renderFailure;
    if (!Strokora::Platform::Windows::Hooks::init(renderFailure, {
            Strokora::Game::ModuleRuntime::windowRuntime(), Strokora::Game::ModuleRuntime::renderHost(),
            Strokora::Game::ModuleRuntime::lifecycleHost(), Strokora::Game::ModuleRuntime::runtimeInfo(),
            Strokora::Game::ModuleRuntime::shortcutEditor(), Strokora::Game::ModuleRuntime::rightClickPolicy()})) {
        Strokora::Diagnostics::log("[咕咕插件] Present hook initialization failed");
        showStartupHookFailure(renderFailure);
        return;
    }
    startupRollback.markHooksInstalled();
    Strokora::Diagnostics::productionEvent(
        Strokora::Diagnostics::ProductionEvent::HooksInstalled);
    Strokora::Diagnostics::log("[咕咕插件] Present hook installed; waiting for device");

    HWND gameWindow = nullptr;
    ID3D11Device* d3dDevice = nullptr;
    for (int i = 0; i < 1200; i++) {
        if (Strokora::Platform::Windows::Hooks::isShuttingDown())
            return;
        if (Strokora::Platform::Windows::Hooks::tryGetCapturedDevice(gameWindow, d3dDevice))
            break;
        Sleep(100);
    }
    if (Strokora::Platform::Windows::Hooks::isShuttingDown())
        return;
    if (!d3dDevice || !gameWindow) {
        Strokora::Diagnostics::log("[咕咕插件] Timed out waiting for D3D device");
        renderFailure.scope = Strokora::Game::HookFailureScope::Graphics;
        renderFailure.location = Strokora::Game::HookFailureLocation::DeviceCapture;
        renderFailure.reason = Strokora::Game::HookFailureReason::DeviceCaptureTimeout;
        showStartupHookFailure(renderFailure);
        return;
    }
    Strokora::Diagnostics::log("[咕咕插件] D3D device captured; initializing UI");

    Strokora::Platform::Windows::Hooks::beginSetup();

    UniqueComPtr<ID3D11DeviceContext> context;
    d3dDevice->GetImmediateContext(context.put());
    if (!context) {
        Strokora::Diagnostics::log(
            "[咕咕插件] D3D immediate context acquisition failed");
        return;
    }

    if (!ImGui::CreateContext()) {
        Strokora::Diagnostics::log("[咕咕插件] ImGui context creation failed");
        return;
    }
    startupRollback.markImGuiContextCreated();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    const auto readDpiScale = [gameWindow](bool isInitialRead, float retainedScale, bool& isValidWindow) {
        RECT clientRect = {};
        const bool hasClientRect = GetClientRect(gameWindow, &clientRect) != FALSE;
        const float clientWidth = static_cast<float>(clientRect.right - clientRect.left);
        const float clientHeight = static_cast<float>(clientRect.bottom - clientRect.top);
        const bool isMinimized = IsIconic(gameWindow) != FALSE;
        isValidWindow = !isMinimized && hasClientRect && clientWidth > 0 && clientHeight > 0;
        float scale = retainedScale;
        if (isInitialRead || isValidWindow) {
            scale = std::clamp(ImGui_ImplWin32_GetDpiScaleForHwnd(gameWindow), 1.0f, 3.0f);
            if (hasClientRect) {
                const float fitScale = std::max(1.0f, std::min(
                    (clientWidth - 32.0f) / 1180.0f,
                    (clientHeight - 32.0f) / 760.0f));
                scale = std::min(scale, fitScale);
            }
        }
        const bool isMenuFallback = !isInitialRead && !isValidWindow && ClickGui::instance().isVisible();
        if (isInitialRead || isValidWindow || isMenuFallback) {
            Strokora::Diagnostics::log(
                "UI viewport: phase=%s client=%.0fx%.0f client_read=%s minimized=%s pending=%s scale=%.2f",
                isInitialRead ? "initial" : isMenuFallback ? "menu-fallback" : "recovered",
                clientWidth, clientHeight, hasClientRect ? "yes" : "no", isMinimized ? "yes" : "no",
                !isValidWindow && !isMenuFallback ? "yes" : "no", scale);
        }
        return scale;
    };
    bool isInitialWindowValid = false;
    const float dpiScale = readDpiScale(true, 1.0f, isInitialWindowValid);

    const bool isWin32Initialized = ImGui_ImplWin32_Init(gameWindow);
    if (isWin32Initialized)
        startupRollback.markImGuiWin32Initialized();
    const bool isDx11Initialized =
        isWin32Initialized &&
            ImGui_ImplDX11_Init(d3dDevice, context.get());
    if (isDx11Initialized)
        startupRollback.markImGuiDx11Initialized();
    if (!isWin32Initialized || !isDx11Initialized) {
        Strokora::Diagnostics::log("[咕咕插件] ImGui backend initialization failed");
        return;
    }

    ClickGui::instance().init(dpiScale, isInitialWindowValid ? std::function<std::optional<float>()>{}
        : [readDpiScale, dpiScale]() -> std::optional<float> {
            bool isValidWindow = false;
            const float scale = readDpiScale(false, dpiScale, isValidWindow);
            return isValidWindow ? std::optional<float>{scale} : std::nullopt;
        });
    startupRollback.markClickGuiInitialized();
    Strokora::Ui::MenuCatalog::registerMenus(ClickGui::instance());
    Strokora::Diagnostics::log("[咕咕插件] UI initialized; initializing runtime services");
    const bool isMonoBridgeReady =
        Strokora::Mono::Bridge::init();
    if (!isMonoBridgeReady) {
        Strokora::Diagnostics::log("[咕咕插件] Mono bridge initialization failed");
        Strokora::Game::ModuleRuntime::publishStartupFailure(
            "Mono 运行时接口初始化失败，请查看运行日志");
    }

    if (!Strokora::Platform::Windows::Hooks::subclassWindow()) {
        Strokora::Diagnostics::log("[咕咕插件] Game window subclass initialization failed");
        renderFailure.scope = Strokora::Game::HookFailureScope::Graphics;
        renderFailure.location = Strokora::Game::HookFailureLocation::WindowProcedure;
        renderFailure.reason = Strokora::Game::HookFailureReason::WindowProcedure;
        showStartupHookFailure(renderFailure);
        return;
    }

    startupRollback.commit();
    RuntimeCleanup runtimeCleanup;

    if (isMonoBridgeReady) {
        Strokora::Game::HostCallbacks gamePorts;
        gamePorts.reportHookFailure = [](const Strokora::Game::HookFailure& failure) {
            Strokora::Diagnostics::hookFailure(failure);
        };
        gamePorts.requestMainThreadTick = [] {
            Strokora::Platform::Windows::Hooks::requestMainThreadTick();
        };
        gamePorts.beginShutdown = [] {
            if (!Strokora::Platform::Windows::Hooks::shutdownRuntimeOnWindowThread(0))
                Strokora::Platform::Windows::Hooks::beginShutdown();
        };
        gamePorts.waitForRenderHooks = [] {
            Strokora::Platform::Windows::Hooks::waitForRuntimeHooksToDrain();
        };
        gamePorts.setMousePassthrough = [](bool isEnabled) {
            ClickGui::instance().setMousePassthrough(isEnabled);
        };
        gamePorts.resourceModule =
            reinterpret_cast<std::uintptr_t>(
                Strokora::App::moduleHandle);
        Strokora::Game::ModuleRuntime::initialize(
            std::move(gamePorts));
        Strokora::Diagnostics::log(
            "[咕咕插件] Runtime services initialized");
    }
    else {
        Strokora::Diagnostics::log(
            "[咕咕插件] UI-only failure mode initialized");
    }

    Strokora::Platform::Windows::Hooks::endSetup();
    if (isMonoBridgeReady) {
        Strokora::Diagnostics::productionEvent(
            Strokora::Diagnostics::ProductionEvent::RuntimeReady);
        Strokora::Diagnostics::log(
            "[咕咕插件] Setup complete; runtime callbacks enabled");
    }
    else {
        Strokora::Diagnostics::log(
            "[咕咕插件] Setup failed; only failure UI callbacks enabled");
    }
    while (!Strokora::Platform::Windows::Hooks::isShuttingDown()) {
        if (Strokora::Platform::Windows::Hooks::isShuttingDown())
            break;
        Strokora::Platform::Windows::Hooks::requestMainThreadTick();
        Sleep(16);
    }
    runtimeCleanup.run();
}

static void mainThread() noexcept {
    try {
        mainThreadImpl();
    } catch (const std::exception& error) {
        reportBootstrapException(error.what());
    } catch (...) {
        reportBootstrapException("unknown exception");
    }
}

}

DWORD WINAPI initializeRuntime(
        LPVOID ) {
    bool isExpected = false;
    if (!isRuntimeBootstrapStarted.compare_exchange_strong(
            isExpected, true, std::memory_order_acq_rel)) {
        return TRUE;
    }

    try {
        std::thread(mainThread).detach();
    } catch (...) {
        isRuntimeBootstrapStarted.store(false, std::memory_order_release);
        return FALSE;
    }
    return TRUE;
}

}

extern "C" __declspec(dllexport) DWORD WINAPI STROKORA_Initialize(
        LPVOID parameter) {
    return Strokora::App::initializeRuntime(parameter);
}

BOOL APIENTRY DllMain(
        HMODULE module,
        DWORD reason,
        LPVOID ) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        Strokora::App::moduleHandle = module;
    } else if (reason == DLL_PROCESS_DETACH) {
        Strokora::Platform::Windows::Hooks::publishProcessDetach();
    }
    return TRUE;
}
