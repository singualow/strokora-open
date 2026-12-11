#pragma once

#include "modules/native_layers/contract/model.h"
#include "interface/composite.h"
#include "interface/viewport.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace Strokora::Ui::Overlay::LayerHint {

inline constexpr float ConSelectedFillOpacity = 0.48f;
inline constexpr float ConSelectedBadgeScale = 1.10f;

struct Layout {
    ImVec2 center{};
    float badgeDiameter = 0.0f;
    float badgePitch = 0.0f;
    float badgeCenterY = 0.0f;
    float numberFontSize = 0.0f;
    std::size_t badgeCount = 0;

    ImVec2 badgeCenter(std::size_t index) const noexcept {
        return {
            center.x +
                (static_cast<float>(index) -
                 (static_cast<float>(badgeCount) - 1.0f) * 0.5f) *
                    badgePitch,
            badgeCenterY};
    }
};

inline Layout makeLayout(
    ImVec2 displaySize,
    ImVec2 desiredCenter,
    float rowHeight,
    float fontSize,
    std::size_t badgeCount) noexcept {
    Layout layout;
    layout.badgeCount = badgeCount;
    layout.badgeDiameter = rowHeight * 0.92f;
    layout.badgePitch = layout.badgeDiameter * 1.25f;
    layout.numberFontSize = fontSize * 1.08f;
    const float margin = std::max(12.0f, fontSize * 0.75f);
    float rowWidth = badgeCount == 0 ? 0.0f :
        layout.badgeDiameter +
            static_cast<float>(badgeCount - 1) * layout.badgePitch;
    const float availableWidth = std::max(1.0f, displaySize.x - margin * 2.0f);
    if (rowWidth > availableWidth) {
        const float scale = availableWidth / rowWidth;
        layout.badgeDiameter *= scale;
        layout.badgePitch *= scale;
        layout.numberFontSize *= scale;
        rowWidth = availableWidth;
    }
    const float halfWidth = rowWidth * 0.5f;
    const float halfHeight = rowHeight * 0.5f;
    const float badgeGap = rowHeight * 0.45f - fontSize;
    const float aboveCenter = halfHeight + (badgeCount == 0 ? 0.0f :
        badgeGap + layout.badgeDiameter);
    const auto clampCenter = [margin](float desired, float extent,
                                      float before, float after) {
        const float minimum = margin + before;
        const float maximum = extent - margin - after;
        return minimum <= maximum ? std::clamp(desired, minimum, maximum) :
            (extent + before - after) * 0.5f;
    };
    layout.center = {
        clampCenter(desiredCenter.x, displaySize.x, halfWidth, halfWidth),
        clampCenter(desiredCenter.y, displaySize.y, aboveCenter, halfHeight)};
    layout.badgeCenterY = layout.center.y - halfHeight - badgeGap -
        layout.badgeDiameter * 0.5f;
    return layout;
}

inline std::string_view numberLabel(std::string_view layerName) noexcept {
    const std::size_t lastNonDigit = layerName.find_last_not_of("0123456789");
    return layerName.substr(lastNonDigit == std::string_view::npos ? 0 :
        lastNonDigit + 1);
}

inline ImVec2 numberPosition(
    ImFont* font, float fontSize, ImVec2 center, std::string_view text) {
    ImFontBaked* baked = font->GetFontBaked(fontSize);
    ImVec2 minimum{FLT_MAX, FLT_MAX};
    ImVec2 maximum{-FLT_MAX, -FLT_MAX};
    float advance = 0.0f;
    for (const unsigned char character : text) {
        const ImFontGlyph* glyph = baked->FindGlyph(character);
        if (!glyph)
            continue;
        minimum.x = std::min(minimum.x, advance + glyph->X0);
        minimum.y = std::min(minimum.y, glyph->Y0);
        maximum.x = std::max(maximum.x, advance + glyph->X1);
        maximum.y = std::max(maximum.y, glyph->Y1);
        advance += glyph->AdvanceX;
    }
    return {center.x - (minimum.x + maximum.x) * 0.5f,
            center.y - (minimum.y + maximum.y) * 0.5f};
}

inline Layout render(
    const Game::Capabilities::LayerSelectorModel& model,
    ImVec4 selectedColor) {
    const ImGuiIO& io = ImGui::GetIO();
    if (model.isVisible || !model.isDrawingAvailable ||
        !model.isShowExpandHint || !model.isExpandHintAnchorValid || model.isExpandHintTopLeft ||
        !std::isfinite(io.DisplaySize.x) || !std::isfinite(io.DisplaySize.y) ||
        io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
        return {};
    }

    const float fontSize = ImGui::GetFontSize();
    ImFont* font = ImGui::GetFont();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float paddingY = std::max(5.0f, style.FramePadding.y);
    constexpr float ConCoordinateMaximum =
        static_cast<float>(std::numeric_limits<std::uint16_t>::max());
    const std::size_t badgeCount = model.layers.size();
    const float rowHeight = fontSize + paddingY * 2.0f;
    const auto& anchor = model.expandHintAnchor;
    const FittedGameViewport viewport = fitGameViewport(
        io.DisplaySize, anchor.viewportWidth, anchor.viewportHeight);
    const float anchorX = viewport.size.x * anchor.centerX / ConCoordinateMaximum;
    const float anchorY = viewport.size.y * anchor.centerY / ConCoordinateMaximum;
    const float stroke = std::max(1.0f, fontSize / 16.0f);
    Layout layout = makeLayout(viewport.size,
        {anchorX, anchorY},
        rowHeight, fontSize, badgeCount);
    if (anchor.isBadgeCenter && badgeCount != 0) {
        layout = makeLayout(viewport.size,
            {anchorX, anchorY + layout.center.y - layout.badgeCenterY},
            rowHeight, fontSize, badgeCount);
    } else if (anchor.isBadgeTopLeft && badgeCount != 0) {
        const bool hasSelected = std::any_of(model.layers.begin(), model.layers.end(),
            [&](const auto& layer) { return layer.id == model.selectedLayerId; });
        const float plainRadius = layout.badgeDiameter * 0.5f;
        const float selectedRadius = (plainRadius + stroke * 0.25f) * ConSelectedBadgeScale;
        const float firstRadius = model.layers.back().id == model.selectedLayerId ? selectedRadius : plainRadius;
        const float topRadius = hasSelected ? selectedRadius : plainRadius;
        layout = makeLayout(viewport.size,
            {anchorX + static_cast<float>(badgeCount - 1) * layout.badgePitch * 0.5f + firstRadius,
             anchorY + topRadius + rowHeight * 0.95f - fontSize + plainRadius},
            rowHeight, fontSize, badgeCount);
    }
    layout.center.x += viewport.minimum.x;
    layout.center.y += viewport.minimum.y;
    layout.badgeCenterY += viewport.minimum.y;
    const ImU32 textColor = IM_COL32(0, 0, 0, 255);
    ImVec4 selectedBadgeColor = selectedColor;
    selectedBadgeColor.w *= ConSelectedFillOpacity;
    const ImU32 selectedBadgeColorU32 =
        ImGui::ColorConvertFloat4ToU32(selectedBadgeColor);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    if (layout.badgeCount != 0) {
        const float padding = stroke * 2;
        const float radius = (layout.badgeDiameter * 0.5f + stroke * 0.25f) *
            ConSelectedBadgeScale;
        const ImVec2 first = layout.badgeCenter(0), last = layout.badgeCenter(layout.badgeCount - 1);
        Composite::beginAdaptiveInk(*drawList,
            {first.x - radius - padding, first.y - radius - padding},
            {last.x + radius + padding, last.y + radius + padding});
    }

    const auto drawNumber = [&](std::size_t index, bool isSelected, ImU32 color) {
        const std::size_t layerIndex = model.layers.size() - 1 - index;
        const std::string_view label = numberLabel(model.layers[layerIndex].name);
        const std::string text = label.empty() ? std::to_string(layerIndex + 1) :
            std::string(label);
        const float badgeScale = isSelected ? ConSelectedBadgeScale : 1.0f;
        const float size = layout.numberFontSize * badgeScale *
            (isSelected && text.size() > 1 ? 0.85f : 1.0f);
        const ImVec2 position = numberPosition(font, size, layout.badgeCenter(index), text);
        const float offset = stroke * badgeScale * (isSelected ? 0.35f : 0.12f);
        for (const ImVec2 delta : {ImVec2{-offset, 0}, ImVec2{offset, 0},
                ImVec2{0, -offset}, ImVec2{0, offset}})
            drawList->AddText(font, size,
                {position.x + delta.x, position.y + delta.y}, color, text.c_str());
        drawList->AddText(font, size, position, color, text.c_str());
    };
    std::size_t selectedIndex = layout.badgeCount;
    for (std::size_t index = 0; index < layout.badgeCount; ++index) {
        const std::size_t layerIndex = model.layers.size() - 1 - index;
        const auto& layer = model.layers[layerIndex];
        const ImVec2 center = layout.badgeCenter(index);
        const bool isSelected = layer.id == model.selectedLayerId;
        const ImU32 color = isSelected ?
            selectedBadgeColorU32 : textColor;
        const float badgeScale = isSelected ? ConSelectedBadgeScale : 1.0f;
        const float radius = (layout.badgeDiameter * 0.5f +
            (isSelected ? stroke * 0.25f : 0.0f)) * badgeScale;
        drawList->AddCircle(center, radius,
            color, 64, stroke * badgeScale * (isSelected ? 2.0f : 1.5f));
        if (isSelected) {
            drawList->AddCircleFilled(center, layout.badgeDiameter * 0.34f * badgeScale,
                selectedBadgeColorU32, 96);
            selectedIndex = index;
        } else {
            drawNumber(index, false, color);
        }
    }
    if (selectedIndex != layout.badgeCount) {
        const auto linear = [](float c) {
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        };
        const float luminance = linear(selectedColor.x) * 0.2126f +
            linear(selectedColor.y) * 0.7152f + linear(selectedColor.z) * 0.0722f;
        Composite::contrastAdaptiveInk(*drawList, selectedColor);
        drawNumber(selectedIndex, true,
            luminance > 0.179f ? IM_COL32_BLACK : IM_COL32_WHITE);
    }
    if (layout.badgeCount != 0) Composite::endAdaptiveInk(*drawList);
    return layout;
}

}
