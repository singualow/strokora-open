#include "interface/interface.h"
#include "interface/warning.h"
#include "interface/viewport.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string>

namespace Strokora::Ui::Overlay {

using namespace Strokora::Game::Capabilities;
namespace {

void drawEye(
    ImDrawList* drawList,
    const ImVec2& minimum,
    const ImVec2& maximum,
    bool isImmersive) {
    const ImVec2 center{
        (minimum.x + maximum.x) * 0.5f,
        (minimum.y + maximum.y) * 0.5f};
    const float width = maximum.x - minimum.x;
    const float height = maximum.y - minimum.y;
    const float halfWidth = width * 0.27f;
    const float halfHeight = height * 0.18f;
    const float stroke = std::max(1.5f, height * 0.045f);
    const ImU32 color = IM_COL32(58, 166, 215, 255);

    drawList->PathClear();
    drawList->PathLineTo({center.x - halfWidth, center.y});
    drawList->PathBezierCubicCurveTo(
        {center.x - halfWidth * 0.50f,
         center.y - halfHeight * 1.25f},
        {center.x + halfWidth * 0.50f,
         center.y - halfHeight * 1.25f},
        {center.x + halfWidth, center.y},
        12);
    drawList->PathBezierCubicCurveTo(
        {center.x + halfWidth * 0.50f,
         center.y + halfHeight * 1.25f},
        {center.x - halfWidth * 0.50f,
         center.y + halfHeight * 1.25f},
        {center.x - halfWidth, center.y},
        12);
    drawList->PathStroke(color, stroke, ImDrawFlags_Closed);
    drawList->AddCircleFilled(
        center,
        std::max(2.0f, height * 0.075f),
        color,
        18);

    if (!isImmersive) {
        drawList->AddLine(
            {center.x - halfWidth * 1.12f,
             center.y - halfHeight * 1.40f},
            {center.x + halfWidth * 1.12f,
             center.y + halfHeight * 1.40f},
            color,
            std::max(2.0f, height * 0.060f));
    }
}

std::string formatTimer(std::uint16_t seconds) {
    std::string text = std::to_string(seconds);
    for (std::ptrdiff_t index =
             static_cast<std::ptrdiff_t>(text.size()) - 3;
         index > 0;
         index -= 3) {
        text.insert(static_cast<std::size_t>(index), 1, ',');
    }
    return text;
}

void drawCompactTimer(
    float toolbarCenterX,
    float timerTop,
    std::uint16_t remainingSeconds) {
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    if (!drawList)
        return;

    const float edge = Strokora::Ui::Theme::dp(6.0f);
    const std::string text = formatTimer(remainingSeconds);
    constexpr float ConFontScale = 1.35f;
    const float fontSize = ImGui::GetFontSize() * ConFontScale;
    const ImVec2 measured = ImGui::CalcTextSize(text.c_str());
    const ImVec2 textSize{
        measured.x * ConFontScale,
        measured.y * ConFontScale};
    const ImVec2 position{
        std::max(
            edge,
            toolbarCenterX - textSize.x * 0.5f),
        std::max(edge, timerTop)};
    drawList->AddText(
        ImGui::GetFont(),
        fontSize,
        position,
        IM_COL32(65, 70, 72, 255),
        text.c_str());
}

}

void ImmersiveOverlayService::renderToggle(const std::string& reconnectNotice) noexcept {
    const auto frame = _port.snapshot();
    const auto& model = frame.model;
    const auto publishBounds = [&](bool active, float minX = 0, float minY = 0, float maxX = 0, float maxY = 0) {
        const ImVec2 display = ImGui::GetCurrentContext() ? ImGui::GetIO().DisplaySize : ImVec2{};
        _port.publishBounds({frame.layoutRevision, frame.generation, minX, minY, maxX, maxY,
            display.x, display.y, Theme::dpiScale(), active});
    };
    if (ImGui::GetCurrentContext()) {
        const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (_observedGeneration != frame.generation || !model.isVisible || !model.isAnchorValid || !frame.inputAvailable) {
            auto* activeWindow = GImGui->ActiveIdWindow;
            if (activeWindow && activeWindow->RootWindow &&
                std::strcmp(activeWindow->RootWindow->Name, "###ImmersiveModeToggle") == 0)
                ImGui::ClearActiveID();
            _pressedGeneration.reset();
            _suppressUntilRelease = down;
        }
        if (!down) _suppressUntilRelease = false;
    }
    _observedGeneration = frame.generation;
    if (ImGui::GetCurrentContext() != nullptr) {
        const std::string& text = reconnectNotice;
        const double now = ImGui::GetTime();
        if (text != _previousNotice) {
            _previousNotice = text;
            _noticeVisibleUntil = text.empty() ? 0.0 :
                now + DrawWarning::ConReconnectNoticeDurationSeconds;
        }
        if (!text.empty() && now < _noticeVisibleUntil) {
            DrawWarning::renderCentered(text,
                DrawWarning::opacity(now, _noticeVisibleUntil,
                    DrawWarning::ConReconnectNoticeDurationSeconds));
        }
    }
    if (ImGui::GetCurrentContext() == nullptr ||
        !model.isVisible ||
        !model.isAnchorValid) {
        publishBounds(false);
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    if (!std::isfinite(io.DisplaySize.x) ||
        !std::isfinite(io.DisplaySize.y) ||
        io.DisplaySize.x <= 0.0f ||
        io.DisplaySize.y <= 0.0f) {
        publishBounds(false);
        return;
    }

    constexpr float ConCoordinateMaximum =
        static_cast<float>(std::numeric_limits<std::uint16_t>::max());
    const FittedGameViewport viewport = fitGameViewport(
        io.DisplaySize,
        model.viewportWidth,
        model.viewportHeight);
    const float buttonSize = Strokora::Ui::Theme::dp(28.0f);
    const float toolbarCenterX =
        viewport.minimum.x + viewport.size.x *
        model.normalizedAnchorX /
        ConCoordinateMaximum;
    ImVec2 position{
        toolbarCenterX - buttonSize * 0.5f,
        viewport.minimum.y + viewport.size.y *
            model.normalizedToggleTop /
            ConCoordinateMaximum};
    position.x = std::clamp(
        position.x,
        viewport.minimum.x,
        std::max(
            viewport.minimum.x,
            viewport.minimum.x + viewport.size.x - buttonSize));
    position.y = std::clamp(
        position.y,
        viewport.minimum.y,
        std::max(
            viewport.minimum.y,
            viewport.minimum.y + viewport.size.y - buttonSize));

    ImGui::SetNextWindowPos(position, ImGuiCond_Always);
    ImGui::SetNextWindowSize(
        {buttonSize, buttonSize}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoNav;
    ImGui::Begin("###ImmersiveModeToggle", nullptr, flags);
    ImGui::SetCursorScreenPos(position);
    ImGui::BeginDisabled(!frame.inputAvailable || _suppressUntilRelease);
    const bool isPressed = ImGui::InvisibleButton(
        "##immersive_mode_toggle",
        {buttonSize, buttonSize});
    if (ImGui::IsItemActivated()) _pressedGeneration = frame.generation;
    const bool isHovered = ImGui::IsItemHovered();
    const ImVec2 minimum = ImGui::GetItemRectMin();
    const ImVec2 maximum = ImGui::GetItemRectMax();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = Strokora::Ui::Theme::dp(4.0f);
    drawList->AddRectFilled(
        minimum,
        maximum,
        isHovered
            ? IM_COL32(215, 244, 255, 245)
            : IM_COL32(223, 246, 255, 225),
        rounding);
    drawList->AddRect(
        minimum,
        maximum,
        IM_COL32(117, 205, 237, 210),
        rounding,
        std::max(1.0f, Strokora::Ui::Theme::dp(1.0f)));
    const bool isImmersive =
        model.isImmersive;
    drawEye(drawList, minimum, maximum, isImmersive);
    if (isHovered) {
        const std::string& shortcut = model.toggleShortcut;
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(
            isImmersive ? "退出沉浸模式（按" : "进入沉浸模式（按");
        ImGui::SameLine(0.0f, Strokora::Ui::Theme::dp(4.0f));
        ImGui::PushStyleColor(
            ImGuiCol_Text, Strokora::Ui::Theme::palette().shortcutText);
        ImGui::PushFont(Strokora::Ui::Theme::shortcutFont());
        ImGui::TextUnformatted(shortcut.c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::TextUnformatted("）");
        ImGui::EndTooltip();
    }
    if (isPressed && _pressedGeneration == frame.generation)
        _port.requestToggle({frame.generation, frame.layoutRevision});
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) _pressedGeneration.reset();
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (isImmersive &&
        model.hasTimer) {
        drawCompactTimer(
            toolbarCenterX,
            viewport.minimum.y + viewport.size.y *
                model.normalizedTimerTop /
                ConCoordinateMaximum,
            model.remainingSeconds);
    }

    publishBounds(
        true,
        minimum.x,
        minimum.y,
        maximum.x,
        maximum.y);
}

}
