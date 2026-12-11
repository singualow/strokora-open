#pragma once

#include <cstdint>
#include <string>

namespace Strokora::Game::Capabilities {

struct ImmersiveSnapshot {
    bool isAvailable = false;
    bool isHidden = false;
    bool isAnchorValid = false;
    bool hasTimer = false;
    std::uint16_t normalizedAnchorX = 0;
    std::uint16_t normalizedToggleTop = 0;
    std::uint16_t normalizedTimerTop = 0;
    std::uint16_t remainingSeconds = 0;
    std::uint32_t viewportWidth = 0;
    std::uint32_t viewportHeight = 0;
};

class Immersive {
public:
    virtual ~Immersive() = default;
    virtual bool isImmersiveModeBridgeReady() const noexcept = 0;
    virtual ImmersiveSnapshot tickImmersiveMode() = 0;
    virtual bool setImmersiveModeHidden(bool isHidden) = 0;
    virtual bool setImmersiveModeOptions(
        bool blockChat,
        bool keepDrawingTools) = 0;
    virtual void resetImmersiveMode() = 0;
    virtual bool isGameTextInputFocused() = 0;
};

struct ImmersiveOverlayModel {
    bool isVisible = false;
    bool isImmersive = false;
    bool isAnchorValid = false;
    bool hasTimer = false;
    std::uint16_t normalizedAnchorX = 0;
    std::uint16_t normalizedToggleTop = 0;
    std::uint16_t normalizedTimerTop = 0;
    std::uint16_t remainingSeconds = 0;
    std::uint32_t viewportWidth = 0;
    std::uint32_t viewportHeight = 0;
    std::string toggleShortcut;
};

class ImmersiveOverlay {
public:
    virtual ~ImmersiveOverlay() = default;
    virtual void publishImmersive(
        const ImmersiveOverlayModel& model) noexcept = 0;
    virtual bool consumeImmersiveToggleRequest() noexcept = 0;
    virtual void resetImmersive() noexcept = 0;
};

}
