#include "interface/backdrop.h"
#include "interface/composite.h"
#include "host/platform.h"
#include "interface/interface.h"
#include "host/diagnostics.h"
#include "host/views.h"
#include "modules/native_layers/contract/pen.h"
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
static UINT32 layerPenPointerId = 0;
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

static void setGameMouseBlocked(bool isBlocked, bool finishReleasedStroke = false) {
    if (isBlocked == isGameMouseBlocked)
        return;
    const auto result =
        runtimeViews ? runtimeViews->window.setGameMouseBlocked(isBlocked, finishReleasedStroke)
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

static bool isKeyboardMessage(UINT message) {
    return message == WM_KEYDOWN || message == WM_KEYUP ||
           message == WM_SYSKEYDOWN || message == WM_SYSKEYUP;
}

enum ImGuiKeyStateMask : std::uint16_t {
    ImGuiKeyStateCtrl = 1u << 0,
    ImGuiKeyStateShift = 1u << 1,
    ImGuiKeyStateAlt = 1u << 2,
    ImGuiKeyStateSuper = 1u << 3,
    ImGuiKeyStateLeftShift = 1u << 4,
    ImGuiKeyStateRightShift = 1u << 5,
    ImGuiKeyStateLeftCtrl = 1u << 6,
    ImGuiKeyStateRightCtrl = 1u << 7,
    ImGuiKeyStateLeftAlt = 1u << 8,
    ImGuiKeyStateRightAlt = 1u << 9,
};

static bool isVirtualKeyDown(int key) noexcept {
    return (GetKeyState(key) & 0x8000) != 0;
}

static bool isPhysicalShortcutDown(
    Strokora::Game::ShortcutBinding binding) noexcept {
    using namespace Strokora::Game;
    ShortcutModifier active = ShortcutModifier::None;
    if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)
        active = active | ShortcutModifier::Control;
    if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0)
        active = active | ShortcutModifier::Shift;
    if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0)
        active = active | ShortcutModifier::Alt;
    return binding.key > 0 && binding.key < 256 &&
        (GetAsyncKeyState(binding.key) & 0x8000) != 0 &&
        active == Capabilities::shortcutEffectiveModifiers(binding);
}

static std::uint16_t captureImGuiKeyState() noexcept {
    std::uint16_t state = 0;
    const auto add = [&state](bool isDown, ImGuiKeyStateMask mask) {
        if (isDown)
            state |= static_cast<std::uint16_t>(mask);
    };
    add(isVirtualKeyDown(VK_CONTROL), ImGuiKeyStateCtrl);
    add(isVirtualKeyDown(VK_SHIFT), ImGuiKeyStateShift);
    add(isVirtualKeyDown(VK_MENU), ImGuiKeyStateAlt);
    add(isVirtualKeyDown(VK_LWIN) || isVirtualKeyDown(VK_RWIN),
        ImGuiKeyStateSuper);
    add(isVirtualKeyDown(VK_LSHIFT), ImGuiKeyStateLeftShift);
    add(isVirtualKeyDown(VK_RSHIFT), ImGuiKeyStateRightShift);
    add(isVirtualKeyDown(VK_LCONTROL), ImGuiKeyStateLeftCtrl);
    add(isVirtualKeyDown(VK_RCONTROL), ImGuiKeyStateRightCtrl);
    add(isVirtualKeyDown(VK_LMENU), ImGuiKeyStateLeftAlt);
    add(isVirtualKeyDown(VK_RMENU), ImGuiKeyStateRightAlt);
    return state;
}

static int mouseButtonFromWindowMessage(
        UINT message,
        WPARAM wordParameter) noexcept {
    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
        return 0;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
        return 1;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
        return 2;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
        return GET_XBUTTON_WPARAM(wordParameter) == XBUTTON1 ? 3 : 4;
    default:
        return -1;
    }
}

static bool isMouseButtonDownMessage(UINT message) noexcept {
    return message == WM_LBUTTONDOWN ||
           message == WM_LBUTTONDBLCLK ||
           message == WM_RBUTTONDOWN ||
           message == WM_RBUTTONDBLCLK ||
           message == WM_MBUTTONDOWN ||
           message == WM_MBUTTONDBLCLK ||
           message == WM_XBUTTONDOWN ||
           message == WM_XBUTTONDBLCLK;
}

static bool isMouseButtonUpMessage(UINT message) noexcept {
    return message == WM_LBUTTONUP ||
           message == WM_RBUTTONUP ||
           message == WM_MBUTTONUP ||
           message == WM_XBUTTONUP;
}

static void updateUiPointerState(
        UINT message,
        WPARAM wordParameter) noexcept {
    const int button = mouseButtonFromWindowMessage(
        message, wordParameter);
    if (button < 0)
        return;

    const unsigned int mask = 1u << button;
    if (isMouseButtonDownMessage(message)) {
        uiPointerButtons.fetch_or(mask, std::memory_order_acq_rel);
    } else if (isMouseButtonUpMessage(message)) {
        const unsigned int previous = uiPointerButtons.fetch_and(
            ~mask, std::memory_order_acq_rel);
        if (button == ImGuiMouseButton_Right &&
            (previous & mask) != 0 &&
            isGameWindowForeground()) {
            uiRightButtonReleased.store(true, std::memory_order_release);
        }
    }
}

static bool readRawMouseInput(
        LPARAM longParameter,
        RAWMOUSE& mouse) noexcept {
    RAWINPUT input{};
    UINT size = sizeof(input);
    const UINT bytesRead = GetRawInputData(
        reinterpret_cast<HRAWINPUT>(longParameter),
        RID_INPUT,
        &input,
        &size,
        sizeof(RAWINPUTHEADER));
    if (bytesRead == static_cast<UINT>(-1) ||
        bytesRead < sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) ||
        input.header.dwType != RIM_TYPEMOUSE) {
        return false;
    }
    mouse = input.data.mouse;
    return true;
}

static void resetImGuiWindowInputOnWindowThread(HWND window) noexcept {
    if (imguiTrackedMouseWindow) {
        TRACKMOUSEEVENT cancel{
            sizeof(cancel), TME_CANCEL, imguiTrackedMouseWindow, 0};
        TrackMouseEvent(&cancel);
    }
    imguiTrackedMouseWindow = nullptr;
    imguiTrackedMouseArea = 0;
    layerPenPointerId = 0;
    Strokora::Game::LayerPenInput::penPointer.store(false);
    if (imguiCapturedMouseButtons != 0 && GetCapture() == window)
        ReleaseCapture();
    imguiCapturedMouseButtons = 0;
    uiPointerButtons.store(0, std::memory_order_release);
    uiRightButtonReleased.store(false, std::memory_order_release);
    isLayerDrawingThrough.store(false, std::memory_order_release);
}

static bool prepareImGuiWindowMessage(
        HWND window,
        UINT message,
        WPARAM wordParameter) noexcept {
    if (message == WM_MOUSEMOVE || message == WM_NCMOUSEMOVE) {
        const int area = message == WM_MOUSEMOVE ? 1 : 2;
        if (imguiTrackedMouseWindow != window ||
            imguiTrackedMouseArea != area) {
            if (imguiTrackedMouseWindow) {
                TRACKMOUSEEVENT cancel{
                    sizeof(cancel), TME_CANCEL,
                    imguiTrackedMouseWindow, 0};
                TrackMouseEvent(&cancel);
            }
            TRACKMOUSEEVENT track{
                sizeof(track),
                static_cast<DWORD>(
                    area == 2 ? TME_LEAVE | TME_NONCLIENT : TME_LEAVE),
                window,
                0};
            TrackMouseEvent(&track);
            imguiTrackedMouseWindow = window;
            imguiTrackedMouseArea = area;
        }
        return true;
    }

    if (message == WM_MOUSELEAVE || message == WM_NCMOUSELEAVE) {
        const int area = message == WM_MOUSELEAVE ? 1 : 2;
        if (imguiTrackedMouseWindow != window ||
            imguiTrackedMouseArea != area) {
            return false;
        }
        imguiTrackedMouseWindow = nullptr;
        imguiTrackedMouseArea = 0;
        return true;
    }

    const int button = mouseButtonFromWindowMessage(
        message, wordParameter);
    if (button >= 0) {
        const unsigned int mask = 1u << button;
        if (isMouseButtonDownMessage(message)) {
            const HWND capturedWindow = GetCapture();
            if (imguiCapturedMouseButtons != 0 &&
                capturedWindow != window) {
                imguiCapturedMouseButtons = 0;
            }
            if (imguiCapturedMouseButtons == 0 &&
                capturedWindow == nullptr) {
                SetCapture(window);
            }
            imguiCapturedMouseButtons |= mask;
        } else {
            imguiCapturedMouseButtons &= ~mask;
            if (imguiCapturedMouseButtons == 0 &&
                GetCapture() == window) {
                ReleaseCapture();
            }
        }
        return true;
    }

    if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE) {
        imguiCapturedMouseButtons = 0;
        return false;
    }
    return true;
}

static bool isQueuedImGuiMessage(UINT message) noexcept {
    switch (message) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_ACTIVATEAPP:
    case WM_INPUTLANGCHANGE:
    case WM_CHAR:
    case WM_IME_CHAR:
    case WM_DEVICECHANGE:
        return true;
    default:
        return false;
    }
}

static bool queueImGuiWindowMessage(
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter) noexcept {
    if (!prepareImGuiWindowMessage(
            window, message, wordParameter) ||
        !isQueuedImGuiMessage(message)) {
        return false;
    }

    Strokora::Platform::Windows::ImGuiWindowMessage queued;
    queued.window = window;
    queued.message = message;
    queued.wordParameter = wordParameter;
    queued.longParameter = longParameter;
    if (isKeyboardMessage(message))
        queued.keyState = captureImGuiKeyState();
    imguiInputQueue.push(queued);
    return true;
}

static bool hasImGuiKeyState(
        std::uint16_t state,
        ImGuiKeyStateMask mask) noexcept {
    return (state & static_cast<std::uint16_t>(mask)) != 0;
}

static void addImGuiKeyEvent(
        ImGuiIO& io,
        ImGuiKey key,
        bool isDown,
        int nativeKey,
        int scanCode) {
    io.AddKeyEvent(key, isDown);
    io.SetKeyEventNativeData(key, nativeKey, scanCode);
}

static void processQueuedImGuiKey(
        ImGuiIO& io,
        const Strokora::Platform::Windows::ImGuiWindowMessage& message) {
    const bool isDown =
        message.message == WM_KEYDOWN ||
        message.message == WM_SYSKEYDOWN;
    io.AddKeyEvent(
        ImGuiMod_Ctrl,
        hasImGuiKeyState(message.keyState, ImGuiKeyStateCtrl));
    io.AddKeyEvent(
        ImGuiMod_Shift,
        hasImGuiKeyState(message.keyState, ImGuiKeyStateShift));
    io.AddKeyEvent(
        ImGuiMod_Alt,
        hasImGuiKeyState(message.keyState, ImGuiKeyStateAlt));
    io.AddKeyEvent(
        ImGuiMod_Super,
        hasImGuiKeyState(message.keyState, ImGuiKeyStateSuper));

    if (message.wordParameter >= 256)
        return;
    const ImGuiKey key = ImGui_ImplWin32_KeyEventToImGuiKey(
        message.wordParameter, message.longParameter);
    const int nativeKey = static_cast<int>(message.wordParameter);
    const int scanCode = static_cast<int>(
        LOBYTE(HIWORD(message.longParameter)));
    if (key == ImGuiKey_PrintScreen && !isDown) {
        addImGuiKeyEvent(
            io, key, true, nativeKey, scanCode);
    }
    if (key != ImGuiKey_None) {
        addImGuiKeyEvent(
            io, key, isDown, nativeKey, scanCode);
    }

    const auto addSide = [&](
            ImGuiKey sideKey,
            int virtualKey,
            ImGuiKeyStateMask stateMask) {
        if (hasImGuiKeyState(message.keyState, stateMask) == isDown) {
            addImGuiKeyEvent(
                io, sideKey, isDown, virtualKey, scanCode);
        }
    };
    if (nativeKey == VK_SHIFT) {
        addSide(
            ImGuiKey_LeftShift, VK_LSHIFT,
            ImGuiKeyStateLeftShift);
        addSide(
            ImGuiKey_RightShift, VK_RSHIFT,
            ImGuiKeyStateRightShift);
    } else if (nativeKey == VK_CONTROL) {
        addSide(
            ImGuiKey_LeftCtrl, VK_LCONTROL,
            ImGuiKeyStateLeftCtrl);
        addSide(
            ImGuiKey_RightCtrl, VK_RCONTROL,
            ImGuiKeyStateRightCtrl);
    } else if (nativeKey == VK_MENU) {
        addSide(
            ImGuiKey_LeftAlt, VK_LMENU,
            ImGuiKeyStateLeftAlt);
        addSide(
            ImGuiKey_RightAlt, VK_RMENU,
            ImGuiKeyStateRightAlt);
    }
}

static void processQueuedImGuiMessage(
        ImGuiIO& io,
        const Strokora::Platform::Windows::ImGuiWindowMessage& message) {
    switch (message.message) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE: {
        POINT position{
            GET_X_LPARAM(message.longParameter),
            GET_Y_LPARAM(message.longParameter)};
        if (message.message == WM_NCMOUSEMOVE)
            ScreenToClient(message.window, &position);
        io.AddMousePosEvent(
            static_cast<float>(position.x),
            static_cast<float>(position.y));
        return;
    }
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        return;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK: {
        const int button = mouseButtonFromWindowMessage(
            message.message, message.wordParameter);
        if (button >= 0) {
            io.AddMouseButtonEvent(
                button,
                isMouseButtonDownMessage(message.message));
        }
        return;
    }
    case WM_MOUSEWHEEL:
        io.AddMouseWheelEvent(
            0.0f,
            static_cast<float>(
                GET_WHEEL_DELTA_WPARAM(message.wordParameter)) /
                static_cast<float>(WHEEL_DELTA));
        return;
    case WM_MOUSEHWHEEL:
        io.AddMouseWheelEvent(
            -static_cast<float>(
                GET_WHEEL_DELTA_WPARAM(message.wordParameter)) /
                static_cast<float>(WHEEL_DELTA),
            0.0f);
        return;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        processQueuedImGuiKey(io, message);
        return;
    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
        const bool isFocused = message.message == WM_SETFOCUS;
        io.AddFocusEvent(isFocused);
        wasImGuiForeground = isFocused;
        isImGuiForegroundKnown = true;
        return;
    }
    case WM_ACTIVATEAPP: {
        const bool isFocused = message.wordParameter != FALSE;
        io.AddFocusEvent(isFocused);
        wasImGuiForeground = isFocused;
        isImGuiForegroundKnown = true;
        return;
    }
    case WM_INPUTLANGCHANGE:
    case WM_CHAR:
    case WM_IME_CHAR:
    case WM_DEVICECHANGE:
        ImGui_ImplWin32_WndProcHandler(
            message.window,
            message.message,
            message.wordParameter,
            message.longParameter);
        return;
    default:
        return;
    }
}

static void drainImGuiInputQueue() {
    if (ImGui::GetCurrentContext() == nullptr) {
        imguiInputQueue.reset();
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    const auto batch = imguiInputQueue.drain();
    if (batch.didOverflow) {
        io.ClearInputKeys();
        io.ClearInputMouse();
        Strokora::Diagnostics::log(
            "ImGui input queue overflowed; input state reset");
    }
    for (std::size_t index = 0; index < batch.size; ++index)
        processQueuedImGuiMessage(io, batch.messages[index]);
}

static void synchronizeImGuiForegroundFocus(bool isForeground) {
    if (ImGui::GetCurrentContext() == nullptr)
        return;
    if (isImGuiForegroundKnown &&
        wasImGuiForeground == isForeground) {
        return;
    }
    ImGui::GetIO().AddFocusEvent(isForeground);
    wasImGuiForeground = isForeground;
    isImGuiForegroundKnown = true;
}

static void pollImGuiKeyboardModifiers() {
    if (ImGui::GetCurrentContext() == nullptr)
        return;
    ImGuiIO& io = ImGui::GetIO();
    const bool isForeground = isGameWindowForeground();
    const auto isDown = [isForeground](int key) {
        return isForeground &&
               (GetAsyncKeyState(key) & 0x8000) != 0;
    };
    io.AddKeyEvent(ImGuiMod_Ctrl, isDown(VK_CONTROL));
    io.AddKeyEvent(ImGuiMod_Shift, isDown(VK_SHIFT));
    io.AddKeyEvent(ImGuiMod_Alt, isDown(VK_MENU));
    io.AddKeyEvent(
        ImGuiMod_Super,
        isDown(VK_LWIN) || isDown(VK_RWIN));
    io.AddKeyEvent(ImGuiKey_LeftShift, isDown(VK_LSHIFT));
    io.AddKeyEvent(ImGuiKey_RightShift, isDown(VK_RSHIFT));
    io.AddKeyEvent(ImGuiKey_LeftSuper, isDown(VK_LWIN));
    io.AddKeyEvent(ImGuiKey_RightSuper, isDown(VK_RWIN));
}

static void clearPublishedImGuiOutputState() noexcept {
    publishedWantCaptureKeyboard.store(
        false, std::memory_order_release);
    publishedWantTextInput.store(
        false, std::memory_order_release);
    publishedImGuiMouseCursor.store(
        ConUnavailableImGuiMouseCursor,
        std::memory_order_release);
}

static void publishImGuiOutputState() noexcept {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context) {
        clearPublishedImGuiOutputState();
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    publishedWantCaptureKeyboard.store(
        io.WantCaptureKeyboard, std::memory_order_release);
    publishedWantTextInput.store(
        io.WantTextInput, std::memory_order_release);
    const int cursor =
        (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) != 0
            ? ConUnavailableImGuiMouseCursor
            : static_cast<int>(
                  io.MouseDrawCursor
                      ? ImGuiMouseCursor_None
                      : ImGui::GetMouseCursor());
    publishedImGuiMouseCursor.store(
        cursor, std::memory_order_release);
}

static LPCWSTR cursorResourceForImGui(int cursor) noexcept {
    switch (static_cast<ImGuiMouseCursor>(cursor)) {
    case ImGuiMouseCursor_TextInput: return IDC_IBEAM;
    case ImGuiMouseCursor_ResizeAll: return IDC_SIZEALL;
    case ImGuiMouseCursor_ResizeEW: return IDC_SIZEWE;
    case ImGuiMouseCursor_ResizeNS: return IDC_SIZENS;
    case ImGuiMouseCursor_ResizeNESW: return IDC_SIZENESW;
    case ImGuiMouseCursor_ResizeNWSE: return IDC_SIZENWSE;
    case ImGuiMouseCursor_Hand: return IDC_HAND;
    case ImGuiMouseCursor_Wait: return IDC_WAIT;
    case ImGuiMouseCursor_Progress: return IDC_APPSTARTING;
    case ImGuiMouseCursor_NotAllowed: return IDC_NO;
    default: return IDC_ARROW;
    }
}

static bool applyPublishedImGuiCursor(LPARAM longParameter) noexcept {
    if (LOWORD(longParameter) != HTCLIENT)
        return false;
    const int cursor = publishedImGuiMouseCursor.load(
        std::memory_order_acquire);
    if (cursor == ConUnavailableImGuiMouseCursor)
        return false;
    if (cursor == static_cast<int>(ImGuiMouseCursor_None)) {
        SetCursor(nullptr);
    } else {
        SetCursor(LoadCursorW(nullptr, cursorResourceForImGui(cursor)));
    }
    return true;
}

static bool isPrimaryPointerDownMessage(UINT message) noexcept {
    return message == WM_LBUTTONDOWN ||
           message == WM_LBUTTONDBLCLK;
}

static bool isPrimaryPointerUpMessage(UINT message) noexcept {
    return message == WM_LBUTTONUP;
}

static void beginLayerDrawingThroughIfAvailable(
        HWND window,
        UINT message) {
    if (!isPrimaryPointerDownMessage(message))
        return;

    using Strokora::Game::OverlayKind;
    const bool canReachGameCanvas =
        isGameWindowForeground() &&
        runtimeViews->window.isOverlayActive(
            OverlayKind::Layers) &&
        !shouldBlockStartupScreenMouse() &&
        !ClickGui::instance().isGameMouseBlocked() &&
        !isOverlayUnderCursor(OverlayKind::Immersive, window) &&
        !isOverlayUnderCursor(OverlayKind::Layers, window);
    isLayerDrawingThrough.store(
        canReachGameCanvas, std::memory_order_release);
    if (canReachGameCanvas) setGameMouseBlocked(false);
}

static bool tryHandleOverlayMessage(
        Strokora::Game::OverlayKind kind,
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter,
        LRESULT& result) {
    const bool isUnderCursor = isOverlayUnderCursor(kind, window);
    const bool isLayerOverlay =
        kind == Strokora::Game::OverlayKind::Layers;
    const bool isDrawingThrough =
        isLayerOverlay &&
        isLayerDrawingThrough.load(std::memory_order_acquire);
    bool isInteraction =
        overlayMouseInteraction.load(std::memory_order_relaxed) == kind;
    bool isBlocked =
        Strokora::Platform::Windows::shouldBlockOverlayPointer(
            isLayerOverlay,
            isDrawingThrough,
            isUnderCursor,
            isInteraction);
    if (isUnderCursor && isBlocked)
        setGameMouseBlocked(true);
    if (isUnderCursor && isBlocked &&
        ((message == WM_INPUT &&
          uiPointerButtons.load(std::memory_order_acquire) != 0) ||
         isMouseButtonDownMessage(message))) {
        auto expected = Strokora::Game::OverlayKind::None;
        overlayMouseInteraction.compare_exchange_strong(
            expected,
            kind,
            std::memory_order_relaxed);
        setGameMouseBlocked(true);
    }

    isInteraction =
        overlayMouseInteraction.load(std::memory_order_relaxed) == kind;
    isBlocked = Strokora::Platform::Windows::shouldBlockOverlayPointer(
        isLayerOverlay,
        isDrawingThrough,
        isUnderCursor,
        isInteraction);
    if (isInteraction &&
        (message == WM_CAPTURECHANGED ||
         message == WM_CANCELMODE)) {
        resetOverlayInteraction();
    }
    if (!isBlocked)
        return false;

    switch (message) {
    case WM_INPUT:
        result = DefWindowProcW(
            window, message, wordParameter, longParameter);
        return true;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEMOVE:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        result = 1;
        return true;
    default:
        return false;
    }
}

static bool handleLayerPenPointer(HWND window, UINT message, WPARAM wordParameter, LPARAM longParameter) {
    using namespace Strokora::Game;
    if (message != WM_POINTERDOWN && message != WM_POINTERUPDATE && message != WM_POINTERUP &&
        message != WM_POINTERENTER && message != WM_POINTERLEAVE && message != WM_POINTERCAPTURECHANGED)
        return false;
    const UINT32 id = GET_POINTERID_WPARAM(wordParameter);
    POINTER_INPUT_TYPE type{};
    const bool owned = layerPenPointerId != 0 && layerPenPointerId == id;
    if (!owned && (!IS_POINTER_PRIMARY_WPARAM(wordParameter) || !GetPointerType(id, &type) || type != PT_PEN))
        return false;
    LayerPenInput::penPointer.store(true);
    const bool hover = message == WM_POINTERUPDATE && !IS_POINTER_INCONTACT_WPARAM(wordParameter);
    if (!owned && ((message != WM_POINTERDOWN && !hover) || !LayerPenInput::panelEnabled.load()))
        return false;

    POINT point{GET_X_LPARAM(longParameter), GET_Y_LPARAM(longParameter)};
    const bool clientPoint = ScreenToClient(window, &point) != FALSE;
    const LPARAM position = MAKELPARAM(point.x, point.y);
    if (owned) {
        const bool cancel = message == WM_POINTERCAPTURECHANGED || IS_POINTER_CANCELED_WPARAM(wordParameter);
        if (cancel || message == WM_POINTERUP) {
            layerPenPointerId = 0;
            if (cancel) queueImGuiWindowMessage(window, WM_MOUSEMOVE, 0, MAKELPARAM(-32768, -32768));
            else queueImGuiWindowMessage(window, WM_MOUSEMOVE, 0, position);
            updateUiPointerState(WM_LBUTTONUP, 0);
            queueImGuiWindowMessage(window, WM_LBUTTONUP, 0, position);
            resetOverlayInteraction();
        } else if (message == WM_POINTERUPDATE) {
            queueImGuiWindowMessage(window, WM_MOUSEMOVE, MK_LBUTTON, position);
        }
        return true;
    }

    if (!clientPoint || !isGameWindowForeground() || ClickGui::instance().isGameMouseBlocked() ||
        shouldBlockStartupScreenMouse() ||
        runtimeViews->window.isOverlayHit(OverlayKind::Immersive, float(point.x), float(point.y)) ||
        !runtimeViews->window.isOverlayHit(OverlayKind::Layers, float(point.x), float(point.y)))
        return false;
    if (hover) {
        queueImGuiWindowMessage(window, WM_MOUSEMOVE, 0, position);
        return false;
    }
    layerPenPointerId = id;
    overlayMouseInteraction.store(OverlayKind::Layers);
    setGameMouseBlocked(true);
    queueImGuiWindowMessage(window, WM_MOUSEMOVE, 0, position);
    updateUiPointerState(WM_LBUTTONDOWN, 0);
    queueImGuiWindowMessage(window, WM_LBUTTONDOWN, 0, position);
    return true;
}

static LRESULT hookWindowProcImpl(
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter) {
    if (message == ConWindowMessageStrokoraRuntimeShutdown) {
        return finalizeRuntimeOnWindowThread() ? 1 : 0;
    }

    WindowProcScope windowProcScope;
    if (!windowProcScope.isEntered()) {
        return callOriginalWindowProc(
            window, message, wordParameter, longParameter);
    }

    const bool isEndingSession =
        message == WM_ENDSESSION && wordParameter != FALSE;
    if (message == WM_CLOSE || message == WM_DESTROY ||
        message == WM_NCDESTROY || isEndingSession) {
        finalizeRuntimeOnWindowThread();
    }
    if (Strokora::Platform::Windows::Hooks::isShuttingDown()) {
        return callOriginalWindowProc(
            window, message, wordParameter, longParameter);
    }

    using namespace Strokora::Game;
    if (isMouseCompatibilityInputMessage(message)) {
        INPUT_MESSAGE_SOURCE source{};
        const bool pen = (GetMessageExtraInfo() & 0xffffff80) == 0xff515700 ||
            (GetCurrentInputMessageSource(&source) && source.deviceType == IMDT_PEN);
        LayerPenInput::penPointer.store(pen);
    }
    if (handleLayerPenPointer(window, message, wordParameter, longParameter))
        return 0;
    updateUiPointerState(message, wordParameter);
    RAWMOUSE rawMouse{};
    const bool hasRawMouseInput =
        message == WM_INPUT &&
        readRawMouseInput(longParameter, rawMouse);
    runtimeViews->window.publishInputMessage(
        static_cast<std::uint32_t>(message),
        static_cast<std::uintptr_t>(wordParameter),
        static_cast<std::intptr_t>(longParameter));
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS ||
        message == WM_ACTIVATEAPP) {
        focusGeneration.fetch_add(1, std::memory_order_acq_rel);
    }
    if (message == WM_KILLFOCUS ||
        (message == WM_ACTIVATEAPP && wordParameter == FALSE)) {
        layerPenPointerId = 0;
        LayerPenInput::penPointer.store(false);
        resetOverlayInteraction();
        uiPointerButtons.store(0, std::memory_order_release);
        uiRightButtonReleased.store(
            false, std::memory_order_release);
        isLayerDrawingThrough.store(false, std::memory_order_release);
        setGameMouseBlocked(false);
    }
    beginLayerDrawingThroughIfAvailable(window, message);
    const bool shouldPassLayerDrawingThrough =
        isLayerDrawingThrough.load(std::memory_order_acquire) &&
        !ClickGui::instance().isGameMouseBlocked() &&
        !isOverlayUnderCursor(Strokora::Game::OverlayKind::Immersive, window) &&
        (Strokora::Platform::Windows::
             isMouseCompatibilityInputMessage(message) ||
         message == WM_INPUT);
    if (shouldPassLayerDrawingThrough) {
        const LRESULT result = callOriginalWindowProc(window, message, wordParameter, longParameter);
        if (isPrimaryPointerUpMessage(message)) {
            isLayerDrawingThrough.store(false, std::memory_order_release);
            setGameMouseBlocked(ClickGui::instance().isGameMouseBlocked() ||
                shouldBlockAnyOverlayRegion(window), true);
        }
        return result;
    }
    if (isPrimaryPointerUpMessage(message)) {
        isLayerDrawingThrough.store(false, std::memory_order_release);
    }
    if (message == WM_CANCELMODE || (message == WM_CAPTURECHANGED && longParameter != 0 &&
            reinterpret_cast<HWND>(longParameter) != window)) {
        isLayerDrawingThrough.store(false, std::memory_order_release);
    }
    if (message == WM_INPUT && !hasRawMouseInput) {
        return callOriginalWindowProc(
            window, message, wordParameter, longParameter);
    }
    if (message == ConWindowMessageStrokoraMainThreadTick) {
        dispatchMainThreadTick(window);
        return 0;
    }
    const bool isClickGuiVisible =
        ClickGui::instance().isVisible();
    using Strokora::Game::OverlayKind;
    const bool isOverlayShown =
        runtimeViews->window.isOverlayActive(
            OverlayKind::Immersive) ||
        runtimeViews->window.isOverlayActive(
            OverlayKind::Layers);
    const bool isOverlayInteraction =
        overlayMouseInteraction.load(std::memory_order_relaxed) !=
        OverlayKind::None;
    if (isClickGuiVisible ||
        isOverlayShown ||
        isOverlayInteraction) {
        const bool isTextRequestedByOverlay =
            publishedWantTextInput.load(
                std::memory_order_acquire);
        const bool isKeyboardRequestedByOverlay =
            publishedWantCaptureKeyboard.load(
                std::memory_order_acquire);
        const bool isKeyboardMessageType = isKeyboardMessage(message);
        const bool isTextInputMessage = message == WM_CHAR;

        const bool isMousePassthrough =
            !isClickGuiVisible ||
            (!shouldBlockStartupScreenMouse() &&
             ClickGui::instance().isMousePassthrough());
        const bool isSetCursorMessage = message == WM_SETCURSOR;
        const bool isLayerCursorBlocked =
            Strokora::Platform::Windows::shouldBlockOverlayPointer(
                true,
                isLayerDrawingThrough.load(std::memory_order_acquire),
                isOverlayUnderCursor(OverlayKind::Layers, window),
                overlayMouseInteraction.load(std::memory_order_relaxed) ==
                    OverlayKind::Layers);
        const auto cursorOwner =
            Strokora::Platform::Windows::resolveWindowCursorOwner(
                isClickGuiVisible,
                isSetCursorMessage &&
                    (isOverlayUnderCursor(
                         OverlayKind::Immersive, window) ||
                     isLayerCursorBlocked),
                isOverlayInteraction);
        const bool shouldForwardToImGui =
            Strokora::Platform::Windows::shouldForwardMessageToImGui(
                isSetCursorMessage, cursorOwner) &&
            ((!isKeyboardMessageType && !isTextInputMessage) ||
             (isKeyboardMessageType && isKeyboardRequestedByOverlay) ||
             (isTextInputMessage && isTextRequestedByOverlay));
        bool isHandled = false;
        if (shouldForwardToImGui) {
            if (isSetCursorMessage) {
                isHandled = applyPublishedImGuiCursor(longParameter);
            } else {
                queueImGuiWindowMessage(
                    window,
                    message,
                    wordParameter,
                    longParameter);
            }
        }

        if (isSetCursorMessage) {
            if (cursorOwner ==
                    Strokora::Platform::Windows::WindowCursorOwner::ImGui &&
                isHandled) {
                return 1;
            }
            return callOriginalWindowProc(
                window, message, wordParameter, longParameter);
        }

        LRESULT overlayResult = 0;
        if (tryHandleOverlayMessage(
                OverlayKind::Immersive,
                window,
                message,
                wordParameter,
                longParameter,
                overlayResult)) {
            return overlayResult;
        }
        if (tryHandleOverlayMessage(
                OverlayKind::Layers,
                window,
                message,
                wordParameter,
                longParameter,
                overlayResult)) {
            return overlayResult;
        }
        if (!isMousePassthrough) {
            switch (message) {
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
            case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
            case WM_MOUSEMOVE: case WM_INPUT:
                return 0;
            }
        }

        if ((isKeyboardMessageType &&
             (isKeyboardRequestedByOverlay ||
              Strokora::Ui::isShortcutCaptureActive())) ||
            (isTextInputMessage && isTextRequestedByOverlay)) {
            return 0;
        }
    }
    return callOriginalWindowProc(window, message, wordParameter, longParameter);
}

static LRESULT WINAPI hookWindowProc(
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter) noexcept {
    OriginalWindowProcCallScope originalCallScope;
    try {
        return hookWindowProcImpl(
            window, message, wordParameter, longParameter);
    } catch (const std::exception& error) {
        reportRuntimeBoundaryFailure("WndProc", error.what());
    } catch (...) {
        reportRuntimeBoundaryFailure("WndProc", "unknown exception");
    }

    if (originalCallScope.wasCalled())
        return 0;
    return callOriginalWindowProc(
        window, message, wordParameter, longParameter);
}

static void renderPresentFrame(IDXGISwapChain* currentSwapChain) {
    if (capturedSwapChainResizesInFlight != 0)
        return;

    if (isProcessShuttingDown.load(std::memory_order_acquire))
        return;

    if (deviceCaptureState.load(std::memory_order_acquire) !=
        DeviceCaptureState::Ready) {
        tryCaptureDevice(currentSwapChain);
    }

    if (deviceCaptureState.load(std::memory_order_acquire) !=
            DeviceCaptureState::Ready ||
        !tryRebindCapturedSwapChain(currentSwapChain)) {
        return;
    }

    if (!isReadyToRender.load(std::memory_order_acquire) ||
        isInSetup.load(std::memory_order_acquire) || !deviceContext)
        return;

    const bool shouldSuppressModuleUi =
        runtimeViews->render.shouldSuppressModuleUi();
    ClickGui::instance().setSuppressed(shouldSuppressModuleUi);
    const bool isGameForeground = isGameWindowForeground();
    const unsigned int pointerButtons =
        uiPointerButtons.load(std::memory_order_acquire);
    bool isUiToggleReleased = false;
    bool isRightButtonReleased = false;
    {
        static FocusedButtonTracker uiToggle;
        static FocusedButtonTracker rightButton;
        static int trackedUiToggleKey = 0;
        const std::uint64_t currentFocusGeneration =
            gameWindowFocusGeneration();
        const auto uiToggleBinding =
            runtimeViews->shortcuts.shortcut(
                Strokora::Game::ShortcutId::ToggleUi);
        if (trackedUiToggleKey != uiToggleBinding.key) {
            uiToggle.reset();
            trackedUiToggleKey = uiToggleBinding.key;
        }
        const bool isUiToggleDown = isGameForeground &&
            isPhysicalShortcutDown(uiToggleBinding);
        const bool isRightButtonDown =
            isGameForeground &&
            (pointerButtons & (1u << ImGuiMouseButton_Right)) != 0;
        isUiToggleReleased = uiToggle.update(
            isGameForeground,
            isUiToggleDown,
            currentFocusGeneration).isReleased;
        const bool hasPendingRightRelease =
            uiRightButtonReleased.exchange(
                false, std::memory_order_acq_rel);
        isRightButtonReleased =
            rightButton.update(
                isGameForeground,
                isRightButtonDown,
                currentFocusGeneration).isReleased ||
            (isGameForeground && hasPendingRightRelease);
        if (isUiToggleReleased && !shouldSuppressModuleUi &&
            !Strokora::Ui::isShortcutCaptureActive()) {
            toggleClickGui();
        }
    }

    const bool isGameMouseBlockedForFrame =
        ClickGui::instance().isGameMouseBlocked() ||
        shouldBlockAnyOverlayRegion(gameWindow);
    POINT cursor{};
    const bool isCursorValid =
        isGameForeground && gameWindow &&
        GetCursorPos(&cursor) &&
        ScreenToClient(gameWindow, &cursor);
    int cursorX = 0;
    int cursorY = 0;
    if (isCursorValid) {
        cursorX = cursor.x;
        cursorY = cursor.y;
    }
    Strokora::Game::RenderFrame gameApiFrame;
    gameApiFrame.isGameMouseBlocked = isGameMouseBlockedForFrame;
    gameApiFrame.isGameForeground = isGameForeground;
    gameApiFrame.isCursorValid = isCursorValid;
    gameApiFrame.cursorX = cursorX;
    gameApiFrame.cursorY = cursorY;
    runtimeViews->render.present(
        std::move(gameApiFrame));


    if (ClickGui::instance().shouldRender())
        Strokora::Ui::Backdrop::capture(d3dDevice, deviceContext, currentSwapChain);
    else
        Strokora::Ui::Backdrop::invalidate();

    ClickGui::instance().prepareInitialDpi();
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    drainImGuiInputQueue();
    synchronizeImGuiForegroundFocus(isGameForeground);
    pollImGuiKeyboardModifiers();
    pollImGuiMouseButtons();
    ImGui::NewFrame();
    ImGuiFrameScope frameScope;
    frameScope.begin();

    ClickGui::instance().render();
    runtimeViews->render.overlay();
    if (isRightButtonReleased) {
        const bool isRightClickReserved =
            runtimeViews->rightClick.consumeRightClickToggleSuppression();
        const bool isOverlayClickReserved =
            shouldBlockAnyOverlayRegion(gameWindow);
        if (!isUiToggleReleased &&
            !shouldSuppressModuleUi &&
            !isRightClickReserved &&
            !isOverlayClickReserved) {
            if (runtimeViews->rightClick.shouldToggleOnRightClick()) {
                toggleClickGui();
            }
        }
    }

    ImGui::Render();
    publishImGuiOutputState();
    frameScope.complete();

    RenderTargetRestoreScope renderTargetScope(deviceContext);
    renderTargetScope.bind(renderTargetView);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

static HRESULT WINAPI hookPresent(
        IDXGISwapChain* currentSwapChain,
        UINT syncInterval,
        UINT flags) noexcept {
    RuntimeHookScope runtimeScope;
    {
        D3dCallbackGate::Scope callbackScope(d3dCallbackGate);
        if (!callbackScope.isPrimary()) {
            return originalPresent
                ? originalPresent(currentSwapChain, syncInterval, flags)
                : DXGI_ERROR_INVALID_CALL;
        }

        try {
            if (runtimeScope.isEntered()) {
                renderPresentFrame(currentSwapChain);
            }
        } catch (const std::exception& error) {
            reportRuntimeBoundaryFailure("Present", error.what());
        } catch (...) {
            reportRuntimeBoundaryFailure("Present", "unknown exception");
        }
    }

    return originalPresent
        ? originalPresent(currentSwapChain, syncInterval, flags)
        : DXGI_ERROR_INVALID_CALL;
}

static HRESULT WINAPI hookResizeBuffers(IDXGISwapChain* currentSwapChain, UINT bufferCount,
    UINT width, UINT height, DXGI_FORMAT format, UINT flags) noexcept {
    RuntimeHookScope runtimeScope;
    if (!runtimeScope.isEntered())
        return originalResizeBuffers
            ? originalResizeBuffers(
                  currentSwapChain, bufferCount, width, height, format, flags)
            : DXGI_ERROR_INVALID_CALL;

    bool isCapturedSwapChain = false;
    {
        D3dCallbackGate::Scope callbackScope(d3dCallbackGate);
        if (!callbackScope.isPrimary()) {
            return originalResizeBuffers
                ? originalResizeBuffers(
                      currentSwapChain, bufferCount, width, height, format, flags)
                : DXGI_ERROR_INVALID_CALL;
        }

        isCapturedSwapChain =
            currentSwapChain != nullptr &&
            currentSwapChain == capturedSwapChain.get();
        if (isCapturedSwapChain) {
            const bool isFirstCapturedResize =
                capturedSwapChainResizesInFlight == 0;
            ++capturedSwapChainResizesInFlight;
            try {
                if (isFirstCapturedResize)
                    cleanupRenderTarget();
            } catch (const std::exception& error) {
                reportRuntimeBoundaryFailure(
                    "ResizeBuffers cleanup", error.what());
            } catch (...) {
                reportRuntimeBoundaryFailure(
                    "ResizeBuffers cleanup", "unknown exception");
            }
        }
    }

    const HRESULT resizeResult = originalResizeBuffers
        ? originalResizeBuffers(
              currentSwapChain, bufferCount, width, height, format, flags)
        : DXGI_ERROR_INVALID_CALL;

    if (isCapturedSwapChain) {
        D3dCallbackGate::Scope callbackScope(d3dCallbackGate);
        try {
            if (capturedSwapChainResizesInFlight != 0)
                --capturedSwapChainResizesInFlight;
            if (capturedSwapChainResizesInFlight == 0 &&
                currentSwapChain == capturedSwapChain.get() &&
                !isProcessShuttingDown.load(std::memory_order_acquire)) {
                createRenderTarget();
            }
        } catch (const std::exception& error) {
            reportRuntimeBoundaryFailure(
                "ResizeBuffers rebuild", error.what());
        } catch (...) {
            reportRuntimeBoundaryFailure(
                "ResizeBuffers rebuild", "unknown exception");
        }
    }
    return resizeResult;
}

}


bool tryGetCapturedDevice(
        HWND& window,
        ID3D11Device*& device) noexcept {
    window = nullptr;
    device = nullptr;
    if (deviceCaptureState.load(std::memory_order_acquire) !=
        DeviceCaptureState::Ready) {
        return false;
    }

    window = gameWindow;
    device = d3dDevice;
    return window != nullptr && device != nullptr;
}

bool isGameWindowForeground() noexcept {
    const HWND window = gameWindow;
    return window != nullptr && GetForegroundWindow() == window;
}

std::uint64_t gameWindowFocusGeneration() noexcept {
    return focusGeneration.load(std::memory_order_acquire);
}

void beginSetup() {
    imguiInputQueue.reset();
    clearPublishedImGuiOutputState();
    isImGuiForegroundKnown = false;
    wasImGuiForeground = false;
    isInSetup.store(true, std::memory_order_release);
}

void endSetup() {
    runtimeViews->lifecycle.notifySceneStartupComplete();
    isInSetup.store(false, std::memory_order_release);
    isReadyToRender.store(true, std::memory_order_release);
}

void rollbackStartup() noexcept {
    isProcessShuttingDown.store(true, std::memory_order_seq_cst);
    isReadyToRender.store(false, std::memory_order_release);
    isInSetup.store(true, std::memory_order_release);
    isTickMessagePending.store(false, std::memory_order_release);

    Strokora::Platform::Windows::Hooks::waitForRuntimeHooksToDrain();
    imguiInputQueue.reset();
    clearPublishedImGuiOutputState();

    D3dCallbackGate::Scope callbackScope(d3dCallbackGate);
    releaseCapturedDevice();
    resetOverlayInteraction();
}

void beginShutdown() noexcept {
    const bool isFirstShutdown = !isProcessShuttingDown.exchange(
        true, std::memory_order_seq_cst);
    isReadyToRender.store(false, std::memory_order_release);
    isTickMessagePending.store(false, std::memory_order_release);
    clearPublishedImGuiOutputState();
    if (isFirstShutdown) {
        try {
            if (runtimeViews) runtimeViews->lifecycle.beginShutdown();
        } catch (...) {
        }
        resetOverlayInteraction();
    }
}

bool shutdownRuntimeOnWindowThread(DWORD timeoutMs) noexcept {
    if (windowShutdown.isComplete()) {
        return true;
    }

    HWND window = gameWindow;
    const DWORD windowThread =
        windowThreadId.load(std::memory_order_acquire);
    if (!window || windowThread == 0 || !IsWindow(window)) {
        while (windowShutdown.state() ==
                   Strokora::Platform::Windows::WindowShutdownState::WindowThreadRunning &&
               GetCurrentThreadId() != windowThread) {
            Sleep(16);
        }
        return windowShutdown.isComplete();
    }

    if (GetCurrentThreadId() == windowThread)
        return finalizeRuntimeOnWindowThread();

    DWORD_PTR messageResult = 0;
    const LRESULT delivered = SendMessageTimeoutW(
        window,
        ConWindowMessageStrokoraRuntimeShutdown,
        0,
        0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK,
        timeoutMs,
        &messageResult);
    if (delivered != 0 && messageResult != 0 &&
        windowShutdown.isComplete()) {
        return true;
    }

    beginShutdown();
    bool isShutdownMessagePosted = false;
    while (!windowShutdown.isComplete()) {
        if (windowShutdown.state() !=
                Strokora::Platform::Windows::WindowShutdownState::WindowThreadRunning) {
            if (!IsWindow(window) ||
                GetWindowThreadProcessId(window, nullptr) != windowThread) {
                if (windowShutdown.state() !=
                        Strokora::Platform::Windows::WindowShutdownState::WindowThreadRunning) {
                    return windowShutdown.isComplete();
                }
            } else if (!isShutdownMessagePosted) {
                isShutdownMessagePosted = PostMessageW(
                    window, ConWindowMessageStrokoraRuntimeShutdown, 0, 0) != FALSE;
            }
        }
        Sleep(16);
    }
    return true;
}

void releaseRuntimeResources() noexcept {
    Strokora::Platform::Windows::Hooks::waitForRuntimeHooksToDrain();
    imguiInputQueue.reset();
    clearPublishedImGuiOutputState();
    D3dCallbackGate::Scope callbackScope(d3dCallbackGate);
    releaseCapturedDevice();
    resetOverlayInteraction();
}

void publishProcessDetach() noexcept {
    static_assert(
        std::atomic<bool>::is_always_lock_free,
        "process detach publication must remain lock-free");
    static_assert(
        std::atomic<int>::is_always_lock_free,
        "cursor publication must remain lock-free");
    isProcessShuttingDown.store(true, std::memory_order_seq_cst);
    isReadyToRender.store(false, std::memory_order_release);
    isTickMessagePending.store(false, std::memory_order_release);
    clearPublishedImGuiOutputState();
}

bool isShuttingDown() {
    return isProcessShuttingDown.load(std::memory_order_acquire);
}

void waitForRuntimeHooksToDrain() {
    if (runtimeHookDepth == 0) {
        while (runtimeHooksInFlight.load(
                   std::memory_order_seq_cst) != 0) {
            Sleep(1);
        }
    }
    if (windowProcDepth == 0) {
        while (windowProcInFlight.load(
                   std::memory_order_seq_cst) != 0) {
            Sleep(1);
        }
    }
}

bool subclassWindow() noexcept {
    if (!gameWindow)
        return false;

    const DWORD targetWindowThreadId = GetWindowThreadProcessId(
        gameWindow, nullptr);
    if (targetWindowThreadId == 0)
        return false;

    SetLastError(ERROR_SUCCESS);
    const LONG_PTR current = GetWindowLongPtrW(
        gameWindow, GWLP_WNDPROC);
    if (current == 0)
        return false;

    originalWindowProc.store(
        reinterpret_cast<WNDPROC>(current),
        std::memory_order_release);
    windowThreadId.store(
        targetWindowThreadId, std::memory_order_release);

    SetLastError(ERROR_SUCCESS);
    const LONG_PTR previous = SetWindowLongPtrW(
        gameWindow,
        GWLP_WNDPROC,
        reinterpret_cast<LONG_PTR>(hookWindowProc));
    if (previous == 0) {
        if (GetLastError() == ERROR_SUCCESS) {
            SetWindowLongPtrW(
                gameWindow, GWLP_WNDPROC, current);
        }
        originalWindowProc.store(
            nullptr, std::memory_order_release);
        windowThreadId.store(0, std::memory_order_release);
        return false;
    }

    originalWindowProc.store(
        reinterpret_cast<WNDPROC>(previous),
        std::memory_order_release);
    return true;
}

void requestMainThreadTick() {
    if (Strokora::Platform::Windows::Hooks::isShuttingDown())
        return;

    HWND window = gameWindow;
    if (!window || !originalWindowProc.load(
            std::memory_order_acquire)) {
        return;
    }

    bool isExpected = false;
    if (!isTickMessagePending.compare_exchange_strong(
            isExpected, true, std::memory_order_acq_rel)) {
        return;
    }

    if (!PostMessageW(window, ConWindowMessageStrokoraMainThreadTick, 0, 0)) {
        isTickMessagePending.store(false, std::memory_order_release);
    }
}

bool init(Game::HookFailure& failure, RuntimeViews runtime) {
    runtimeViews.emplace(runtime);
    failure = {};
    failure.scope = Game::HookFailureScope::Graphics;
    wchar_t className[32];
    swprintf(
        className,
        _countof(className),
        L"STROKORA_%llu",
        static_cast<unsigned long long>(GetTickCount64()));

    WNDCLASSEXW windowClass = {
        sizeof(WNDCLASSEXW), CS_CLASSDC, DefWindowProcW, 0, 0,
        GetModuleHandleW(nullptr), nullptr, nullptr, nullptr, nullptr,
        className, nullptr };
    const ATOM windowClassAtom = RegisterClassExW(&windowClass);
    if (!windowClassAtom) {
        Strokora::Diagnostics::log("Render probe window registration failed: error=%lu", GetLastError());
        failure.location = Game::HookFailureLocation::WindowClass;
        failure.reason = Game::HookFailureReason::WindowClass;
        return false;
    }
    RegisteredWindowClass registeredWindowClass(
        windowClassAtom, windowClass.hInstance);
    UniqueWindow dummyWindow(CreateWindowExW(
        0, className, L"", WS_OVERLAPPEDWINDOW,
        0, 0, 1, 1, nullptr, nullptr,
        windowClass.hInstance, nullptr));
    if (!dummyWindow) {
        Strokora::Diagnostics::log("Render probe window creation failed: error=%lu", GetLastError());
        failure.location = Game::HookFailureLocation::CaptureWindow;
        failure.reason = Game::HookFailureReason::CaptureWindow;
        return false;
    }

    DXGI_SWAP_CHAIN_DESC swapChainDescription{};
    swapChainDescription.BufferCount = 1;
    swapChainDescription.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDescription.OutputWindow = dummyWindow.get();
    swapChainDescription.SampleDesc.Count = 1;
    swapChainDescription.Windowed = TRUE;
    swapChainDescription.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UniqueComPtr<IDXGISwapChain> dummySwapChain;
    UniqueComPtr<ID3D11Device> dummyDevice;
    UniqueComPtr<ID3D11DeviceContext> dummyContext;
    const HRESULT deviceResult = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION,
        &swapChainDescription, dummySwapChain.put(), dummyDevice.put(),
        nullptr, dummyContext.put());

    if (FAILED(deviceResult) ||
        !dummySwapChain || !dummyDevice || !dummyContext) {
        Strokora::Diagnostics::log("D3D11 probe device creation failed: HRESULT=0x%08lx", deviceResult);
        failure.location = Game::HookFailureLocation::D3dDevice;
        failure.reason = Game::HookFailureReason::D3dDevice;
        return false;
    }

    void** vtable = *reinterpret_cast<void***>(dummySwapChain.get());
    originalPresent = reinterpret_cast<PresentFunction>(vtable[8]);
    originalResizeBuffers =
        reinterpret_cast<ResizeBuffersFunction>(vtable[13]);
    namespace DetourBackend = Strokora::Platform::Windows::Detours;
    const std::vector<DetourBackend::Binding> bindings{
        {reinterpret_cast<void**>(&originalPresent),
         vtable[8],
         reinterpret_cast<void*>(&hookPresent),
         "IDXGISwapChain::Present"},
        {reinterpret_cast<void**>(&originalResizeBuffers),
         vtable[13],
         reinterpret_cast<void*>(&hookResizeBuffers),
         "IDXGISwapChain::ResizeBuffers"},
    };
    const DetourBackend::AttachResult attach =
        DetourBackend::attachBatch(bindings);
    const bool isHookSetReady =
        attach.isSuccess && originalPresent != nullptr &&
        originalResizeBuffers != nullptr;
    if (!isHookSetReady) {
        originalPresent = nullptr;
        originalResizeBuffers = nullptr;
        failure = DetourBackend::summarizeFailure(attach, Game::HookFailureScope::Graphics);
        std::size_t failed = attach.failedBinding;
        const auto count = (std::min)(static_cast<std::size_t>(attach.failureCount),
            attach.failureHistory.size());
        if (failed >= bindings.size() && count)
            failed = attach.failureHistory[count - 1].failedBinding;
        if (failed < bindings.size()) {
            failure.location = failed == 0 ? Game::HookFailureLocation::Present
                : Game::HookFailureLocation::ResizeBuffers;
        }
        if (attach.isSuccess)
            failure.reason = Game::HookFailureReason::OriginalUnavailable;
    }

    try {
        const std::size_t failureCount = (std::min)(
            static_cast<std::size_t>(attach.failureCount),
            attach.failureHistory.size());
        for (std::size_t failureIndex = 0;
             failureIndex < failureCount;
             ++failureIndex) {
            const DetourBackend::AttemptFailure& attempt =
                attach.failureHistory[failureIndex];
            const char* failedLabel = "none";
            if (attempt.failedBinding < bindings.size() &&
                bindings[attempt.failedBinding].label) {
                failedLabel = bindings[attempt.failedBinding].label;
            }
            const std::string diagnostic =
                DetourBackend::describeAttemptFailure(attempt);
            Strokora::Diagnostics::log(
                "DXGI detour attempt failed: %s, binding=%s",
                diagnostic.c_str(),
                failedLabel);
        }

        if (!isHookSetReady) {
            const std::string error =
                DetourBackend::describeError(attach.errorCode);
            const char* failedLabel = "none";
            if (attach.failedBinding < bindings.size() &&
                bindings[attach.failedBinding].label) {
                failedLabel = bindings[attach.failedBinding].label;
            }
            Strokora::Diagnostics::log(
                "DXGI detour transaction failed: phase=%s, error=%ld (%s), "
                "attempt=%u, binding=%s, threads=%u/%u, skipped=%u",
                DetourBackend::phaseName(attach.phase),
                static_cast<long>(attach.errorCode),
                error.c_str(),
                attach.attempts,
                failedLabel,
                attach.threadsEnlisted,
                attach.threadsEnumerated,
                attach.threadsSkipped);
        } else {
            Strokora::Diagnostics::log(
                "DXGI detour transaction committed: attempt=%u, "
                "threads=%u/%u, skipped=%u",
                attach.attempts,
                attach.threadsEnlisted,
                attach.threadsEnumerated,
                attach.threadsSkipped);
        }
    } catch (...) {
    }

    return isHookSetReady;
}

}
