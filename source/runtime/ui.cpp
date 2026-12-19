#include "interface/brushes.h"
#include "runtime/ui.h"
#include "interface/interface.h"
#include "host/platform.h"
#include "modules/reconnect_drawing/internal.h"
#include <mutex>

namespace Strokora::Game::Internal {

namespace {

constexpr std::uint32_t rightClickReservationBit(
    Capabilities::RightClickReservation owner) noexcept {
    return 1u << static_cast<std::uint32_t>(owner);
}

}

class UiService::Impl final {
public:
    mutable std::mutex frameMutex;
    RenderFrame frame;
    HostCallbacks callbacks;
    std::atomic<std::uint32_t> rightClickReservations{0};
    std::atomic<bool> suppressNextToggle{false};
    Strokora::Ui::Overlay::PaletteFillOverlayService paletteFill;
    Strokora::Ui::Overlay::ImmersiveOverlayState immersiveState;
    Strokora::Ui::Overlay::ImmersiveOverlayService immersive{immersiveState};
    Strokora::Ui::Overlay::Brushes brushes;
    Strokora::Ui::Overlay::LayerOverlayService layers;
    Strokora::Ui::Overlay::CanvasTransformOverlayService canvasTransform;
};

UiService::UiService() : _impl(std::make_unique<Impl>()) {}
UiService::~UiService() = default;

void UiService::initialize(const HostCallbacks& callbacks) {
    std::lock_guard<std::mutex> lock(_impl->frameMutex);
    _impl->callbacks = callbacks;
}

void UiService::prepareFrame(RenderFrame frame) {
    _impl->immersiveState.setInputAvailable(frame.isGameForeground);
    _impl->canvasTransform.setInputAvailable(frame.isGameForeground);
    _impl->brushes.setInputAvailable(frame.isGameForeground);
    _impl->layers.setInputAvailable(frame.isGameForeground);
    std::lock_guard<std::mutex> lock(_impl->frameMutex);
    _impl->frame = std::move(frame);
}

void UiService::onWindowMessage(std::uint32_t message, std::uintptr_t wordParameter) noexcept {
    if (message == WM_SIZE || message == WM_DPICHANGED) {
        _impl->immersiveState.invalidateLayout(); _impl->canvasTransform.invalidateLayout();
        _impl->layers.invalidateLayout(); _impl->brushes.invalidateLayout();
    }
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && wordParameter == 0)) {
        _impl->immersiveState.setInputAvailable(false); _impl->canvasTransform.setInputAvailable(false);
        _impl->layers.setInputAvailable(false); _impl->brushes.setInputAvailable(false);
    }
    if (message == WM_SETFOCUS || (message == WM_ACTIVATEAPP && wordParameter != 0)) {
        _impl->immersiveState.setInputAvailable(true); _impl->canvasTransform.setInputAvailable(true);
        _impl->layers.setInputAvailable(true); _impl->brushes.setInputAvailable(true);
    }
}

void UiService::renderOverlay() {
    _impl->brushes.render();
    _impl->layers.onOverlayFrame();
    _impl->immersive.renderToggle(ReconnectDrawing::notice());
    _impl->canvasTransform.render();
}

void UiService::reset() noexcept {
    try {
        {
            std::lock_guard<std::mutex> lock(_impl->frameMutex);
            _impl->frame = {};
        }
        _impl->rightClickReservations.store(0, std::memory_order_release);
        _impl->suppressNextToggle.store(false, std::memory_order_release);
        _impl->immersiveState.reset();
        _impl->brushes.publish({});
        _impl->layers.resetLayerSelector();
        _impl->canvasTransform.reset();
    } catch (...) {}
}

bool UiService::isRightClickReserved() const noexcept {
    return _impl->rightClickReservations.load(std::memory_order_acquire) != 0;
}

bool UiService::consumeRightClickToggleSuppression() noexcept {
    const bool suppressed = _impl->suppressNextToggle.exchange(
        false, std::memory_order_acq_rel);
    return suppressed || isRightClickReserved();
}

bool UiService::isImmersiveModeActive() const noexcept {
    return _impl->immersiveState.isImmersiveActive();
}

bool UiService::isOverlayActive(OverlayKind kind) const noexcept {
    switch (kind) {
        case OverlayKind::Immersive:
            return _impl->immersiveState.isToggleActive();
        case OverlayKind::Layers:
            return _impl->brushes.active() || _impl->layers.isLayerSelectorActive() ||
                _impl->canvasTransform.isActive();
        case OverlayKind::None:
        default:
            return false;
    }
}

bool UiService::isOverlayHit(
        OverlayKind kind,
        float x,
        float y) const noexcept {
    if (!isOverlayActive(kind))
        return false;
    switch (kind) {
        case OverlayKind::Immersive:
            return _impl->immersiveState.isToggleHit(x, y);
        case OverlayKind::Layers:
            return _impl->brushes.hit(x, y) || _impl->layers.isLayerSelectorHit(x, y) ||
                _impl->canvasTransform.isHit(x, y);
        case OverlayKind::None:
        default:
            return false;
    }
}

bool UiService::isRightButtonDown() const noexcept {
    std::lock_guard<std::mutex> lock(_impl->frameMutex);
    return _impl->frame.isRightButtonDown;
}

bool UiService::isGameMouseBlocked() const noexcept {
    std::lock_guard<std::mutex> lock(_impl->frameMutex);
    return _impl->frame.isGameMouseBlocked;
}

bool UiService::tryGetCursorClientPosition(
    int& x,
    int& y) const noexcept {
    std::lock_guard<std::mutex> lock(_impl->frameMutex);
    if (!_impl->frame.isCursorValid)
        return false;
    x = _impl->frame.cursorX;
    y = _impl->frame.cursorY;
    return true;
}

void UiService::requestMainThreadTick() {
    std::function<void()> request;
    {
        std::lock_guard<std::mutex> lock(_impl->frameMutex);
        request = _impl->callbacks.requestMainThreadTick;
    }
    if (request)
        request();
}

void UiService::renderDragSwatch(
    std::uint32_t packedRgb,
    std::uint16_t x,
    std::uint16_t y) {
    _impl->paletteFill.renderDragSwatch(packedRgb, x, y);
}

void UiService::reserveRightClick(
        Capabilities::RightClickReservation owner,
        bool isReserved) noexcept {
    const std::uint32_t bit = rightClickReservationBit(owner);
    if (isReserved) {
        _impl->rightClickReservations.fetch_or(
            bit, std::memory_order_acq_rel);
    } else {
        _impl->rightClickReservations.fetch_and(
            ~bit, std::memory_order_acq_rel);
    }
}

void UiService::suppressNextRightClickToggle() noexcept {
    _impl->suppressNextToggle.store(true, std::memory_order_release);
}

void UiService::publishImmersive(
    const Capabilities::ImmersiveOverlayModel& model) noexcept {
    _impl->immersiveState.publish(model);
}

bool UiService::consumeImmersiveToggleRequest() noexcept {
    return _impl->immersiveState.consumeToggleRequest();
}

void UiService::resetImmersive() noexcept {
    _impl->immersiveState.reset();
}

void UiService::publishBrushPalette(const BrushPalette::Model& model) noexcept {
    _impl->brushes.publish(model);
}

BrushPalette::Command UiService::consumeBrushCommand() noexcept {
    return _impl->brushes.consume();
}

void UiService::publishLayerSelector(const Capabilities::LayerSelectorModel& model) {
    _impl->layers.publishLayerSelector(model);
}

Capabilities::LayerCommand UiService::renderLayerSelector() {
    return _impl->layers.renderLayerSelector();
}

bool UiService::isLayerSelectorRequestCurrent(const Capabilities::LayerCommand& command) const noexcept {
    return _impl->layers.isLayerSelectorRequestCurrent(command);
}

void UiService::publishCanvasTransform(
    const Capabilities::CanvasTransformOverlayModel& model) noexcept {
    _impl->canvasTransform.publish(model);
}

bool UiService::tryGetCanvasClientSize(int& width, int& height) const noexcept {
    return _impl->canvasTransform.tryGetClientSize(width, height);
}

bool UiService::consumeCanvasTransformNavigationRequest(
    std::uint16_t& normalizedLeft,
    std::uint16_t& normalizedTop) noexcept {
    return _impl->canvasTransform.consumeNavigationRequest(
        normalizedLeft, normalizedTop);
}

bool UiService::isCanvasTransformControlHit(
        float x,
        float y) const noexcept {
    return _impl->canvasTransform.isHit(x, y);
}

bool UiService::isCanvasTransformCanvasHit(
        float x,
        float y) const noexcept {
    return _impl->canvasTransform.isCanvasHit(x, y);
}

void UiService::resetCanvasTransformOverlay() noexcept {
    _impl->canvasTransform.reset();
}

void UiService::resetLayerSelector() noexcept {
    _impl->layers.resetLayerSelector();
}

void UiService::restoreLayerSelectorGeometry(std::uint16_t x,
    std::uint16_t y,
    std::uint16_t width,
    std::uint16_t height) noexcept {
    _impl->layers.restoreLayerSelectorGeometry(x, y, width, height);
}

void UiService::resetLayerSelectorGeometry() noexcept {
    _impl->layers.resetLayerSelectorGeometry();
}

bool UiService::consumeLayerSelectorGeometry(std::uint16_t& x,
    std::uint16_t& y,
    std::uint16_t& width,
    std::uint16_t& height) noexcept {
    return _impl->layers.consumeLayerSelectorGeometry(x, y, width, height);
}

Core::Result UiService::setMousePassthrough(bool isEnabled) {
    std::function<void(bool)> apply;
    {
        std::lock_guard<std::mutex> lock(_impl->frameMutex);
        apply = _impl->callbacks.setMousePassthrough;
    }
    if (!apply)
        return Core::Result::failure("mouse passthrough UI port is unavailable");
    apply(isEnabled);
    return Core::Result::ok();
}

}
