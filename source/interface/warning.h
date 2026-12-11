#pragma once

#include "imgui.h"
#include "interface/palette.h"

#include <algorithm>
#include <cfloat>
#include <string_view>

namespace Strokora::Ui::Overlay::DrawWarning {

inline constexpr double ConHiddenLayerDrawWarningDurationSeconds = 3.0;
inline constexpr double ConReconnectNoticeDurationSeconds = 3.0;
inline constexpr double ConFadeSeconds = 0.2;
inline constexpr float ConFontScale = 1.30f;

constexpr float opacity(
    double currentTime,
    double visibleUntil,
    double durationSeconds) noexcept {
    const double remaining = visibleUntil - currentTime;
    const double elapsed = durationSeconds - remaining;
    const double linearOpacity = std::clamp(
        std::min(elapsed / ConFadeSeconds, remaining / ConFadeSeconds),
        0.0,
        1.0);
    return static_cast<float>(
        linearOpacity * linearOpacity * (3.0 - 2.0 * linearOpacity));
}

inline void renderCentered(std::string_view text, float alpha) {
    if (text.empty() || alpha <= 0.0f)
        return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImFont* font = ImGui::GetFont();
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    if (!viewport || !font || !drawList)
        return;

    const float fontSize = ImGui::GetFontSize() * ConFontScale;
    const ImVec2 textSize = font->CalcTextSizeA(
        fontSize,
        FLT_MAX,
        0.0f,
        text.data(), text.data() + text.size());
    const ImVec2 position{
        viewport->Pos.x + (viewport->Size.x - textSize.x) * 0.5f,
        viewport->Pos.y + (viewport->Size.y - textSize.y) * 0.5f};
    ImVec4 warning = {0.82f, 0.20f, 0.16f, 1};
    warning.w *= alpha;
    const ImU32 textColor = ImGui::ColorConvertFloat4ToU32(warning);
    drawList->AddText(
        font,
        fontSize,
        position,
        textColor,
        text.data(), text.data() + text.size());
}

}
