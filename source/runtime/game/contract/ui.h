#pragma once

#include "runtime/contract/lifecycle.h"

namespace Strokora::Game::Capabilities {

enum class RightClickReservation : std::uint8_t {
    ColorPicker = 0,
};

class Ui {
public:
    virtual ~Ui() = default;
    virtual bool isRightButtonDown() const noexcept = 0;
    virtual bool isGameMouseBlocked() const noexcept = 0;
    virtual bool tryGetCursorClientPosition(int& x, int& y) const noexcept = 0;
    virtual void requestMainThreadTick() = 0;
    virtual void renderDragSwatch(
        std::uint32_t packedRgb,
        std::uint16_t x,
        std::uint16_t y) = 0;
    virtual void reserveRightClick(
        RightClickReservation owner,
        bool isReserved) noexcept = 0;
    virtual void suppressNextRightClickToggle() noexcept = 0;
    virtual Core::Result setMousePassthrough(bool isEnabled) = 0;
};

}
