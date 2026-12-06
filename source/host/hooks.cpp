#include "interface/backdrop.h"
#include "interface/composite.h"
#include "host/platform.h"
#include "interface/interface.h"
#include "host/diagnostics.h"
#include "host/views.h"
#include <optional>

#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#include <windowsx.h>
#undef LoadImage

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <exception>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND, UINT, WPARAM, LPARAM);
extern IMGUI_IMPL_API ImGuiKey ImGui_ImplWin32_KeyEventToImGuiKey(
    WPARAM, LPARAM);

namespace Strokora::Platform::Windows::Hooks {

namespace {

std::optional<RuntimeViews> runtimeViews;

using Strokora::Ui::ClickGui;
using Strokora::Platform::Windows::D3dCallbackGate;
using Strokora::Platform::Windows::UniqueComPtr;
using UniqueWindow = Strokora::Platform::Windows::UniqueNullableHandle<
    HWND,
    DestroyWindow>;

class RegisteredWindowClass final {
public:
    RegisteredWindowClass(ATOM atom, HINSTANCE instance) noexcept
        : _atom(atom), _instance(instance) {}

    ~RegisteredWindowClass() noexcept {
        if (_atom)
            UnregisterClassW(MAKEINTATOM(_atom), _instance);
    }

    RegisteredWindowClass(const RegisteredWindowClass&) = delete;
    RegisteredWindowClass& operator=(
        const RegisteredWindowClass&) = delete;

private:
    ATOM _atom = 0;
    HINSTANCE _instance = nullptr;
};

typedef HRESULT(WINAPI* PresentFunction)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(WINAPI* ResizeBuffersFunction)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

static PresentFunction originalPresent = nullptr;
static ResizeBuffersFunction originalResizeBuffers = nullptr;
static D3dCallbackGate d3dCallbackGate;
static unsigned int capturedSwapChainResizesInFlight = 0;

enum class DeviceCaptureState : unsigned char {
    Empty,
    Capturing,
    Ready,
};

static ID3D11Device* d3dDevice = nullptr;
static ID3D11DeviceContext* deviceContext = nullptr;
static ID3D11RenderTargetView* renderTargetView = nullptr;
static ExplicitComReference<IDXGISwapChain> capturedSwapChain;
static_assert(
    std::is_trivially_destructible_v<decltype(capturedSwapChain)>,
    "captured swap-chain ownership must not run during DLL teardown");
static std::atomic<DeviceCaptureState> deviceCaptureState{
    DeviceCaptureState::Empty};

static std::atomic<bool> isReadyToRender{false};
static std::atomic<bool> isInSetup{false};
static std::atomic<bool> isProcessShuttingDown{false};
static std::atomic<unsigned int> runtimeHooksInFlight{0};
static std::atomic<unsigned int> windowProcInFlight{0};
static thread_local unsigned int runtimeHookDepth = 0;
static thread_local unsigned int windowProcDepth = 0;
static constexpr UINT ConWindowMessageStrokoraMainThreadTick = WM_APP + 0x361;
static constexpr UINT ConWindowMessageStrokoraRuntimeShutdown = WM_APP + 0x362;
static std::atomic<bool> isTickMessagePending{false};
static std::atomic<DWORD> windowThreadId{0};
static std::atomic<std::uint64_t> focusGeneration{1};
static bool isDispatchThreadLogged = false;
static bool isGameMouseBlocked = false;
static bool isMouseInputFailureLogged = false;
static std::atomic<Strokora::Game::OverlayKind>
    overlayMouseInteraction{Strokora::Game::OverlayKind::None};
static std::atomic<unsigned int> uiPointerButtons{0};
static std::atomic<bool> uiRightButtonReleased{false};
static std::atomic<bool> isLayerDrawingThrough{false};
static Strokora::Platform::Windows::ImGuiInputQueue imguiInputQueue;
static_assert(
    std::is_trivially_destructible_v<decltype(imguiInputQueue)>,
    "queued ImGui input must not run cleanup under the loader lock");
static std::atomic<bool> publishedWantCaptureKeyboard{false};
static std::atomic<bool> publishedWantTextInput{false};
static constexpr int ConUnavailableImGuiMouseCursor =
    static_cast<int>(ImGuiMouseCursor_COUNT) + 1;
static std::atomic<int> publishedImGuiMouseCursor{
    ConUnavailableImGuiMouseCursor};
static bool isImGuiForegroundKnown = false;
static bool wasImGuiForeground = false;
static HWND imguiTrackedMouseWindow = nullptr;
static int imguiTrackedMouseArea = 0;
static unsigned int imguiCapturedMouseButtons = 0;
static Strokora::Platform::Windows::WindowShutdownCoordinator
    windowShutdown;
static_assert(
    std::is_trivially_destructible_v<decltype(windowShutdown)>,
    "shutdown arbitration must not run code under the loader lock");

static void resetImGuiWindowInputOnWindowThread(HWND window) noexcept;

class RuntimeHookScope {
public:
    RuntimeHookScope() {
        if (isProcessShuttingDown.load(std::memory_order_seq_cst))
            return;

        runtimeHooksInFlight.fetch_add(
            1, std::memory_order_seq_cst);
        if (isProcessShuttingDown.load(std::memory_order_seq_cst)) {
            runtimeHooksInFlight.fetch_sub(
                1, std::memory_order_seq_cst);
            return;
        }

        ++runtimeHookDepth;
        _isEntered = true;
    }

    ~RuntimeHookScope() {
        if (_isEntered) {
            --runtimeHookDepth;
            runtimeHooksInFlight.fetch_sub(
                1, std::memory_order_seq_cst);
        }
    }

    bool isEntered() const { return _isEntered; }

private:
    bool _isEntered = false;
};

class WindowProcScope {
public:
    WindowProcScope() {
        if (isProcessShuttingDown.load(std::memory_order_seq_cst))
            return;

        windowProcInFlight.fetch_add(1, std::memory_order_seq_cst);
        if (isProcessShuttingDown.load(std::memory_order_seq_cst)) {
            windowProcInFlight.fetch_sub(1, std::memory_order_seq_cst);
            return;
        }

        ++windowProcDepth;
        _isEntered = true;
    }

    ~WindowProcScope() {
        if (_isEntered) {
            --windowProcDepth;
            windowProcInFlight.fetch_sub(1, std::memory_order_seq_cst);
        }
    }

    bool isEntered() const { return _isEntered; }

private:
    bool _isEntered = false;
};

class RenderTargetRestoreScope final {
public:
    explicit RenderTargetRestoreScope(
            ID3D11DeviceContext* context) noexcept
        : _context(context) {
        if (_context) {
            _context->OMGetRenderTargets(
                1, &_renderTarget, &_depthStencil);
        }
    }

    ~RenderTargetRestoreScope() noexcept {
        if (_context) {
            _context->OMSetRenderTargets(
                1, &_renderTarget, _depthStencil);
        }
        if (_renderTarget)
            _renderTarget->Release();
        if (_depthStencil)
            _depthStencil->Release();
    }

    void bind(ID3D11RenderTargetView* renderTarget) noexcept {
        if (_context)
            _context->OMSetRenderTargets(1, &renderTarget, nullptr);
    }

private:
    ID3D11DeviceContext* _context = nullptr;
    ID3D11RenderTargetView* _renderTarget = nullptr;
    ID3D11DepthStencilView* _depthStencil = nullptr;
};

class ImGuiFrameScope final {
public:
    ImGuiFrameScope() noexcept = default;
    ~ImGuiFrameScope() noexcept {
        if (!_isActive || ImGui::GetCurrentContext() == nullptr)
            return;
        try {
            ImGui::EndFrame();
        } catch (...) {
        }
    }

    void begin() noexcept { _isActive = true; }
    void complete() noexcept { _isActive = false; }

private:
    bool _isActive = false;
};

static HWND gameWindow = nullptr;
static std::atomic<WNDPROC> originalWindowProc{nullptr};
static thread_local bool* activeOriginalWindowProcCall = nullptr;

class OriginalWindowProcCallScope final {
public:
    OriginalWindowProcCallScope() noexcept
        : _previous(activeOriginalWindowProcCall) {
        activeOriginalWindowProcCall = &_wasCalled;
    }

    ~OriginalWindowProcCallScope() noexcept {
        activeOriginalWindowProcCall = _previous;
    }

    bool wasCalled() const noexcept { return _wasCalled; }

private:
    bool* _previous = nullptr;
    bool _wasCalled = false;
};

static void reportRuntimeBoundaryFailure(
        const char* boundary,
        const char* detail) noexcept {
    char message[512] = {};
    std::snprintf(
        message,
        sizeof(message),
        "Runtime callback failed (%s): %s",
        boundary ? boundary : "unknown",
        detail ? detail : "unknown exception");
    try {
        Strokora::Diagnostics::log("%s", message);
    } catch (...) {
    }
    Strokora::Platform::Windows::Hooks::beginShutdown();
}

static LRESULT callOriginalWindowProc(
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter) noexcept {
    if (activeOriginalWindowProcCall)
        *activeOriginalWindowProcCall = true;
    const WNDPROC original = originalWindowProc.load(
        std::memory_order_acquire);
    return original
        ? CallWindowProcW(original, window, message, wordParameter, longParameter)
        : DefWindowProcW(window, message, wordParameter, longParameter);
}
}
}
