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

static bool tryCreateRenderTarget(
        IDXGISwapChain* candidateSwapChain,
        ID3D11Device* candidateDevice,
        ID3D11RenderTargetView** renderTarget) {
    if (!candidateSwapChain || !candidateDevice || !renderTarget)
        return false;

    *renderTarget = nullptr;
    ID3D11Texture2D* backBuffer = nullptr;
    const HRESULT bufferResult = candidateSwapChain->GetBuffer(
        0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(bufferResult) || !backBuffer)
        return false;

    const HRESULT viewResult = candidateDevice->CreateRenderTargetView(
        backBuffer, nullptr, renderTarget);
    backBuffer->Release();
    return SUCCEEDED(viewResult) && *renderTarget != nullptr;
}

static bool createRenderTarget() {
    ID3D11RenderTargetView* renderTarget = nullptr;
    if (!tryCreateRenderTarget(
            capturedSwapChain.get(), d3dDevice, &renderTarget)) {
        return false;
    }
    renderTargetView = renderTarget;
    return true;
}

static void cleanupRenderTarget() {
    Strokora::Ui::Backdrop::reset();
    Strokora::Ui::Composite::reset();
    if (renderTargetView) { renderTargetView->Release(); renderTargetView = nullptr; }
}

static void releaseCapturedDevice() {
    cleanupRenderTarget();
    if (deviceContext) {
        deviceContext->Release();
        deviceContext = nullptr;
    }
    if (d3dDevice) {
        d3dDevice->Release();
        d3dDevice = nullptr;
    }
    capturedSwapChain.reset();
    gameWindow = nullptr;
    deviceCaptureState.store(
        DeviceCaptureState::Empty,
        std::memory_order_release);
}

static void tryCaptureDevice(IDXGISwapChain* candidateSwapChain) {
    DeviceCaptureState expected = DeviceCaptureState::Empty;
    if (!deviceCaptureState.compare_exchange_strong(
            expected,
            DeviceCaptureState::Capturing,
            std::memory_order_acq_rel)) {
        return;
    }

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* capturedContext = nullptr;
    ID3D11RenderTargetView* renderTarget = nullptr;
    DXGI_SWAP_CHAIN_DESC description{};

    const HRESULT deviceResult = candidateSwapChain->GetDevice(
        IID_PPV_ARGS(&device));
    if (SUCCEEDED(deviceResult) && device) {
        device->GetImmediateContext(&capturedContext);
    }
    const HRESULT descriptionResult = candidateSwapChain->GetDesc(
        &description);
    const bool isCaptured =
        SUCCEEDED(deviceResult) &&
        device != nullptr &&
        capturedContext != nullptr &&
        SUCCEEDED(descriptionResult) &&
        description.OutputWindow != nullptr &&
        tryCreateRenderTarget(
            candidateSwapChain, device, &renderTarget);

    if (!isCaptured) {
        if (renderTarget)
            renderTarget->Release();
        if (capturedContext)
            capturedContext->Release();
        if (device)
            device->Release();
        deviceCaptureState.store(
            DeviceCaptureState::Empty,
            std::memory_order_release);
        return;
    }

    capturedSwapChain.acquire(candidateSwapChain);
    d3dDevice = device;
    deviceContext = capturedContext;
    gameWindow = description.OutputWindow;
    renderTargetView = renderTarget;
    deviceCaptureState.store(
        DeviceCaptureState::Ready,
        std::memory_order_release);
}

static bool tryRebindCapturedSwapChain(
        IDXGISwapChain* candidateSwapChain) {
    if (!candidateSwapChain)
        return false;
    if (candidateSwapChain == capturedSwapChain.get()) {
        return renderTargetView != nullptr || createRenderTarget();
    }

    DXGI_SWAP_CHAIN_DESC description{};
    ID3D11Device* candidateDeviceRaw = nullptr;
    if (FAILED(candidateSwapChain->GetDesc(&description)) ||
        description.OutputWindow == nullptr ||
        FAILED(candidateSwapChain->GetDevice(
            IID_PPV_ARGS(&candidateDeviceRaw)))) {
        if (candidateDeviceRaw)
            candidateDeviceRaw->Release();
        return false;
    }
    UniqueComPtr<ID3D11Device> candidateDevice(candidateDeviceRaw);
    const D3dCaptureAction action = chooseD3dCaptureAction(
        false,
        description.OutputWindow == gameWindow,
        candidateDevice.get() == d3dDevice,
        isReadyToRender.load(std::memory_order_acquire) &&
            !isInSetup.load(std::memory_order_acquire));
    if (action == D3dCaptureAction::Ignore)
        return false;

    UniqueComPtr<ID3D11DeviceContext> candidateContext;
    if (action == D3dCaptureAction::ReinitializeDevice) {
        candidateDevice->GetImmediateContext(candidateContext.put());
        if (!candidateContext)
            return false;
    }

    ID3D11RenderTargetView* replacementRenderTarget = nullptr;
    if (!tryCreateRenderTarget(
            candidateSwapChain,
            candidateDevice.get(),
            &replacementRenderTarget)) {
        return false;
    }

    if (action == D3dCaptureAction::ReinitializeDevice) {
        ImGui_ImplDX11_Shutdown();
        if (!ImGui_ImplDX11_Init(
                candidateDevice.get(), candidateContext.get())) {
            replacementRenderTarget->Release();
            Strokora::Platform::Windows::Hooks::beginShutdown();
            return false;
        }

        cleanupRenderTarget();
        capturedSwapChain.acquire(candidateSwapChain);
        if (deviceContext)
            deviceContext->Release();
        if (d3dDevice)
            d3dDevice->Release();
        deviceContext = candidateContext.release();
        d3dDevice = candidateDevice.release();
        renderTargetView = replacementRenderTarget;
        Strokora::Diagnostics::log(
            "D3D11 device generation changed; render resources rebound");
        return true;
    }

    cleanupRenderTarget();
    renderTargetView = replacementRenderTarget;
    capturedSwapChain.acquire(candidateSwapChain);
    return true;
}

static void setGameMouseBlocked(bool isBlocked) {
    if (isBlocked == isGameMouseBlocked)
        return;
    const auto result =
        runtimeViews ? runtimeViews->window.setGameMouseBlocked(isBlocked)
            : Strokora::Core::Result::failure("module runtime is unavailable");
    if (result) {
        isGameMouseBlocked = isBlocked;
        isMouseInputFailureLogged = false;
    } else if (!isMouseInputFailureLogged) {
        Strokora::Diagnostics::log(
            "GUI mouse capture failed: %s",
            result.message.c_str());
        isMouseInputFailureLogged = true;
    }
}

static bool shouldBlockStartupScreenMouse() noexcept {
    const ClickGui& clickGui = ClickGui::instance();
    return clickGui.isVisible() &&
           runtimeViews->info.startupState() !=
               Strokora::Game::RuntimeState::Ready;
}

static bool isOverlayUnderCursor(
        Strokora::Game::OverlayKind kind,
        HWND window) {
    if (!isGameWindowForeground() || !window ||
        !runtimeViews->window.isOverlayActive(kind)) {
        return false;
    }
    POINT cursor{};
    return GetCursorPos(&cursor) &&
           ScreenToClient(window, &cursor) &&
           runtimeViews->window.isOverlayHit(
               kind,
               static_cast<float>(cursor.x),
               static_cast<float>(cursor.y));
}

static bool shouldBlockAnyOverlayRegion(HWND window) {
    using Strokora::Game::OverlayKind;
    const OverlayKind interaction =
        overlayMouseInteraction.load(std::memory_order_relaxed);
    return Strokora::Platform::Windows::shouldBlockOverlayPointer(
               false,
               false,
               isOverlayUnderCursor(OverlayKind::Immersive, window),
               interaction == OverlayKind::Immersive) ||
           Strokora::Platform::Windows::shouldBlockOverlayPointer(
               true,
               isLayerDrawingThrough.load(std::memory_order_acquire),
               isOverlayUnderCursor(OverlayKind::Layers, window),
               interaction == OverlayKind::Layers);
}

static void resetOverlayInteraction() noexcept {
    overlayMouseInteraction.store(
        Strokora::Game::OverlayKind::None,
        std::memory_order_relaxed);
}

static bool finalizeRuntimeOnWindowThread() {
    if (!windowShutdown.tryBeginOnWindowThread())
        return windowShutdown.isComplete();

    Strokora::Platform::Windows::Hooks::beginShutdown();
    Strokora::Platform::Windows::Hooks::waitForRuntimeHooksToDrain();

    resetImGuiWindowInputOnWindowThread(gameWindow);
    resetOverlayInteraction();
    isLayerDrawingThrough.store(false, std::memory_order_release);
    setGameMouseBlocked(false);
    if (runtimeViews) runtimeViews->lifecycle.disableRuntimeHooks();
    windowShutdown.completeOnWindowThread();
    return true;
}

static void toggleClickGui() {
    ClickGui::instance().toggle();
    Strokora::Platform::Windows::Hooks::requestMainThreadTick();
}

static void pollImGuiMouseButtons() {
    if (ImGui::GetCurrentContext() == nullptr || !gameWindow)
        return;

    const bool isForeground = isGameWindowForeground();
    const unsigned int pointerButtons =
        uiPointerButtons.load(std::memory_order_acquire);
    ImGuiIO& io = ImGui::GetIO();
    for (int button = 0; button < ImGuiMouseButton_COUNT; ++button) {
        const unsigned int mask = 1u << button;
        const bool isDown =
            isForeground && (pointerButtons & mask) != 0;
        io.AddMouseButtonEvent(button, isDown);
    }
}

static void dispatchMainThreadTick(HWND window) {
    if (!isDispatchThreadLogged) {
        Strokora::Diagnostics::log("Main-thread dispatcher: current=%lu window=%lu",
                      GetCurrentThreadId(),
                      windowThreadId.load(
                          std::memory_order_acquire));
        isDispatchThreadLogged = true;
    }
    ClickGui& clickGui = ClickGui::instance();
    const unsigned int pointerButtons =
        uiPointerButtons.load(std::memory_order_acquire);
    if (overlayMouseInteraction.load(std::memory_order_relaxed) !=
            Strokora::Game::OverlayKind::None &&
        pointerButtons == 0) {
        resetOverlayInteraction();
    }
    const bool shouldBlockMouse =
        shouldBlockStartupScreenMouse() ||
        clickGui.isGameMouseBlocked() ||
        shouldBlockAnyOverlayRegion(window);
    setGameMouseBlocked(shouldBlockMouse);
    if (runtimeViews) {
        const bool isKeyboardCapturedByOverlay =
            publishedWantCaptureKeyboard.load(
                std::memory_order_acquire);
        const bool isGameForeground =
            isGameWindowForeground();
        runtimeViews->window.tick(
            isGameForeground &&
            !clickGui.isVisible() &&
            !isKeyboardCapturedByOverlay);
    }
    isTickMessagePending.store(false, std::memory_order_release);
}
}
}
