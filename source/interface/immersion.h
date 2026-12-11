#pragma once

#include "modules/immersive_mode/contract.h"

#include <cmath>
#include <mutex>
#include <optional>

namespace Strokora::Ui::Overlay {

struct ImmersiveOverlayFrame {
    Game::Capabilities::ImmersiveOverlayModel model;
    std::uint64_t revision = 0;
    std::uint64_t layoutRevision = 0;
    std::uint64_t generation = 0;
    bool inputAvailable = true;
};

struct ImmersiveToggleBounds {
    std::uint64_t layoutRevision = 0;
    std::uint64_t generation = 0;
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
    float displayWidth = 0, displayHeight = 0, dpiScale = 1;
    bool active = false;
};

struct ImmersiveToggleRequest {
    std::uint64_t generation = 0;
    std::uint64_t layoutRevision = 0;
};

class ImmersiveOverlayPort {
public:
    virtual ~ImmersiveOverlayPort() = default;
    virtual ImmersiveOverlayFrame snapshot() const = 0;
    virtual bool requestToggle(ImmersiveToggleRequest request) = 0;
    virtual bool publishBounds(const ImmersiveToggleBounds& bounds) = 0;
};

class ImmersiveOverlayState final : public ImmersiveOverlayPort {
public:
    void publish(const Game::Capabilities::ImmersiveOverlayModel& model) noexcept {
        try {
            std::lock_guard<std::mutex> lock(_mutex);
            const auto& old = _frame.model;
            const bool layoutChanged = old.isVisible != model.isVisible || old.isAnchorValid != model.isAnchorValid ||
                old.normalizedAnchorX != model.normalizedAnchorX || old.normalizedToggleTop != model.normalizedToggleTop ||
                old.viewportWidth != model.viewportWidth || old.viewportHeight != model.viewportHeight;
            const bool contextChanged = old.isVisible != model.isVisible || old.isAnchorValid != model.isAnchorValid ||
                old.isImmersive != model.isImmersive;
            _frame.model = model;
            ++_frame.revision;
            if (layoutChanged) { ++_frame.layoutRevision; _bounds.active = false; _pending.reset(); }
            if (contextChanged) { ++_frame.generation; _bounds.active = false; _pending.reset(); }
        } catch (...) { reset(); }
    }

    void setInputAvailable(bool available) noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_frame.inputAvailable == available) return;
        _frame.inputAvailable = available;
        ++_frame.revision;
        ++_frame.layoutRevision;
        ++_frame.generation;
        _bounds.active = false;
        _pending.reset();
    }

    void invalidateLayout() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        ++_frame.revision;
        ++_frame.layoutRevision;
        _bounds.active = false;
        _pending.reset();
    }

    void reset() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        _frame.model = {};
        ++_frame.revision;
        ++_frame.layoutRevision;
        ++_frame.generation;
        _bounds.active = false;
        _pending.reset();
    }

    ImmersiveOverlayFrame snapshot() const override {
        std::lock_guard<std::mutex> lock(_mutex);
        return _frame;
    }

    bool requestToggle(ImmersiveToggleRequest request) override {
        std::lock_guard<std::mutex> lock(_mutex);
        if (request.generation != _frame.generation || request.layoutRevision != _frame.layoutRevision || !canInteract() || _pending) return false;
        _pending = request;
        return true;
    }

    bool consumeToggleRequest() noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        const bool valid = _pending && _pending->generation == _frame.generation &&
            _pending->layoutRevision == _frame.layoutRevision && canInteract();
        _pending.reset();
        return valid;
    }

    bool publishBounds(const ImmersiveToggleBounds& bounds) override {
        std::lock_guard<std::mutex> lock(_mutex);
        if (bounds.layoutRevision != _frame.layoutRevision || bounds.generation != _frame.generation) return false;
        _bounds = bounds;
        _bounds.active = bounds.active && canInteract() && std::isfinite(bounds.minX) && std::isfinite(bounds.minY) &&
            std::isfinite(bounds.maxX) && std::isfinite(bounds.maxY) && bounds.maxX > bounds.minX && bounds.maxY > bounds.minY &&
            std::isfinite(bounds.displayWidth) && bounds.displayWidth > 0 &&
            std::isfinite(bounds.displayHeight) && bounds.displayHeight > 0 &&
            std::isfinite(bounds.dpiScale) && bounds.dpiScale > 0;
        return _bounds.active;
    }

    bool isImmersiveActive() const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return _frame.model.isImmersive;
    }
    bool isToggleActive() const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return _bounds.active && canInteract();
    }
    bool isToggleHit(float x, float y) const noexcept {
        std::lock_guard<std::mutex> lock(_mutex);
        return _bounds.active && canInteract() && x >= _bounds.minX && y >= _bounds.minY && x < _bounds.maxX && y < _bounds.maxY;
    }

private:
    bool canInteract() const noexcept { return _frame.inputAvailable && _frame.model.isVisible && _frame.model.isAnchorValid; }
    mutable std::mutex _mutex;
    ImmersiveOverlayFrame _frame;
    ImmersiveToggleBounds _bounds;
    std::optional<ImmersiveToggleRequest> _pending;
};

}
