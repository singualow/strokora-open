#pragma once

#include "modules/canvas_transform/contract.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>

namespace Strokora::Ui::Overlay {

struct CanvasOverlayFrame {
    std::shared_ptr<const Game::Capabilities::CanvasTransformOverlayModel> model;
    std::uint64_t revision = 0, layout = 0, generation = 0;
    bool inputAvailable = true, enabled = true;
};

struct CanvasOverlayRect {
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
    bool contains(float x, float y) const noexcept { return x >= minX && y >= minY && x < maxX && y < maxY; }
    bool valid() const noexcept {
        return std::isfinite(minX) && std::isfinite(minY) && std::isfinite(maxX) && std::isfinite(maxY) && maxX > minX && maxY > minY;
    }
};

struct CanvasOverlayBounds {
    CanvasOverlayRect canvas, map, viewport;
    bool canvasActive = false, previewActive = false;
};

struct CanvasNavigationRequest {
    std::uint64_t layout = 0, generation = 0;
    std::uint16_t left = 0, top = 0;
};

class CanvasOverlayState final {
public:
    CanvasOverlayState() { _frame.model = std::make_shared<const Game::Capabilities::CanvasTransformOverlayModel>(); }
    void publish(const Game::Capabilities::CanvasTransformOverlayModel& model) noexcept {
        try {
            auto candidate = std::make_shared<const Game::Capabilities::CanvasTransformOverlayModel>(model);
            std::lock_guard<std::mutex> lock(_mutex);
            const auto& old = *_frame.model;
            const bool panChanged = old.normalizedViewLeft != model.normalizedViewLeft || old.normalizedViewTop != model.normalizedViewTop;
            const bool contextChanged = old.isVisible != model.isVisible || old.isActive != model.isActive || old.isAnchorValid != model.isAnchorValid;
            const bool layoutChanged = contextChanged || old.normalizedMapLeft != model.normalizedMapLeft || old.normalizedMapTop != model.normalizedMapTop ||
                old.normalizedMapWidth != model.normalizedMapWidth || old.normalizedMapHeight != model.normalizedMapHeight || old.normalizedCanvasLeft != model.normalizedCanvasLeft || old.normalizedCanvasTop != model.normalizedCanvasTop ||
                old.normalizedCanvasWidth != model.normalizedCanvasWidth || old.normalizedCanvasHeight != model.normalizedCanvasHeight ||
                old.zoomPercent != model.zoomPercent || old.normalizedViewWidth != model.normalizedViewWidth || old.normalizedViewHeight != model.normalizedViewHeight;
            _frame.model = std::move(candidate); _frame.enabled = true; ++_frame.revision;
            if (panChanged) _bounds.previewActive = false;
            if (contextChanged) ++_frame.generation;
            if (layoutChanged) { ++_frame.layout; _bounds = {}; _dragging = false; _pending.reset(); }
        } catch (...) { reset(); }
    }
    CanvasOverlayFrame snapshot() const noexcept { std::lock_guard<std::mutex> lock(_mutex); return _frame; }
    bool tryGetClientSize(int& width, int& height) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        width = static_cast<int>(_displayWidth); height = static_cast<int>(_displayHeight);
        return _viewportValid && width > 0 && height > 0;
    }
    void invalidateLayout() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        invalidateLocked();
    }
    void observeViewport(float width, float height, float dpiScale) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_displayWidth == width && _displayHeight == height && _dpiScale == dpiScale) return;
        _displayWidth = width; _displayHeight = height; _dpiScale = dpiScale;
        _viewportValid = std::isfinite(width) && width > 0 && std::isfinite(height) && height > 0 && std::isfinite(dpiScale) && dpiScale > 0;
        invalidateLocked();
    }
    void setInputAvailable(bool available) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_frame.inputAvailable == available) return;
        _frame.inputAvailable = available; ++_frame.generation; invalidateLocked();
    }
    void reset() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        _frame.enabled = false; ++_frame.generation; invalidateLocked();
    }
    bool publishBounds(const CanvasOverlayFrame& frame, CanvasOverlayBounds bounds) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!current(frame)) return false;
        _bounds = bounds;
        _bounds.canvasActive = bounds.canvasActive && canInteract() && bounds.canvas.valid();
        _bounds.previewActive = bounds.previewActive && canNavigate() && bounds.map.valid() && bounds.viewport.valid();
        if (!_bounds.previewActive) _dragging = false;
        return _bounds.canvasActive || _bounds.previewActive;
    }
    bool updateDrag(const CanvasOverlayFrame& frame, float x, float y, bool clicked, bool down, CanvasOverlayRect& viewport) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!current(frame) || !_bounds.previewActive || !canNavigate()) return false;
        if (!_dragging && clicked && _bounds.viewport.contains(x, y)) {
            _dragging = true; _dragX = x - _bounds.viewport.minX; _dragY = y - _bounds.viewport.minY;
        }
        if (!down) _dragging = false;
        if (_dragging && std::isfinite(x) && std::isfinite(y)) {
            const auto& model = *_frame.model;
            const float width = model.normalizedViewWidth / 65535.0f, height = model.normalizedViewHeight / 65535.0f;
            const float left = std::clamp((x - _dragX - _bounds.map.minX) / (_bounds.map.maxX - _bounds.map.minX), 0.0f, std::max(0.0f, 1.0f - width));
            const float top = std::clamp((y - _dragY - _bounds.map.minY) / (_bounds.map.maxY - _bounds.map.minY), 0.0f, std::max(0.0f, 1.0f - height));
            _pending = CanvasNavigationRequest{_frame.layout, _frame.generation,
                static_cast<std::uint16_t>(std::lround(left * 65535.0f)), static_cast<std::uint16_t>(std::lround(top * 65535.0f))};
            const float viewWidth = _bounds.viewport.maxX - _bounds.viewport.minX, viewHeight = _bounds.viewport.maxY - _bounds.viewport.minY;
            _bounds.viewport.minX = _bounds.map.minX + left * (_bounds.map.maxX - _bounds.map.minX);
            _bounds.viewport.minY = _bounds.map.minY + top * (_bounds.map.maxY - _bounds.map.minY);
            _bounds.viewport.maxX = _bounds.viewport.minX + viewWidth; _bounds.viewport.maxY = _bounds.viewport.minY + viewHeight;
        }
        viewport = _bounds.viewport;
        return true;
    }
    bool consumeNavigation(std::uint16_t& left, std::uint16_t& top) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        auto request = _pending; _pending.reset();
        if (!request || request->layout != _frame.layout || request->generation != _frame.generation || !canNavigate()) return false;
        left = request->left; top = request->top; return true;
    }
    bool isActive() const noexcept { std::lock_guard<std::mutex> lock(_mutex); return canNavigate() && _bounds.previewActive; }
    bool isHit(float x, float y) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return canNavigate() && _bounds.previewActive && (_dragging || _bounds.viewport.contains(x, y));
    }
    bool isCanvasHit(float x, float y) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return canInteract() && _bounds.canvasActive && _bounds.canvas.contains(x, y);
    }
private:
    bool current(const CanvasOverlayFrame& frame) const noexcept {
        return frame.revision == _frame.revision && frame.layout == _frame.layout && frame.generation == _frame.generation;
    }
    bool canInteract() const noexcept { return _viewportValid && _frame.enabled && _frame.inputAvailable && _frame.model->isVisible && _frame.model->isActive && _frame.model->isAnchorValid; }
    bool canNavigate() const noexcept { return canInteract() && _frame.model->zoomPercent > 100; }
    void invalidateLocked() noexcept { ++_frame.revision; ++_frame.layout; _bounds = {}; _pending.reset(); _dragging = false; }
    mutable std::mutex _mutex;
    CanvasOverlayFrame _frame;
    CanvasOverlayBounds _bounds;
    std::optional<CanvasNavigationRequest> _pending;
    bool _dragging = false;
    float _dragX = 0, _dragY = 0;
    float _displayWidth = 0, _displayHeight = 0, _dpiScale = 0;
    bool _viewportValid = false;
};

}
