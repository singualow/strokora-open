#pragma once

#include <cstdint>

namespace Strokora::Game {

enum class OverlayKind : std::uint8_t { None, Immersive, Layers };

struct RenderFrame {
    bool isRightButtonDown = false;
    bool isGameMouseBlocked = false;
    bool isGameForeground = false;
    bool isCursorValid = false;
    int cursorX = 0;
    int cursorY = 0;
};

}
