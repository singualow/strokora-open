#pragma once

#include "interface/interface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

namespace Strokora::Ui::PanelWidgets {

inline void integerSlider(const char* id, const char* title,
    int value, int minimum, int maximum,
    bool isEditable, const char* error, const std::function<void(int)>& changed,
    float lengthPixelsPerUnit = -1.0f) {
    Strokora::Ui::Theme::beginCard(
        id,
        {0, 0},
        0,
        {
            Strokora::Ui::Theme::ConSpacingLarge,
            Strokora::Ui::Theme::ConFeatureCardPaddingY,
        });
    {
        Theme::FontScope bodyFont(Theme::ConTextBody);
        const ImVec2 contentStart = ImGui::GetCursorScreenPos();
        const bool showLength = lengthPixelsPerUnit >= 0;
        const bool hasLength = std::isfinite(lengthPixelsPerUnit) && lengthPixelsPerUnit > 0;
        const float contentHeight = std::max(ImGui::GetFrameHeight(),
            ImGui::GetFontSize() * (showLength ? 2.0f : 1.0f));
        ImGui::SetCursorScreenPos({contentStart.x,
            contentStart.y + (contentHeight - ImGui::GetFontSize()) * 0.5f});
        ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().onSurface);
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();

        value = std::clamp(value, minimum, maximum);
        const float controlWidth = Strokora::Ui::Theme::dp(300.0f);
        const float valueWidth = Strokora::Ui::Theme::dp(72.0f);
        const float controlGap = Strokora::Ui::Theme::dp(16.0f);
        const float sliderWidth =
            controlWidth - valueWidth - controlGap;
        const float cardRight = ImGui::GetWindowPos().x +
            ImGui::GetWindowContentRegionMax().x;
        const float framebufferScale = ImGui::GetIO().DisplayFramebufferScale.x > 0 ?
            ImGui::GetIO().DisplayFramebufferScale.x : 1.0f;
        const float previewWidth = showLength ? std::max(Theme::dp(88.0f),
            (hasLength ? maximum * lengthPixelsPerUnit / framebufferScale : 0) + Theme::dp(24.0f)) : 0;
        const float previewGap = showLength ? Theme::dp(16.0f) : 0;
        const bool stacked = showLength && cardRight - contentStart.x <
            ImGui::CalcTextSize(title).x + Theme::dp(24.0f) + controlWidth + previewGap + previewWidth;
        const float contentRight = cardRight - (stacked ? 0 : previewWidth + previewGap);
        const ImVec2 sliderPosition{
            contentRight - controlWidth,
            contentStart.y +
                (contentHeight - ImGui::GetFrameHeight()) * 0.5f,
        };
        ImGui::SetCursorScreenPos(sliderPosition);
        ImGui::SetNextItemWidth(sliderWidth);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(
            ImGuiCol_FrameBgHovered, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(
            ImGuiCol_FrameBgActive, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(
            ImGuiCol_SliderGrabActive, ImVec4{0, 0, 0, 0});
        if (!isEditable)
            ImGui::BeginDisabled();
        const bool isValueChanged = ImGui::SliderInt(
            id,
            &value,
            minimum,
            maximum,
            "",
            ImGuiSliderFlags_AlwaysClamp |
                ImGuiSliderFlags_NoInput);
        const bool isSliderHovered = ImGui::IsItemHovered();
        const bool isSliderActive = ImGui::IsItemActive();
        if (!isEditable) {
            if (isSliderHovered) {
                ImGui::SetTooltip(
                    "%s",
                    error);
            }
            ImGui::EndDisabled();
        }
        ImGui::PopStyleColor(5);
        if (isValueChanged && isEditable) {
            changed(value);
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float trackInset = Strokora::Ui::Theme::dp(8.0f);
        const float trackHeight = Strokora::Ui::Theme::dp(4.0f);
        const float trackStart = sliderPosition.x + trackInset;
        const float trackEnd =
            sliderPosition.x + sliderWidth - trackInset;
        const float trackY =
            sliderPosition.y + ImGui::GetFrameHeight() * 0.5f;
        const float progress = static_cast<float>(
            value - minimum) /
            static_cast<float>(
                std::max(1, maximum - minimum));
        const float handleX =
            trackStart + (trackEnd - trackStart) * progress;
        const ImU32 inactiveColor = ImGui::ColorConvertFloat4ToU32(
            Strokora::Ui::Theme::palette().outlineVariant);
        const ImU32 activeColor = ImGui::ColorConvertFloat4ToU32(
            !isEditable
                ? Strokora::Ui::Theme::palette().onSurfaceMuted
                : isSliderHovered || isSliderActive
                    ? Strokora::Ui::Theme::palette().primaryHover
                    : Strokora::Ui::Theme::palette().primary);
        drawList->AddRectFilled(
            {trackStart, trackY - trackHeight * 0.5f},
            {trackEnd, trackY + trackHeight * 0.5f},
            inactiveColor,
            trackHeight * 0.5f);
        drawList->AddRectFilled(
            {trackStart, trackY - trackHeight * 0.5f},
            {handleX, trackY + trackHeight * 0.5f},
            activeColor,
            trackHeight * 0.5f);
        drawList->AddCircleFilled(
            {handleX, trackY},
            Strokora::Ui::Theme::dp(
                isSliderActive ? 8.0f : 7.0f),
            activeColor);

        const float valueHeight = Strokora::Ui::Theme::dp(34.0f);
        const ImVec2 valueMinimum{
            contentRight - valueWidth,
            contentStart.y + (contentHeight - valueHeight) * 0.5f,
        };
        const ImVec2 valueMaximum{
            contentRight,
            valueMinimum.y + valueHeight,
        };
        if (!showLength)
            drawList->AddRectFilled(
                valueMinimum,
                valueMaximum,
                ImGui::ColorConvertFloat4ToU32(
                    Strokora::Ui::Theme::palette().surfaceContainerLow),
                Strokora::Ui::Theme::dp(
                    Strokora::Ui::Theme::ConRadiusMedium));
        const std::string valueText = std::to_string(value);
        const ImVec2 valueTextSize = ImGui::CalcTextSize(valueText.c_str());
        drawList->AddText(
            {
                valueMinimum.x +
                    (valueWidth - valueTextSize.x) * 0.5f,
                valueMinimum.y +
                    (valueHeight - valueTextSize.y) * 0.5f,
            },
            ImGui::ColorConvertFloat4ToU32(
                isEditable
                    ? Strokora::Ui::Theme::palette().onSurface
                    : Strokora::Ui::Theme::palette().onSurfaceMuted),
            valueText.c_str());
        if (showLength) {
            const float top = contentStart.y + (stacked ? contentHeight + Theme::dp(10) : 0);
            const float left = cardRight - previewWidth;
            const float center = left + previewWidth * 0.5f;
            if (hasLength) {
                drawList->AddLine({left, top}, {left, top + contentHeight},
                    ImGui::GetColorU32(Theme::palette().outlineVariant), Theme::dp(1));
                const float length = value * lengthPixelsPerUnit / framebufferScale;
                const float lineY = top + contentHeight * 0.25f;
                if (length > 0)
                    drawList->AddLine({center - length * 0.5f, lineY}, {center + length * 0.5f, lineY},
                        activeColor, Theme::dp(2));
                char pixels[32];
                std::snprintf(pixels, sizeof(pixels), "%.1f px", value * lengthPixelsPerUnit);
                const ImVec2 sizePixels = ImGui::CalcTextSize(pixels);
                drawList->AddText({center - sizePixels.x * 0.5f, top + contentHeight * 0.5f},
                    ImGui::GetColorU32(Theme::palette().onSurfaceMuted), pixels);
            } else {
                helpIcon({{"在有画布的界面会显示具体长度", Theme::palette().onSurfaceMuted}},
                    {center - Theme::dp(11), top + (contentHeight - Theme::dp(22)) * 0.5f}, id);
            }
        }
        ImGui::SetCursorScreenPos({
            contentStart.x,
            contentStart.y + contentHeight * (stacked ? 2 : 1) + (stacked ? Theme::dp(10) : 0),
        });
        ImGui::Dummy({0.0f, 0.0f});
    }
    Strokora::Ui::Theme::endCard(
        Strokora::Ui::Theme::ConControlGap);
}

}
