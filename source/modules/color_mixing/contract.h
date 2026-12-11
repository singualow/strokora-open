#pragma once
#include <optional>

#include "runtime/game/contract/objects.h"

namespace Strokora::Game {

enum class ColorPickFallback : std::uint8_t {
    Background,
    White,
};

}

namespace Strokora::Game::ColorMixing {
void suspendPickingForFullscreen();
}

namespace Strokora::Game::Capabilities {

using namespace Events;

struct PaletteFillDragSnapshot {
    bool isActive = false;
    std::uint32_t packedRgb = 0;
    std::uint16_t normalizedX = 0;
    std::uint16_t normalizedY = 0;
};

class Palette {
public:
    virtual ~Palette() = default;
    virtual DrawModuleRef drawModule() = 0;
    virtual bool isGameTextInputFocused() = 0;
    virtual bool isQuickPaletteBridgeReady() const noexcept = 0;
    virtual bool isDropperBridgeReady() const noexcept = 0;
    virtual void tickQuickPalette(
        DrawModuleRef module,
        bool shouldToggle) = 0;
    virtual void resetQuickPalette() = 0;
    virtual bool isPaletteFillDragReady() const noexcept = 0;
    virtual bool setPaletteFillDragEnabled(bool isEnabled) = 0;
    virtual bool shouldSuppressPalettePrimaryDown() = 0;
    virtual bool tickPaletteFillDrag(
        DrawModuleRef module,
        bool isInputAllowed,
        PaletteFillDragSnapshot& snapshot) = 0;
    virtual bool tryPickDrawableColor(
        DrawModuleRef module,
        ColorPickFallback emptyFallback,
        std::uint32_t& packedRgb) = 0;
    virtual std::optional<bool> tryActivateOptimizedDropper(
        DrawModuleRef module,
        int tool,
        bool force,
        bool allowColorReset,
        bool allowComic) = 0;
    virtual bool tryApplyNativePick(
        DrawModuleRef module,
        ColorPickFallback emptyFallback,
        bool allowDrawablePick,
        bool allowEmptyFallback) = 0;
    virtual bool isPointerOverDrawableSurface(
        DrawModuleRef module) = 0;
    virtual void setRgbColor(
        DrawModuleRef module,
        std::uint32_t packedRgb) = 0;
};

}
