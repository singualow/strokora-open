#pragma once

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Strokora::Ui::Overlay {

struct FittedGameViewport {
    ImVec2 minimum{};
    ImVec2 size{};
};

inline FittedGameViewport fitGameViewport(
    ImVec2 displaySize,
    std::uint32_t logicalWidth,
    std::uint32_t logicalHeight) noexcept {
    FittedGameViewport viewport{{0.0f, 0.0f}, displaySize};
    if (logicalWidth == 0 || logicalHeight == 0)
        return viewport;

    const float scale = std::min(
        displaySize.x / static_cast<float>(logicalWidth),
        displaySize.y / static_cast<float>(logicalHeight));
    if (!std::isfinite(scale) || scale <= 0.0f)
        return viewport;

    viewport.size = {
        static_cast<float>(logicalWidth) * scale,
        static_cast<float>(logicalHeight) * scale};
    viewport.minimum = {
        (displaySize.x - viewport.size.x) * 0.5f,
        (displaySize.y - viewport.size.y) * 0.5f};
    return viewport;
}

}
