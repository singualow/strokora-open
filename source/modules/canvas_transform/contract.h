#pragma once

#include "runtime/game/contract/objects.h"

namespace Strokora::Game::Capabilities {

using namespace Events;

class Canvas {
public:
    struct TransformSnapshot {
        bool isAvailable = false;
        std::uint16_t normalizedMapLeft = 0;
        std::uint16_t normalizedMapTop = 0;
        std::uint16_t normalizedMapWidth = 0;
        std::uint16_t normalizedMapHeight = 0;
        std::uint16_t zoomPercent = 100;
        std::uint16_t normalizedCanvasLeft = 0;
        std::uint16_t normalizedCanvasTop = 0;
        std::uint16_t normalizedCanvasWidth = 0;
        std::uint16_t normalizedCanvasHeight = 0;
        std::uint16_t normalizedViewLeft = 0;
        std::uint16_t normalizedViewTop = 0;
        std::uint16_t normalizedViewWidth = 0;
        std::uint16_t normalizedViewHeight = 0;
    };

    virtual ~Canvas() = default;
    virtual DrawModuleRef drawModule() = 0;
    virtual bool isCanvasTransformBridgeReady() const noexcept = 0;
    virtual TransformSnapshot tickCanvasTransform(
        DrawModuleRef module,
        bool shouldKeepTransform,
        int wheelSteps,
        int navigationLeft,
        int navigationTop,
        int dragDeltaX,
        int dragDeltaY,
        int cursorX,
        int cursorY,
        int clientWidth,
        int clientHeight) = 0;
    virtual void remapCanvasTransformPoint(
        DrawModuleRef module,
        Events::Vector2& point) noexcept = 0;
    virtual bool isCanvasTransformActive() const noexcept = 0;
    virtual void resetCanvasTransform() = 0;
    virtual bool isGameTextInputFocused() = 0;
};

struct CanvasTransformOverlayModel {
    bool isVisible = false;
    bool isActive = false;
    bool isAnchorValid = false;
    std::uint16_t normalizedMapLeft = 0;
    std::uint16_t normalizedMapTop = 0;
    std::uint16_t normalizedMapWidth = 0;
    std::uint16_t normalizedMapHeight = 0;
    std::uint16_t zoomPercent = 100;
    std::uint16_t normalizedCanvasLeft = 0;
    std::uint16_t normalizedCanvasTop = 0;
    std::uint16_t normalizedCanvasWidth = 0;
    std::uint16_t normalizedCanvasHeight = 0;
    std::uint16_t normalizedViewLeft = 0;
    std::uint16_t normalizedViewTop = 0;
    std::uint16_t normalizedViewWidth = 0;
    std::uint16_t normalizedViewHeight = 0;
};

class CanvasOverlay {
public:
    virtual ~CanvasOverlay() = default;
    virtual bool tryGetCanvasClientSize(int& width, int& height) const noexcept = 0;
    virtual bool tryGetCursorClientPosition(int& x, int& y) const noexcept = 0;
    virtual void publishCanvasTransform(
        const CanvasTransformOverlayModel& model) noexcept = 0;
    virtual bool consumeCanvasTransformNavigationRequest(
        std::uint16_t& normalizedLeft,
        std::uint16_t& normalizedTop) noexcept = 0;
    virtual bool isCanvasTransformControlHit(
        float x,
        float y) const noexcept = 0;
    virtual bool isCanvasTransformCanvasHit(
        float x,
        float y) const noexcept = 0;
    virtual void resetCanvasTransformOverlay() noexcept = 0;
};

}
