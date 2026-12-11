#include "interface/interface.h"
#include "interface/warning.h"
#include "interface/hint.h"
#include "modules/native_layers/contract/pen.h"
#include "interface/brand.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <d3d11.h>
#include <dxgi.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace Strokora::Ui::Overlay {

using namespace Strokora::Game::Capabilities;
namespace {

constexpr char ConLayerDragPayload[] = "STROKORA_VIRTUAL_LAYER";
constexpr ImGuiDragDropFlags ConLayerDragFlags = ImGuiDragDropFlags_SourceNoPreviewTooltip |
    ImGuiDragDropFlags_SourceNoDisableHover | ImGuiDragDropFlags_PayloadAutoExpire;
constexpr char ConLayerSelectorWindow[] = "##StrokoraVirtualLayers";
constexpr char ConLayerSelectorTitle[] = "图层控制台";
constexpr char ConHiddenLayerDrawWarning[] =
    "无法在已隐藏的图层上绘画";
constexpr float ConMinimumNativeSelectorWidth = 280.0f;
constexpr float ConDefaultVirtualSelectorWidth = 240.0f;
constexpr float ConDefaultNativeSelectorHeightRatio = 16839.0f / 65535.0f;
constexpr float ConDefaultVirtualSelectorHeightRatio = 27898.0f / 65535.0f;
constexpr float ConSelectorContentScale = 0.90f;
constexpr float ConMinimumLayerControlSize = 24.0f;
constexpr float ConMinimumLayerRowSpacing = 8.0f;
constexpr float ConSelectorHeaderTopSpacing = 3.0f;
constexpr float ConSelectorHeaderBottomSpacing = 5.0f;
constexpr float ConSelectorSectionSpacing = 5.0f;
constexpr float ConSelectorResizeGripSize = 18.0f;
constexpr float ConSelectorResizeGripInset = 6.0f;
constexpr float ConSelectorResizeGripVisualInset = 8.0f;
constexpr float ConSelectorResizeGripLineThickness = 2.0f;

constexpr ImGuiWindowFlags layerSelectorWindowFlags(
    bool isAllowMouseWindowManipulation) noexcept {
    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoResize;
    if (!isAllowMouseWindowManipulation) {
        flags |= ImGuiWindowFlags_NoMove;
    }
    return flags;
}


static_assert(
    (layerSelectorWindowFlags(true) &
     ImGuiWindowFlags_NoMove) == 0);
static_assert(
    (layerSelectorWindowFlags(true) &
     ImGuiWindowFlags_NoResize) != 0);
static_assert(
    (layerSelectorWindowFlags(false) & ImGuiWindowFlags_NoMove) != 0);
static_assert(
    (layerSelectorWindowFlags(false) & ImGuiWindowFlags_NoResize) != 0);

static_assert(
    DrawWarning::ConFadeSeconds * 2.0 <=
    DrawWarning::ConHiddenLayerDrawWarningDurationSeconds);
static_assert(DrawWarning::opacity(0.0, 3.0, 3.0) == 0.0f);
static_assert(DrawWarning::opacity(1.5, 3.0, 3.0) == 1.0f);
static_assert(DrawWarning::opacity(3.0, 3.0, 3.0) == 0.0f);

bool isLayerSelectorWindow(const ImGuiWindow* window) noexcept {
    return window &&
           window->RootWindow &&
           std::strcmp(
               window->RootWindow->Name,
               ConLayerSelectorWindow) == 0;
}

void cancelLayerSelectorImGuiInteraction() noexcept {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context)
        return;

    const bool hasMovingWindowOwnership =
        isLayerSelectorWindow(context->MovingWindow);
    const bool hasActiveItemOwnership =
        isLayerSelectorWindow(context->ActiveIdWindow);

    if (context->DragDropActive && context->DragDropPayload.IsDataType(ConLayerDragPayload))
        ImGui::ClearDragDrop();
    if (hasMovingWindowOwnership)
        ImGui::StopMouseMovingWindow();
    if (hasActiveItemOwnership)
        ImGui::ClearActiveID();
}

struct IconItemState {
    bool isPressed = false;
    bool isHovered = false;
    ImVec2 minimum{};
    ImVec2 maximum{};
};

IconItemState beginIconItem(
    const char* id,
    const ImVec2& size) {
    IconItemState state;
    state.isPressed = ImGui::InvisibleButton(id, size);
    state.isHovered = ImGui::IsItemHovered();
    state.minimum = ImGui::GetItemRectMin();
    state.maximum = ImGui::GetItemRectMax();
    return state;
}

void drawEyeIcon(
    const IconItemState& item,
    bool isVisible, ImDrawList* drawList = nullptr) {
    if (!drawList) drawList = ImGui::GetWindowDrawList();
    const ImVec2 center{
        (item.minimum.x + item.maximum.x) * 0.5f,
        (item.minimum.y + item.maximum.y) * 0.5f};
    const float width = item.maximum.x - item.minimum.x;
    const float height = item.maximum.y - item.minimum.y;
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
    const float halfWidth = width * 0.32f;
    const float halfHeight = height * 0.23f;

    drawList->PathClear();
    drawList->PathLineTo(
        {center.x - halfWidth, center.y});
    drawList->PathBezierCubicCurveTo(
        {center.x - halfWidth * 0.48f,
         center.y - halfHeight * 1.22f},
        {center.x + halfWidth * 0.48f,
         center.y - halfHeight * 1.22f},
        {center.x + halfWidth, center.y},
        12);
    drawList->PathBezierCubicCurveTo(
        {center.x + halfWidth * 0.48f,
         center.y + halfHeight * 1.22f},
        {center.x - halfWidth * 0.48f,
         center.y + halfHeight * 1.22f},
        {center.x - halfWidth, center.y},
        12);
    drawList->PathFillConvex(color);
    drawList->AddCircleFilled(
        center,
        std::max(2.0f, height * 0.14f),
        ImGui::GetColorU32(IM_COL32(255, 255, 255, 255)),
        18);
    if (!isVisible) {
        drawList->AddLine(
            {center.x - halfWidth * 1.12f,
             center.y - halfHeight * 1.25f},
            {center.x + halfWidth * 1.12f,
             center.y + halfHeight * 1.25f},
            color,
            std::max(2.0f, height * 0.10f));
    }
}

void drawAlphaLockIcon(
    const IconItemState& item,
    bool isLocked,
    ImDrawList* drawList = nullptr) {
    if (!drawList)
        drawList = ImGui::GetWindowDrawList();

    const ImVec2 center{
        (item.minimum.x + item.maximum.x) * 0.5f,
        (item.minimum.y + item.maximum.y) * 0.5f};
    const float width = item.maximum.x - item.minimum.x;
    const float height = item.maximum.y - item.minimum.y;
    const float bodyWidth =
        std::min(width * 0.42f, height * 0.46f);
    const float bodyHeight = height * 0.34f;
    const float shackleRadius = bodyWidth * 0.30f;
    const float stroke = std::max(1.5f, height * 0.055f);
    const float bodyTop =
        center.y - (bodyHeight - shackleRadius) * 0.5f;
    const float left = center.x - bodyWidth * 0.5f;
    const float right = center.x + bodyWidth * 0.5f;
    const float bottom = bodyTop + bodyHeight;
    const ImU32 color = isLocked
        ? ImGui::GetColorU32(IM_COL32(224, 46, 40, 255))
        : ImGui::GetColorU32(ImGuiCol_Text);

    if (isLocked) {
        drawList->AddRectFilled(
            {left, bodyTop},
            {right, bottom},
            ImGui::GetColorU32(IM_COL32(224, 46, 40, 38)),
            std::max(1.0f, height * 0.04f));
    }
    drawList->AddRect(
        {left, bodyTop},
        {right, bottom},
        color,
        std::max(1.0f, height * 0.04f),
        stroke);
    drawList->AddCircleFilled(
        {center.x, bodyTop + bodyHeight * 0.48f},
        std::max(1.2f, height * 0.055f),
        color,
        12);

    const float shackleCenterY = bodyTop;
    drawList->PathClear();
    if (isLocked) {
        drawList->PathArcTo(
            {center.x, shackleCenterY},
            shackleRadius,
            3.14159265f,
            6.28318531f,
            12);
        drawList->PathLineTo(
            {center.x + shackleRadius, bodyTop});
    } else {
        drawList->PathArcTo(
            {center.x + shackleRadius * 0.22f,
             shackleCenterY},
            shackleRadius,
            3.14159265f,
            5.55f,
            10);
        drawList->PathLineTo(
            {center.x + shackleRadius * 1.16f,
             bodyTop - height * 0.12f});
    }
    drawList->PathStroke(color, stroke);
    drawList->AddLine(
        {center.x - shackleRadius, shackleCenterY},
        {center.x - shackleRadius, bodyTop},
        color,
        stroke);
}

void drawTrashIcon(
    const IconItemState& item,
    bool isArmed, ImDrawList* drawList = nullptr) {
    if (!drawList) drawList = ImGui::GetWindowDrawList();

    const ImVec2 center{
        (item.minimum.x + item.maximum.x) * 0.5f,
        (item.minimum.y + item.maximum.y) * 0.5f};
    const float width = item.maximum.x - item.minimum.x;
    const float height = item.maximum.y - item.minimum.y;
    const float iconWidth =
        std::min(width * 0.30f, height * 0.34f);
    const float iconHeight = height * 0.44f;
    const float top = center.y - iconHeight * 0.43f;
    const float bottom = center.y + iconHeight * 0.50f;
    const float left = center.x - iconWidth * 0.5f;
    const float right = center.x + iconWidth * 0.5f;
    const float stroke = std::max(1.5f, height * 0.055f);
    const ImU32 color = ImGui::GetColorU32(isArmed ? IM_COL32(224, 46, 40, 255) : IM_COL32(24, 30, 32, 255));

    drawList->AddLine(
        {left - iconWidth * 0.14f, top},
        {right + iconWidth * 0.14f, top},
        color,
        stroke);
    drawList->AddLine(
        {center.x - iconWidth * 0.18f,
         top - iconHeight * 0.18f},
        {center.x + iconWidth * 0.18f,
         top - iconHeight * 0.18f},
        color,
        stroke);
    drawList->AddLine(
        {center.x - iconWidth * 0.18f,
         top - iconHeight * 0.18f},
        {center.x - iconWidth * 0.18f, top},
        color,
        stroke);
    drawList->AddLine(
        {center.x + iconWidth * 0.18f,
         top - iconHeight * 0.18f},
        {center.x + iconWidth * 0.18f, top},
        color,
        stroke);

    const ImVec2 body[] = {
        {left, top + iconHeight * 0.16f},
        {left + iconWidth * 0.08f, bottom},
        {right - iconWidth * 0.08f, bottom},
        {right, top + iconHeight * 0.16f},
    };
    drawList->AddPolyline(
        body,
        4,
        color,
        stroke,
        ImDrawFlags_Closed);
    for (const float offset : {-0.20f, 0.20f}) {
        drawList->AddLine(
            {center.x + iconWidth * offset,
             top + iconHeight * 0.30f},
            {center.x + iconWidth * offset,
             bottom - iconHeight * 0.15f},
            color,
            stroke);
    }
}

void drawGearIcon(
    const IconItemState& item,
    bool isActive,
    ImDrawList* drawList = nullptr) {
    if (!drawList)
        drawList = ImGui::GetWindowDrawList();

    const ImVec2 center{
        (item.minimum.x + item.maximum.x) * 0.5f,
        (item.minimum.y + item.maximum.y) * 0.5f};
    const float height = item.maximum.y - item.minimum.y;
    const float outerRadius = height * 0.24f;
    const float innerRadius = outerRadius * 0.38f;
    const float stroke = std::max(1.5f, height * 0.055f);
    const ImU32 color = isActive
        ? ImGui::GetColorU32(IM_COL32(224, 46, 40, 255))
        : ImGui::GetColorU32(ImGuiCol_Text);
    constexpr float ConPi = 3.14159265358979323846f;
    for (int tooth = 0; tooth < 8; ++tooth) {
        const float angle = ConPi * 0.25f * tooth;
        const ImVec2 direction{std::cos(angle), std::sin(angle)};
        drawList->AddLine(
            {center.x + direction.x * outerRadius * 0.72f,
             center.y + direction.y * outerRadius * 0.72f},
            {center.x + direction.x * outerRadius * 1.18f,
             center.y + direction.y * outerRadius * 1.18f},
            color,
            stroke * 1.35f);
    }
    drawList->AddCircle(center, outerRadius, color, 24, stroke);
    drawList->AddCircle(center, innerRadius, color, 18, stroke);
}

void drawCenteredLayerLabel(
    ImDrawList* drawList,
    const char* label,
    char shortcut,
    const ImVec2& minimum,
    const ImVec2& maximum) {
    ImFont* font = ImGui::GetFont();
    const float shortcutFontSize = ImGui::GetFontSize();
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    ImVec2 shortcutSize{};
    float shortcutGap = 0.0f;
    char shortcutText[2]{shortcut, '\0'};
    if (shortcut != '\0') {
        shortcutSize = font->CalcTextSizeA(
            shortcutFontSize,
            FLT_MAX,
            0.0f,
            shortcutText);
        shortcutGap = std::max(
            4.0f,
            ImGui::GetStyle().FramePadding.x);
    }
    const float groupWidth =
        shortcutSize.x + shortcutGap + textSize.x;
    const float groupStartX =
        minimum.x +
        ((maximum.x - minimum.x) - groupWidth) * 0.5f;
    const ImVec2 textPosition{
        groupStartX + shortcutSize.x + shortcutGap,
        minimum.y +
            ((maximum.y - minimum.y) - textSize.y) *
                0.5f,
    };
    drawList->PushClipRect(minimum, maximum, true);
    if (shortcut != '\0') {
        drawList->AddText(
            font,
            shortcutFontSize,
            {
                groupStartX,
                textPosition.y,
            },
            ImGui::GetColorU32(
                ImVec4(0.92f, 0.18f, 0.14f, 1.0f)),
            shortcutText);
    }
    drawList->AddText(
        textPosition,
        ImGui::GetColorU32(ImGuiCol_Text),
        label);
    drawList->PopClipRect();
}

bool drawCenteredLayerName(
    const char* label,
    char shortcut,
    const ImVec2& size) {
    const bool isPressed =
        ImGui::InvisibleButton("##SelectLayer", size);
    drawCenteredLayerLabel(
        ImGui::GetWindowDrawList(),
        label,
        shortcut,
        ImGui::GetItemRectMin(),
        ImGui::GetItemRectMax());
    return isPressed;
}

struct VirtualRowControls {
    ImRect eye, lock, name, gear, trash;
};

VirtualRowControls virtualRowControls(ImVec2 origin, float width, float icon, float button, float gap) {
    const float lockX = origin.x + icon + gap;
    const float trashX = origin.x + width - button;
    const float gearX = trashX - button - gap;
    const auto control = [=](float left, float right) {
        return ImRect(left, origin.y, std::max(left + 1.0f, right), origin.y + icon);
    };
    return {control(origin.x, origin.x + icon), control(lockX, lockX + icon), control(lockX + icon + gap, gearX - gap),
            control(gearX, gearX + button), control(trashX, trashX + button)};
}

void drawLayerDragPreview(const LayerEntry& layer, bool editorOpen, const ImRect& card, float rowPadding, float icon,
                          float button, float gap) {
    auto* list = ImGui::GetForegroundDrawList();
    const float rounding = std::max(6.0f, ImGui::GetStyle().FrameRounding + 2.0f);
    auto background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    background.w = 0.98f;
    list->AddRectFilled({card.Min.x + 3, card.Min.y + 4}, {card.Max.x + 3, card.Max.y + 4}, IM_COL32(20, 28, 30, 42),
                        rounding);
    list->AddRectFilled(card.Min, card.Max, ImGui::GetColorU32(background), rounding);
    list->AddRectFilled(card.Min, card.Max, ImGui::GetColorU32(Theme::palette().primarySoft), rounding);
    list->AddRect(card.Min, card.Max, ImGui::GetColorU32(Theme::palette().primary), rounding, 1.5f);
    const auto controls = virtualRowControls({card.Min.x + rowPadding, card.Min.y + (card.GetHeight() - icon) * 0.5f},
                                             card.GetWidth() - 2 * rowPadding, icon, button, gap);
    const auto item = [](const ImRect& rect) { return IconItemState{false, false, rect.Min, rect.Max}; };
    drawEyeIcon(item(controls.eye), layer.isVisible, list);
    drawAlphaLockIcon(item(controls.lock), layer.locked, list);
    drawCenteredLayerLabel(list, layer.name.c_str(), layer.shortcut, controls.name.Min, controls.name.Max);
    drawGearIcon(item(controls.gear), editorOpen, list);
    drawTrashIcon(item(controls.trash), false, list);
}

}

void LayerOverlayService::onOverlayFrame() noexcept {
    if (ImGui::GetCurrentContext() == nullptr ||
        !_isCancelInteractionPending.exchange(
            false, std::memory_order_acq_rel)) {
        return;
    }

    cancelLayerSelectorImGuiInteraction();
    clearLayerDrag();
    _armedClearLayerId = 0;
    _isSuppressInteractionUntilRelease =
        ImGui::IsMouseDown(ImGuiMouseButton_Left);
    _isRestoreSelectorGeometryPending =
        _isSelectorGeometryKnown;
}

LayerCommand LayerOverlayService::renderLayerSelector() {
    LayerCommand command;
    if (ImGui::GetCurrentContext() == nullptr) {
        resetLayerSelector();
        return command;
    }

    ImGuiIO& frameIo = ImGui::GetIO();
    _exchange.observeViewport(frameIo.DisplaySize.x, frameIo.DisplaySize.y, Strokora::Ui::Theme::dpiScale());
    const auto frame = _exchange.snapshot();
    if (!frame.model) {
        onOverlayFrame();
        return {};
    }
    const auto& model = *frame.model;
    if (_layerLayoutVersion != frame.layout || (_pendingReorder && _pendingReorder.revision != model.revision)) {
        _layerLayoutVersion = frame.layout;
        const auto* payload = ImGui::GetDragDropPayload();
        const bool continuing =
            _pendingReorder && ImGui::IsMouseDown(ImGuiMouseButton_Left) && isLayerSelectorWindow(GImGui->ActiveIdWindow) &&
            payload && payload->IsDataType(ConLayerDragPayload) && payload->DataSize == sizeof(int) &&
            *static_cast<const int*>(payload->Data) == _draggingLayerId && _pendingReorder.layerId == _draggingLayerId &&
            LayerOverlayState::acknowledgesReorder(_dragFrame, _pendingReorder, frame);
        if (continuing) {
            _pendingReorder = {};
            _dragFrame = {};
        } else
            _isCancelInteractionPending.store(true, std::memory_order_release);
    }
    onOverlayFrame();
    const double currentTime = ImGui::GetTime();
    const auto virtualGeneration = model.virtualBoard ? model.generation : 0;
    if (virtualGeneration != _warningVirtualGeneration) {
        _warningVirtualGeneration = virtualGeneration;
        _warningFrameVersion = model.virtualBoard ? 0 : model.hiddenDrawWarningSequence;
        _hiddenLayerDrawWarningUntil.store(0.0, std::memory_order_release);
    }
    if (!model.isDrawingAvailable || model.isSelectedLayerVisible || model.hiddenDrawWarningSequence == 0) {
        _warningFrameVersion = model.hiddenDrawWarningSequence;
        _hiddenLayerDrawWarningUntil.store(0.0, std::memory_order_release);
    } else if (model.hiddenDrawWarningSequence != _warningFrameVersion) {
        _warningFrameVersion = model.hiddenDrawWarningSequence;
        _hiddenLayerDrawWarningUntil.store(
            currentTime + DrawWarning::ConHiddenLayerDrawWarningDurationSeconds,
            std::memory_order_release);
    }
    const double hiddenLayerDrawWarningUntil =
        _hiddenLayerDrawWarningUntil.load(
            std::memory_order_acquire);
    if (currentTime < hiddenLayerDrawWarningUntil) {
        DrawWarning::renderCentered(ConHiddenLayerDrawWarning,
            DrawWarning::opacity(
                currentTime,
                hiddenLayerDrawWarningUntil,
                DrawWarning::ConHiddenLayerDrawWarningDurationSeconds));
    }
    ImGuiIO& io = ImGui::GetIO();
    applyLayerSelectorGeometryRequest(model.virtualBoard);
    const bool isPrimaryPointerDown =
        ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!isPrimaryPointerDown) {
        _isSuppressInteractionUntilRelease = false;
    }

    if (!model.isVisible || !model.isDrawingAvailable || !frame.inputAvailable) {
        LayerHint::render(model, Strokora::Ui::Theme::palette().primary);
        cancelLayerSelectorImGuiInteraction();
        _armedClearLayerId = 0;
        clearLayerDrag();
        _isSuppressInteractionUntilRelease =
            isPrimaryPointerDown;
        _isRestoreSelectorGeometryPending =
            _isSelectorGeometryKnown;
        _exchange.clearBounds(frame);
        return command;
    }

    const ImGuiStyle& baseStyle = ImGui::GetStyle();
    const float virtualGap = Theme::dp(Theme::ConSpacingExtraSmall);
    const ImVec2 compactWindowPadding{
        model.virtualBoard ? Theme::dp(Theme::ConSpacingSmall) : std::max(10.0f, baseStyle.WindowPadding.x * 0.625f),
        std::max(10.0f, baseStyle.WindowPadding.y * 0.625f)};
    const ImVec2 compactFramePadding{
        model.virtualBoard ? virtualGap : std::max(7.0f, baseStyle.FramePadding.x * 0.58f),
        std::max(4.0f, baseStyle.FramePadding.y * 0.58f)};
    const ImVec2 compactItemSpacing{
        model.virtualBoard ? virtualGap : std::max(8.0f, baseStyle.ItemSpacing.x * 0.67f),
        std::max(5.0f, baseStyle.ItemSpacing.y * 0.67f)};
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        compactWindowPadding);
    ImGui::PushStyleVar(
        ImGuiStyleVar_FramePadding,
        compactFramePadding);
    ImGui::PushStyleVar(
        ImGuiStyleVar_ItemSpacing,
        compactItemSpacing);
    const ImGuiStyle& selectorStyle = ImGui::GetStyle();
    const float minimumSelectorFrameHeight =
        ImGui::GetFrameHeight();
    const float minimumLayerButtonWidth =
        std::max(
            28.0f,
            minimumSelectorFrameHeight * 1.05f);
    const float minimumIconSize = std::max(ConMinimumLayerControlSize, minimumSelectorFrameHeight * 0.9f);
    const float listFrameInset = model.virtualBoard ? virtualGap : 0.0f;
    const float rowPaddingX = model.virtualBoard ? virtualGap : std::max(7.0f, compactWindowPadding.x * 0.7f);
    const float layerNameWidth = ImGui::CalcTextSize("图层 16").x;
    const float minimumRowContentWidth = model.virtualBoard
        ? 2.0f * (minimumIconSize + minimumLayerButtonWidth + rowPaddingX + listFrameInset) +
            4.0f * compactItemSpacing.x + ImGui::CalcTextSize("9").x + compactFramePadding.x +
            layerNameWidth + selectorStyle.ScrollbarSize
        : minimumSelectorFrameHeight + minimumLayerButtonWidth + 2.0f * compactItemSpacing.x +
            std::max(88.0f, layerNameWidth + 16.0f);
    PanelWidgets::TextSpans shortcutHint;
    float minimumHeaderWidth = 0.0f;
    float minimumHeaderHeight = ConSelectorHeaderTopSpacing + ConSelectorHeaderBottomSpacing +
        ConSelectorSectionSpacing + selectorStyle.ItemSpacing.y + 1.0f;
    {
        shortcutHint = {
            {"按 ", Theme::palette().onSurfaceMuted},
            {model.toggleShortcut.empty() ? "~" : model.toggleShortcut, Theme::palette().shortcutText, true},
            {" 最小化", Theme::palette().onSurfaceMuted},
        };
        const ImVec2 shortcutSize = PanelWidgets::measureWrappedText(shortcutHint, FLT_MAX);
        const float headerFontSize = ImGui::GetFontSize() * ConSelectorContentScale;
        const float titleWidth = ImGui::GetFont()->CalcTextSizeA(headerFontSize, FLT_MAX, 0.0f, ConLayerSelectorTitle).x;
        minimumHeaderWidth = titleWidth + shortcutSize.x + compactWindowPadding.x * 2.0f + selectorStyle.ItemSpacing.x * 2.0f;
        minimumHeaderHeight += std::max(ImGui::GetTextLineHeightWithSpacing(), shortcutSize.y);
    }
    const float scaledMinimumSelectorWidth =
        std::max({model.virtualBoard ? 0.0f : ConMinimumNativeSelectorWidth,
                  minimumRowContentWidth + compactWindowPadding.x * 2.0f,
                  minimumHeaderWidth});
    const float defaultSelectorWidth = model.virtualBoard
        ? std::max(scaledMinimumSelectorWidth, Theme::dp(ConDefaultVirtualSelectorWidth))
        : scaledMinimumSelectorWidth;
    const float nativeRowHeight = minimumIconSize + std::max(6.5f, selectorStyle.FramePadding.y * 0.65f) * 2.0f;
    const float nativeGap = std::max(ConMinimumLayerRowSpacing, selectorStyle.ItemSpacing.y * 1.15f);
    const bool nativeFeedback = !model.status.empty();
    const float nativeFeedbackHeight = nativeFeedback
                                           ? ImGui::CalcTextSize(model.status.c_str(), nullptr, false,
                                                                 scaledMinimumSelectorWidth - compactWindowPadding.x * 2.0f)
                                                     .y +
                                                 selectorStyle.ItemSpacing.y
                                           : 0.0f;
    const float nativeMinimumHeight = compactWindowPadding.y * 2.0f + nativeRowHeight * 3.0f + nativeGap * 4.0f +
        ConSelectorResizeGripSize + minimumHeaderHeight + nativeFeedbackHeight;
    const float minimumSelectorHeight = model.virtualBoard ? std::max(Theme::dp(320.0f), nativeMinimumHeight +
        minimumSelectorFrameHeight + Theme::dp(28.0f)) : nativeMinimumHeight;
    const float defaultSelectorHeight =
        std::max(
            minimumSelectorHeight,
            std::min(
                std::round(io.DisplaySize.y * (model.virtualBoard ? ConDefaultVirtualSelectorHeightRatio : ConDefaultNativeSelectorHeightRatio)),
                io.DisplaySize.y - 32.0f));
    const bool shouldForceSelectorGeometry =
        _isForceSelectorGeometryPending;
    const bool shouldRestoreSelectorGeometry =
        _isRestoreSelectorGeometryPending &&
        _isSelectorGeometryKnown;
    const auto restorePixels = [](float extent, std::uint16_t normalized) {
        return std::round(extent * normalized / std::numeric_limits<std::uint16_t>::max());
    };
    if (shouldForceSelectorGeometry) {
        if (_isForceSelectorGeometryCentered) {
            ImGui::SetNextWindowPos(
                {
                    io.DisplaySize.x * 0.5f,
                    io.DisplaySize.y * 0.5f,
                },
                ImGuiCond_Always,
                {0.5f, 0.5f});
            ImGui::SetNextWindowSize(
                {
                    defaultSelectorWidth,
                    defaultSelectorHeight,
                },
                ImGuiCond_Always);
        } else {
            ImGui::SetNextWindowPos(
                {restorePixels(io.DisplaySize.x, _forcedPositionX), restorePixels(io.DisplaySize.y, _forcedPositionY)},
                ImGuiCond_Always);
            ImGui::SetNextWindowSize(
                {_forcedWidth ? restorePixels(io.DisplaySize.x, _forcedWidth) : defaultSelectorWidth,
                 _forcedHeight ? restorePixels(io.DisplaySize.y, _forcedHeight) : defaultSelectorHeight},
                ImGuiCond_Always);
        }
        _isForceSelectorGeometryPending = false;
    } else if (shouldRestoreSelectorGeometry) {
        ImGui::SetNextWindowPos(
            {_selectorPositionX, _selectorPositionY},
            ImGuiCond_Always);
        ImGui::SetNextWindowSize(
            {_selectorWidth, _selectorHeight},
            ImGuiCond_Always);
    } else {
        ImGui::SetNextWindowPos(
            {
                io.DisplaySize.x * 0.5f,
                io.DisplaySize.y * 0.5f,
            },
            ImGuiCond_FirstUseEver,
            {0.5f, 0.5f});
        ImGui::SetNextWindowSize(
            {
                defaultSelectorWidth,
                defaultSelectorHeight,
            },
            ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowSizeConstraints(
        {
            scaledMinimumSelectorWidth,
            minimumSelectorHeight,
        },
        {FLT_MAX, FLT_MAX});
    ImGui::SetNextWindowBgAlpha(0.98f);
    const bool ignorePen = Game::LayerPenInput::passesThroughPanel();
    if (ignorePen) cancelLayerSelectorImGuiInteraction();
    const ImGuiWindowFlags pointerFlags = ignorePen ? ImGuiWindowFlags_NoMouseInputs : 0;
    const bool canManipulatePointerWindow = !ignorePen && !_isSuppressInteractionUntilRelease;
    const ImGuiWindowFlags flags =
        layerSelectorWindowFlags(
            canManipulatePointerWindow) | pointerFlags;
    if (!ImGui::Begin(ConLayerSelectorWindow, nullptr, flags)) {
        cancelLayerSelectorImGuiInteraction();
        clearLayerDrag();
        _exchange.clearBounds(frame);
        ImGui::End();
        ImGui::PopStyleVar(3);
        return command;
    }
    if (ignorePen) ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
    ImGui::SetWindowFontScale(ConSelectorContentScale);
    const float selectorFrameHeight =
        ImGui::GetFrameHeight();
    const float layerButtonWidth =
        std::max(
            28.0f,
            selectorFrameHeight * 1.05f);
    ImVec2 selectorPosition = ImGui::GetWindowPos();
    ImVec2 selectorSize = ImGui::GetWindowSize();
    bool isResizeGripHovered = false;
    bool isResizeGripHeld = false;
    if (canManipulatePointerWindow) {
        ImGuiWindow* selectorWindow =
            ImGui::GetCurrentWindow();
        const ImVec2 selectorMaximum{
            selectorPosition.x + selectorSize.x - ConSelectorResizeGripInset,
            selectorPosition.y + selectorSize.y - ConSelectorResizeGripInset};
        const ImRect resizeGripBounds(
            {
                selectorMaximum.x - ConSelectorResizeGripSize,
                selectorMaximum.y - ConSelectorResizeGripSize,
            },
            selectorMaximum);
        const ImGuiID resizeGripId =
            selectorWindow->GetID(
                "##StrokoraLayerResizeGrip");
        ImGui::ItemAdd(
            resizeGripBounds,
            resizeGripId,
            nullptr,
            ImGuiItemFlags_NoNav);
        ImGui::ButtonBehavior(
            resizeGripBounds,
            resizeGripId,
            &isResizeGripHovered,
            &isResizeGripHeld,
            ImGuiButtonFlags_FlattenChildren |
                ImGuiButtonFlags_NoNavFocus);
        if (isResizeGripHovered || isResizeGripHeld) {
            ImGui::SetMouseCursor(
                ImGuiMouseCursor_ResizeNWSE);
        }
        if (isResizeGripHeld) {
            const ImGuiContext& context =
                *ImGui::GetCurrentContext();
            const ImVec2 requestedSize{
                io.MousePos.x -
                    context.ActiveIdClickOffset.x +
                    ConSelectorResizeGripSize -
                    selectorPosition.x + ConSelectorResizeGripInset,
                io.MousePos.y -
                    context.ActiveIdClickOffset.y +
                    ConSelectorResizeGripSize -
                    selectorPosition.y + ConSelectorResizeGripInset};
            ImGui::SetWindowSize(
                {
                    std::max(
                        scaledMinimumSelectorWidth,
                        requestedSize.x),
                    std::max(
                        minimumSelectorHeight,
                        requestedSize.y),
                },
                ImGuiCond_Always);
            selectorSize = ImGui::GetWindowSize();
            _isSelectorGeometryDirty = true;
        }
    }
    const bool hasSelectorGeometryChanged =
        _isSelectorGeometryKnown &&
        (std::abs(
             selectorPosition.x - _selectorPositionX) >= 0.5f ||
         std::abs(
             selectorPosition.y - _selectorPositionY) >= 0.5f ||
         std::abs(selectorSize.x - _selectorWidth) >= 0.5f ||
         std::abs(selectorSize.y - _selectorHeight) >= 0.5f);
    _isRestoreSelectorGeometryPending = false;
    if (hasSelectorGeometryChanged &&
        canManipulatePointerWindow &&
        isPrimaryPointerDown) {
        _isSelectorGeometryDirty = true;
    }
    if (!_isSuppressInteractionUntilRelease) {
        _isSelectorGeometryKnown = true;
        _selectorPositionX = selectorPosition.x;
        _selectorPositionY = selectorPosition.y;
        _selectorWidth = selectorSize.x;
        _selectorHeight = selectorSize.y;
    }
    if (_isSelectorGeometryDirty &&
        !isPrimaryPointerDown &&
        !_isSuppressInteractionUntilRelease) {
        publishLayerSelectorGeometry(selectorPosition.x,
            selectorPosition.y,
            selectorSize.x,
            selectorSize.y,
            io.DisplaySize.x,
            io.DisplaySize.y);
        _isSelectorGeometryDirty = false;
    }

    ImGui::SetCursorPosY(
        ImGui::GetCursorPosY() +
        ConSelectorHeaderTopSpacing);
    const ImVec2 headerStart = ImGui::GetCursorScreenPos();
    float headerHeight = 0.0f;
    {
        ImGui::TextUnformatted(ConLayerSelectorTitle);
        const ImVec2 headerShortcutSize = PanelWidgets::measureWrappedText(shortcutHint, FLT_MAX);
        const float textHeight = std::max(ImGui::GetTextLineHeight(), headerShortcutSize.y);
        ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - std::ceil(headerShortcutSize.x) - 1.0f,
            headerStart.y + (textHeight - headerShortcutSize.y) * 0.5f});
        PanelWidgets::wrappedText(shortcutHint);
        headerHeight += textHeight;
    }
    ImGui::SetCursorScreenPos({headerStart.x,
        headerStart.y + headerHeight + selectorStyle.ItemSpacing.y + ConSelectorHeaderBottomSpacing});
    ImGui::Separator();
    ImGui::SetCursorPosY(
        ImGui::GetCursorPosY() +
        ConSelectorSectionSpacing);

    const bool hasArmedLayer =
        std::any_of(
            model.layers.begin(),
            model.layers.end(),
            [this](const LayerEntry& layer) {
                return layer.id ==
                       _armedClearLayerId;
            });
    if (model.layers.size() <= 1 || !hasArmedLayer)
        _armedClearLayerId = 0;

    const bool showStatus = !model.status.empty();
    if (model.virtualBoard) {
        ImGui::BeginDisabled(model.layers.size() >= 16 || _isSuppressInteractionUntilRelease);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(selectorStyle.FramePadding.x, selectorStyle.FramePadding.y + Theme::dp(4.0f)));
        if (ImGui::Button("+ 新建图层", {-1, 0})) {
            command.type = LayerCommandType::Add;
            command.layerId = model.selectedLayerId;
            _armedClearLayerId = 0;
        }
        ImGui::PopStyleVar();
        ImGui::EndDisabled();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ConSelectorSectionSpacing);
    }
    float footerHeight = ConSelectorResizeGripSize;
    if (showStatus) {
        footerHeight += ImGui::CalcTextSize(model.status.c_str(),
            nullptr, false, ImGui::GetContentRegionAvail().x).y + ImGui::GetStyle().ItemSpacing.y;
    }
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        {listFrameInset, listFrameInset});
    ImGui::BeginChild(
        "##StrokoraVirtualLayerListFrame",
        {0.0f, -footerHeight},
        (model.virtualBoard ? ImGuiChildFlags_Borders : ImGuiChildFlags_None) |
            ImGuiChildFlags_AlwaysUseWindowPadding,
        pointerFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::BeginChild(
        "##StrokoraVirtualLayerList",
        {0.0f, 0.0f},
        ImGuiChildFlags_None,
        pointerFlags | (model.virtualBoard ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse));

    const float listItemSpacingX =
        ImGui::GetStyle().ItemSpacing.x;
    const float iconSize = std::max(
        ConMinimumLayerControlSize,
        ImGui::GetFrameHeight() * 0.9f);
    const float rowPaddingY = std::max(
        6.5f,
        ImGui::GetStyle().FramePadding.y * 0.65f);
    const float rowSpacing = model.virtualBoard ? virtualGap : ConMinimumLayerRowSpacing;
    const float rowHeight =
        iconSize + rowPaddingY * 2.0f;
    struct RenderedRow { const LayerEntry* layer; ImRect bounds; };
    std::vector<RenderedRow> rows;
    if (model.virtualBoard) rows.reserve(model.layers.size());
    ImGui::PushStyleVar(
        ImGuiStyleVar_ItemSpacing,
        ImVec2(listItemSpacingX, 0.0f));
    for (int index =
             static_cast<int>(model.layers.size()) - 1;
         index >= 0;
         --index) {
        const LayerEntry& layer =
            model.layers[static_cast<std::size_t>(index)];
        const bool isSelected =
            layer.id == model.selectedLayerId;
        ImGui::PushID(layer.id);
        ImGui::Dummy({0.0f, rowSpacing});
        ImVec4 rowBackground =
            ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        ImVec4 rowBorder =
            ImGui::GetStyleColorVec4(ImGuiCol_Border);
        if (isSelected) {
            rowBackground =
                ImVec4(0.15f, 0.62f, 0.64f, 0.15f);
            rowBorder =
                ImVec4(0.15f, 0.62f, 0.64f, 0.28f);
        }

        ImGui::PushStyleColor(
            ImGuiCol_ChildBg, rowBackground);
        ImGui::PushStyleColor(ImGuiCol_Border, rowBorder);
        const bool ghost = model.virtualBoard && _draggingLayerId == layer.id && isPrimaryPointerDown;
        if (ghost) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.2f);

        ImGui::PushStyleVar(
            ImGuiStyleVar_ChildRounding,
            std::max(
                6.0f,
                ImGui::GetStyle().FrameRounding + 2.0f));
        ImGui::PushStyleVar(
            ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(
            ImGuiStyleVar_WindowPadding,
            ImVec2(rowPaddingX, rowPaddingY));
        const bool isRowVisible = ImGui::BeginChild(
            "##LayerRow",
            {0.0f, rowHeight},
            ImGuiChildFlags_Borders |
                ImGuiChildFlags_AlwaysUseWindowPadding,
            pointerFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        if (isRowVisible) {
            const ImVec2 rowCursor = ImGui::GetCursorPos();
            const float contentWidth =
                ImGui::GetContentRegionAvail().x;
            const float itemGap =
                ImGui::GetStyle().ItemSpacing.x;
            const float buttonWidth =
                layerButtonWidth;
            const bool canDelete = model.isDrawingAvailable && (!model.virtualBoard || model.layers.size()>1);
            const float deleteControlLeft = rowCursor.x + contentWidth - buttonWidth;
            const auto controls = virtualRowControls(rowCursor, contentWidth, iconSize, buttonWidth, itemGap);
            const float labelMinimumX = model.virtualBoard ? controls.name.Min.x : rowCursor.x + iconSize + itemGap;
            const float labelMaximumX = model.virtualBoard ? controls.name.Max.x : deleteControlLeft - itemGap;
            const float nameWidth = std::max(
                1.0f,
                labelMaximumX - labelMinimumX);

            ImGui::SetCursorPos(rowCursor);
            const IconItemState visibilityItem =
                beginIconItem(
                    "##LayerVisibility",
                    {iconSize, iconSize});
            drawEyeIcon(
                visibilityItem, layer.isVisible);
            if (visibilityItem.isPressed) {
                command.type =
                    LayerCommandType::
                        ToggleVisibility;
                command.layerId = layer.id;
                _armedClearLayerId = 0;
            }
            if (visibilityItem.isHovered) {
                ImGui::SetTooltip(
                    layer.isVisible
                        ? "隐藏图层"
                        : "显示图层");
            }

            if (model.virtualBoard) {
                ImGui::SetCursorPos(controls.lock.Min);
                const auto lock = beginIconItem("##LayerAlphaLock", controls.lock.GetSize());
                drawAlphaLockIcon(lock, layer.locked);
                if (lock.isPressed) {
                    command.type = LayerCommandType::Lock;
                    command.layerId = layer.id;
                    command.value = layer.locked ? 0 : 1;
                    _armedClearLayerId = 0;
                }
                if (lock.isHovered) ImGui::SetTooltip("%s", layer.locked ? "关闭阿尔法锁定" : "阿尔法锁定");
            }
            ImGui::SetCursorPos(
                {
                    labelMinimumX,
                    rowCursor.y,
                });
            const bool isNamePressed =
                drawCenteredLayerName(
                    layer.name.c_str(),
                    layer.shortcut,
                    {nameWidth, iconSize});
            if (model.virtualBoard && model.layers.size() > 1 && !_isSuppressInteractionUntilRelease &&
                ImGui::BeginDragDropSource(ConLayerDragFlags)) {
                if (_draggingLayerId != layer.id) {
                    _draggingLayerId = layer.id;
                    _dragGrabOffsetY = std::clamp(GImGui->IO.MouseClickedPos[0].y - ImGui::GetWindowPos().y, 0.0f, rowHeight);
                    _armedClearLayerId = 0;
                }
                ImGui::SetDragDropPayload(ConLayerDragPayload, &layer.id, sizeof(layer.id));
                ImGui::EndDragDropSource();
            } else if (isNamePressed && !_draggingLayerId) {
                command.type =
                    LayerCommandType::Select;
                command.layerId = layer.id;
                _armedClearLayerId = 0;
            }

            if (model.virtualBoard) {
                ImGui::SetCursorPos(controls.gear.Min);
                const auto gear = beginIconItem("##LayerOpacity", controls.gear.GetSize());
                const bool open = model.opacityEditorLayerId == layer.id;
                drawGearIcon(gear, open);
                if (gear.isPressed) {
                    command.type = LayerCommandType::ToggleOpacityEditor;
                    command.layerId = layer.id;
                    _armedClearLayerId = 0;
                }
                if (gear.isHovered) ImGui::SetTooltip("%s", open ? "收起图层透明度" : "图层透明度控制");
            }
            ImGui::SetCursorPos(
                {
                    deleteControlLeft,
                    rowCursor.y,
                });
            const bool isDeleteArmed =
                canDelete &&
                _armedClearLayerId == layer.id;
            if (!canDelete)
                ImGui::BeginDisabled();
            const IconItemState deleteItem =
                beginIconItem(
                    "##DeleteLayer",
                    {buttonWidth, iconSize});
            drawTrashIcon(
                deleteItem,
                isDeleteArmed);
            if (!canDelete)
                ImGui::EndDisabled();
            if (deleteItem.isPressed) {
                if (isDeleteArmed) {
                    command.type =
                        model.virtualBoard ? LayerCommandType::Delete : LayerCommandType::Clear;
                    command.layerId = layer.id;
                    _armedClearLayerId = 0;
                } else {
                    _armedClearLayerId = layer.id;
                }
            }
            if (deleteItem.isHovered && isDeleteArmed) {
                ImGui::SetTooltip(
                    model.virtualBoard ? "再次点击删除此图层" : "再次点击清空此图层");
            }
        }
        ImGui::EndChild();
        if (ghost) ImGui::PopStyleVar();
        if (model.virtualBoard) {
            rows.push_back({&layer, {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()}});
            if (model.opacityEditorLayerId == layer.id) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + rowPaddingX);
                ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x - rowPaddingX));
                int opacity = layer.opacity;
                if (ImGui::SliderInt("##LayerOpacityPercent", &opacity, 0, 100, "%d%%")) {
                    command.type = LayerCommandType::Opacity;
                    command.layerId = layer.id;
                    command.value = opacity;
                    _armedClearLayerId = 0;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("图层透明度：%d%%", opacity);
            }
        }

        ImGui::PopID();
    }

    if (!model.layers.empty()) ImGui::Dummy({0.0f, rowSpacing});
    ImGui::PopStyleVar();

    const auto* payload = ImGui::GetDragDropPayload();
    if (model.virtualBoard && isPrimaryPointerDown && !_isSuppressInteractionUntilRelease && _draggingLayerId && payload &&
        payload->IsDataType(ConLayerDragPayload) && payload->DataSize == sizeof(int) &&
        *static_cast<const int*>(payload->Data) == _draggingLayerId) {
        const auto source =
            std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.layer->id == _draggingLayerId; });
        if (source != rows.end()) {
            const ImRect clip = ImGui::GetCurrentWindow()->InnerClipRect;
            const float y =
                std::clamp(io.MousePos.y - _dragGrabOffsetY, clip.Min.y, std::max(clip.Min.y, clip.Max.y - rowHeight));
            const float center = y + rowHeight * 0.5f;
            const auto target = static_cast<std::size_t>(std::count_if(rows.begin(), rows.end(), [&](const auto& row) {
                return row.layer != source->layer && center > row.bounds.GetCenter().y;
            }));
            if (rows[target].layer != source->layer && !_pendingReorder && !command) {
                command.type = LayerCommandType::Reorder;
                command.layerId = source->layer->id;
                command.value = rows[target].layer->id;
            }
            auto* foreground = ImGui::GetForegroundDrawList();
            foreground->PushClipRect(clip.Min, clip.Max, true);
            const auto& entry = *source->layer;
            drawLayerDragPreview(entry, model.opacityEditorLayerId == entry.id,
                                 {{source->bounds.Min.x, y}, {source->bounds.Max.x, y + rowHeight}}, rowPaddingX, iconSize,
                                 layerButtonWidth, listItemSpacingX);
            foreground->PopClipRect();
            const float edge = ImGui::GetFrameHeight(), step = Theme::dp(240.0f) * io.DeltaTime;
            if (io.MousePos.y < clip.Min.y + edge)
                ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - step));
            else if (io.MousePos.y > clip.Max.y - edge)
                ImGui::SetScrollY(std::min(ImGui::GetScrollMaxY(), ImGui::GetScrollY() + step));
        }
    } else if (_draggingLayerId) {
        clearLayerDrag();
    }
    ImGui::EndChild();
    ImGui::EndChild();

    if (showStatus) {
        const bool hiddenStatus = model.virtualBoard ? !model.isSelectedLayerVisible : model.status == ConHiddenLayerMessage;
        ImGui::PushStyleColor(ImGuiCol_Text, model.hasStatusError ? Theme::palette().bad
                                             : hiddenStatus ? ImVec4(0.92f, 0.36f, 0.30f, 1.0f)
                                                            : Theme::palette().onSurfaceMuted);
        ImGui::TextWrapped("%s", model.status.c_str());
        ImGui::PopStyleColor();
    }
    const ImVec2 resizeGripCorner{
        selectorPosition.x + selectorSize.x -
            ConSelectorResizeGripInset - ConSelectorResizeGripVisualInset,
        selectorPosition.y + selectorSize.y -
            ConSelectorResizeGripInset - ConSelectorResizeGripVisualInset};
    ImVec4 resizeGripColorValue =
        ImGui::GetStyleColorVec4(ImGuiCol_Text);
    resizeGripColorValue.w *=
        isResizeGripHeld
            ? 1.0f
            : isResizeGripHovered
                ? 0.82f
                : 0.62f;
    const ImU32 resizeGripColor =
        ImGui::GetColorU32(resizeGripColorValue);
    ImDrawList* resizeGripDrawList =
        ImGui::GetWindowDrawList();
    for (int line = 0; line < 3; ++line) {
        const float offset =
            5.0f + static_cast<float>(line) * 4.0f;
        resizeGripDrawList->AddLine(
            {
                resizeGripCorner.x - offset,
                resizeGripCorner.y,
            },
            {
                resizeGripCorner.x,
                resizeGripCorner.y - offset,
            },
            resizeGripColor,
            ConSelectorResizeGripLineThickness);
    }

    if (ignorePen) ImGui::PopItemFlag();
    publishLayerSelectorBounds(
        frame, selectorPosition.x,
        selectorPosition.y,
        selectorPosition.x + selectorSize.x,
        selectorPosition.y + selectorSize.y);
    ImGui::End();
    ImGui::PopStyleVar(3);
    command = _exchange.bind(frame, command);
    if (command.type == LayerCommandType::Reorder) { _dragFrame = frame; _pendingReorder = command; }
    return command;
}

void LayerOverlayService::clearLayerDrag() noexcept {
    _draggingLayerId = 0;
    _dragGrabOffsetY = 0;
    _dragFrame = {};
    _pendingReorder = {};
}

void LayerOverlayService::resetLayerSelector() noexcept {
    _isCancelInteractionPending.store(
        true, std::memory_order_release);
    _hiddenLayerDrawWarningUntil.store(
        0.0, std::memory_order_release);
    _exchange.reset();
}

void LayerOverlayService::restoreLayerSelectorGeometry(std::uint16_t normalizedX,
    std::uint16_t normalizedY,
    std::uint16_t normalizedWidth,
    std::uint16_t normalizedHeight, bool virtualBoard) noexcept {
    _exchange.invalidateLayout();
    {
        std::lock_guard<std::mutex> lock(_geometryMutex);
        auto& profile = _geometryProfiles[virtualBoard];
        profile = {normalizedWidth != 0 && normalizedHeight != 0, true, false,
            normalizedX, normalizedY, normalizedWidth, normalizedHeight};
    }
    _isCancelInteractionPending.store(true, std::memory_order_release);
}

void LayerOverlayService::resetLayerSelectorGeometry() noexcept {
    _exchange.invalidateLayout();
    {
        std::lock_guard<std::mutex> lock(_geometryMutex);
        for (auto& profile : _geometryProfiles) {
            profile = {};
            profile.restorePending = true;
        }
    }
    _isCancelInteractionPending.store(true, std::memory_order_release);
}

bool LayerOverlayService::consumeLayerSelectorGeometry(std::uint16_t& normalizedX, std::uint16_t& normalizedY,
    std::uint16_t& normalizedWidth, std::uint16_t& normalizedHeight, bool virtualBoard) noexcept {
    std::lock_guard<std::mutex> lock(_geometryMutex);
    auto& profile = _geometryProfiles[virtualBoard];
    if (profile.savePending) {
        normalizedX=profile.x;normalizedY=profile.y;normalizedWidth=profile.width;normalizedHeight=profile.height;
        profile.savePending=false;return true;
    }
    return false;
}

void LayerOverlayService::applyLayerSelectorGeometryRequest(bool virtualBoard) noexcept {
    std::lock_guard<std::mutex> lock(_geometryMutex);
    auto& profile = _geometryProfiles[virtualBoard];
    if (!profile.restorePending && virtualBoard == _virtualGeometry) return;
    _virtualGeometry = virtualBoard;
    _isForceSelectorGeometryPending = true;
    _isForceSelectorGeometryCentered = !profile.valid;
    const auto& other = _geometryProfiles[!virtualBoard];
    if (!profile.valid && other.valid) {
        profile.x = other.x;
        profile.y = other.y;
        _isForceSelectorGeometryCentered = false;
    }
    _forcedPositionX = profile.x; _forcedPositionY = profile.y;
    _forcedWidth = profile.width; _forcedHeight = profile.height;
    _isSelectorGeometryDirty = false;
    _isSelectorGeometryKnown = false;
    _isRestoreSelectorGeometryPending = false;
    profile.restorePending = false;
}

void LayerOverlayService::publishLayerSelectorGeometry(float x,
    float y,
    float width,
    float height,
    float displayWidth,
    float displayHeight) noexcept {
    if (!std::isfinite(x) ||
        !std::isfinite(y) ||
        !std::isfinite(width) ||
        !std::isfinite(height) ||
        !std::isfinite(displayWidth) ||
        !std::isfinite(displayHeight) ||
        displayWidth <= 0.0f ||
        displayHeight <= 0.0f)
        return;

    constexpr float ConCoordinateMaximum =
        static_cast<float>(
            std::numeric_limits<std::uint16_t>::max());
    const auto normalize = [ConCoordinateMaximum](
                               float value,
                               float extent,
                               bool isRequirePositive) {
        const float minimum = isRequirePositive
            ? 1.0f / ConCoordinateMaximum
            : 0.0f;
        const float normalized = std::clamp(
            value / extent, minimum, 1.0f);
        return static_cast<std::uint16_t>(std::lround(
            normalized * ConCoordinateMaximum));
    };

    const std::uint16_t normalizedX =
        normalize(x, displayWidth, false);
    const std::uint16_t normalizedY =
        normalize(y, displayHeight, false);
    const std::uint16_t normalizedWidth =
        normalize(width, displayWidth, true);
    const std::uint16_t normalizedHeight =
        normalize(height, displayHeight, true);

    std::lock_guard<std::mutex> lock(_geometryMutex);
    auto& profile = _geometryProfiles[_virtualGeometry];
    if (profile.restorePending) return;
    _geometryProfiles[!_virtualGeometry].x = normalizedX;
    _geometryProfiles[!_virtualGeometry].y = normalizedY;
    profile.x = normalizedX; profile.y = normalizedY;
    profile.width = normalizedWidth; profile.height = normalizedHeight;
    profile.valid = true;
    profile.savePending = true;
}

bool LayerOverlayService::isLayerSelectorActive() const noexcept { return _exchange.isActive(); }

bool LayerOverlayService::isLayerSelectorHit(float x, float y) const noexcept { return !Game::LayerPenInput::passesThroughPanel() && _exchange.isHit(x, y); }

void LayerOverlayService::publishLayerSelectorBounds(const LayerOverlayFrame& frame,
        float minX, float minY, float maxX, float maxY) noexcept {
    _exchange.publishBounds(frame, minX, minY, maxX, maxY);
}

void CanvasTransformOverlayService::publish(const CanvasTransformOverlayModel& model) noexcept {
    _exchange.publish(model);
}

bool CanvasTransformOverlayService::consumeNavigationRequest(std::uint16_t& left, std::uint16_t& top) noexcept {
    return _exchange.consumeNavigation(left, top);
}

void CanvasTransformOverlayService::reset() noexcept {
    _exchange.reset();
}

void CanvasTransformOverlayService::render() noexcept {
    if (ImGui::GetCurrentContext() != nullptr) {
        const auto& viewport = ImGui::GetIO();
        _exchange.observeViewport(viewport.DisplaySize.x, viewport.DisplaySize.y, Strokora::Ui::Theme::dpiScale());
    }
    const auto frameModel = _exchange.snapshot();
    const auto& model = *frameModel.model;
    CanvasOverlayBounds bounds;
    if (ImGui::GetCurrentContext() == nullptr || !frameModel.enabled || !model.isVisible || !model.isAnchorValid) {
        _exchange.publishBounds(frameModel, bounds);
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    constexpr float ConCoordinateMaximum = 65535.0f;
    const float canvasMinimumX =
        static_cast<float>(model.normalizedCanvasLeft) /
        ConCoordinateMaximum * io.DisplaySize.x;
    const float canvasMinimumY =
        static_cast<float>(model.normalizedCanvasTop) /
        ConCoordinateMaximum * io.DisplaySize.y;
    const float canvasDisplayWidth =
        static_cast<float>(model.normalizedCanvasWidth) /
        ConCoordinateMaximum * io.DisplaySize.x;
    const float canvasDisplayHeight =
        static_cast<float>(model.normalizedCanvasHeight) /
        ConCoordinateMaximum * io.DisplaySize.y;
    bounds.canvasActive = model.isActive && canvasDisplayWidth > 1.0f && canvasDisplayHeight > 1.0f;
    bounds.canvas = {canvasMinimumX, canvasMinimumY, canvasMinimumX + canvasDisplayWidth, canvasMinimumY + canvasDisplayHeight};
    const bool active = model.isActive;

    if (!active ||
        model.zoomPercent <= 100) {
        _exchange.publishBounds(frameModel, bounds);
        return;
    }

    const float canvasWidth =
        model.normalizedCanvasWidth /
        ConCoordinateMaximum * io.DisplaySize.x;
    const float canvasHeight =
        model.normalizedCanvasHeight /
        ConCoordinateMaximum * io.DisplaySize.y;
    if (canvasWidth <= 1.0f || canvasHeight <= 1.0f) {
        _exchange.publishBounds(frameModel, bounds);
        return;
    }
    const float viewLeft =
        model.normalizedViewLeft /
        ConCoordinateMaximum;
    const float viewTop =
        model.normalizedViewTop /
        ConCoordinateMaximum;
    const float viewWidth =
        model.normalizedViewWidth /
        ConCoordinateMaximum;
    const float viewHeight =
        model.normalizedViewHeight /
        ConCoordinateMaximum;
    const ImVec2 mapSize{
        model.normalizedMapWidth / ConCoordinateMaximum * io.DisplaySize.x,
        model.normalizedMapHeight / ConCoordinateMaximum * io.DisplaySize.y};
    const ImVec2 mapMinimum{
        model.normalizedMapLeft / ConCoordinateMaximum * io.DisplaySize.x,
        model.normalizedMapTop / ConCoordinateMaximum * io.DisplaySize.y};
    if (mapSize.x <= 8.0f || mapSize.y <= 8.0f) {
        _exchange.publishBounds(frameModel, bounds);
        return;
    }
    const ImVec2 mapMaximum{
        mapMinimum.x + mapSize.x,
        mapMinimum.y + mapSize.y};
    ImDrawList* mapDrawList = ImGui::GetForegroundDrawList();
    mapDrawList->AddRect(
        mapMinimum,
        mapMaximum,
        IM_COL32(60, 84, 87, 180),
        7.0f,
        1.5f);
    ImVec2 viewMinimum{
        mapMinimum.x + 4.0f + viewLeft * (mapSize.x - 8.0f),
        mapMinimum.y + 4.0f + viewTop * (mapSize.y - 8.0f)};
    ImVec2 viewMaximum{
        viewMinimum.x + viewWidth * (mapSize.x - 8.0f),
        viewMinimum.y + viewHeight * (mapSize.y - 8.0f)};
    bounds.previewActive = true;
    bounds.map = {mapMinimum.x + 4.0f, mapMinimum.y + 4.0f, mapMaximum.x - 4.0f, mapMaximum.y - 4.0f};
    bounds.viewport = {viewMinimum.x, viewMinimum.y, viewMaximum.x, viewMaximum.y};
    if (_exchange.publishBounds(frameModel, bounds)) {
        auto viewport = bounds.viewport;
        if (_exchange.updateDrag(frameModel, io.MousePos.x, io.MousePos.y, ImGui::IsMouseClicked(ImGuiMouseButton_Left),
                ImGui::IsMouseDown(ImGuiMouseButton_Left), viewport)) {
            viewMinimum = {viewport.minX, viewport.minY}; viewMaximum = {viewport.maxX, viewport.maxY};
        }
    }
    mapDrawList->AddRectFilled(
        viewMinimum,
        viewMaximum,
        IM_COL32(224, 46, 40, 28),
        2.0f);
    mapDrawList->AddRect(
        viewMinimum,
        viewMaximum,
        IM_COL32(224, 46, 40, 230),
        2.0f,
        2.0f);
}

bool CanvasTransformOverlayService::isActive() const noexcept { return _exchange.isActive(); }
bool CanvasTransformOverlayService::isHit(float x, float y) const noexcept { return _exchange.isHit(x, y); }
bool CanvasTransformOverlayService::isCanvasHit(float x, float y) const noexcept { return _exchange.isCanvasHit(x, y); }

}


namespace Strokora::Ui::Overlay {

void PaletteFillOverlayService::renderDragSwatch(
    std::uint32_t packedRgb,
    std::uint16_t normalizedX,
    std::uint16_t normalizedY) {
    if (ImGui::GetCurrentContext() == nullptr)
        return;

    const ImGuiIO& io = ImGui::GetIO();
    if (io.DisplaySize.x <= 0.0f ||
        io.DisplaySize.y <= 0.0f) {
        return;
    }

    constexpr float ConSize = 30.0f;
    constexpr float ConOffset = 18.0f;
    constexpr float ConBorder = 2.0f;
    constexpr float ConRounding = 5.0f;
    constexpr float ConNormalizedMaximum = 65535.0f;

    const ImVec2 pointer{
        static_cast<float>(normalizedX) /
            ConNormalizedMaximum * io.DisplaySize.x,
        static_cast<float>(normalizedY) /
            ConNormalizedMaximum * io.DisplaySize.y};

    ImVec2 minimum{
        pointer.x + ConOffset,
        pointer.y + ConOffset};
    minimum.x = std::clamp(
        minimum.x,
        3.0f,
        (std::max)(3.0f, io.DisplaySize.x - ConSize - 3.0f));
    minimum.y = std::clamp(
        minimum.y,
        3.0f,
        (std::max)(3.0f, io.DisplaySize.y - ConSize - 3.0f));
    const ImVec2 maximum{
        minimum.x + ConSize,
        minimum.y + ConSize};

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    if (!drawList)
        return;

    drawList->AddRectFilled(
        ImVec2(minimum.x + 3.0f, minimum.y + 4.0f),
        ImVec2(maximum.x + 3.0f, maximum.y + 4.0f),
        IM_COL32(0, 0, 0, 90),
        ConRounding);
    drawList->AddRectFilled(
        minimum,
        maximum,
        IM_COL32(245, 245, 245, 255),
        ConRounding);

    const std::uint32_t red = (packedRgb >> 16) & 0xffu;
    const std::uint32_t green = (packedRgb >> 8) & 0xffu;
    const std::uint32_t blue = packedRgb & 0xffu;
    drawList->AddRectFilled(
        ImVec2(minimum.x + ConBorder, minimum.y + ConBorder),
        ImVec2(maximum.x - ConBorder, maximum.y - ConBorder),
        IM_COL32(red, green, blue, 255),
        ConRounding - 1.0f);
    drawList->AddRect(
        minimum,
        maximum,
        IM_COL32(25, 25, 25, 230),
        ConRounding,
        1.0f);
}

}
