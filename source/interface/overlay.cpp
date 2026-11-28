#include "interface/interface.h"
#include "interface/warning.h"
#include "interface/hint.h"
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

namespace Strokora::Ui::Overlay {

using namespace Strokora::Game::Capabilities;
namespace {

constexpr char ConLayerSelectorWindow[] = "##StrokoraLayers";
constexpr char ConLayerSelectorTitle[] = "图层控制台";
constexpr char ConHiddenLayerDrawWarning[] =
    "无法在已隐藏的图层上绘画";
constexpr float ConMinimumNativeSelectorWidth = 280.0f;
constexpr float ConDefaultNativeSelectorHeightRatio = 16839.0f / 65535.0f;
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
    bool isVisible) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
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
        IM_COL32(255, 255, 255, 255),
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

void drawTrashIcon(
    const IconItemState& item,
    bool isArmed) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();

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
    const ImU32 color =
        isArmed
        ? IM_COL32(224, 46, 40, 255)
        : IM_COL32(24, 30, 32, 255);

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

void drawLayerSpacing() {
    const float targetHeight = std::max(
        ConMinimumLayerRowSpacing,
        ImGui::GetStyle().ItemSpacing.y * 1.15f);
    ImGui::Dummy(
        {
            std::max(
                1.0f,
                ImGui::GetContentRegionAvail().x),
            targetHeight,
        });
}

}

void LayerOverlayService::onOverlayFrame() noexcept {
    if (ImGui::GetCurrentContext() == nullptr ||
        !_isCancelInteractionPending.exchange(
            false, std::memory_order_acq_rel)) {
        return;
    }

    cancelLayerSelectorImGuiInteraction();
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
    if (_layerLayoutVersion != frame.layout) {
        _layerLayoutVersion = frame.layout;
        _isCancelInteractionPending.store(true, std::memory_order_release);
    }
    onOverlayFrame();
    const double currentTime = ImGui::GetTime();
    if (!model.isDrawingAvailable ||
        model.isSelectedLayerVisible) {
        _warningFrameVersion = model.hiddenDrawWarningSequence;
        _hiddenLayerDrawWarningUntil.store(
            0.0, std::memory_order_release);
    } else if (model.hiddenDrawWarningSequence != 0 && model.hiddenDrawWarningSequence != _warningFrameVersion) {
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
    applyLayerSelectorGeometryRequest();
    const bool isPrimaryPointerDown =
        ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!isPrimaryPointerDown) {
        _isSuppressInteractionUntilRelease = false;
    }

    if (!model.isVisible || !model.isDrawingAvailable || !frame.inputAvailable) {
        LayerHint::render(model, Strokora::Ui::Theme::palette().primary);
        cancelLayerSelectorImGuiInteraction();
        _armedClearLayerId = 0;
            _isSuppressInteractionUntilRelease =
            isPrimaryPointerDown;
        _isRestoreSelectorGeometryPending =
            _isSelectorGeometryKnown;
        _exchange.clearBounds(frame);
        return command;
    }

    const ImGuiStyle& baseStyle = ImGui::GetStyle();
    const ImVec2 compactWindowPadding{
        std::max(10.0f, baseStyle.WindowPadding.x * 0.625f),
        std::max(10.0f, baseStyle.WindowPadding.y * 0.625f)};
    const ImVec2 compactFramePadding{
        std::max(7.0f, baseStyle.FramePadding.x * 0.58f),
        std::max(4.0f, baseStyle.FramePadding.y * 0.58f)};
    const ImVec2 compactItemSpacing{
        std::max(8.0f, baseStyle.ItemSpacing.x * 0.67f),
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
    const float minimumLayerNameWidth =
        std::max(
            88.0f,
            ImGui::CalcTextSize("图层 16").x + 16.0f);
    const float minimumRowContentWidth =
        minimumSelectorFrameHeight +
        minimumLayerButtonWidth +
        selectorStyle.ItemSpacing.x * 2.0f +
        minimumLayerNameWidth;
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
        std::max({
            ConMinimumNativeSelectorWidth,
            minimumRowContentWidth +
                selectorStyle.WindowPadding.x * 2.0f,
            minimumHeaderWidth});
    const float nativeIconSize = std::max(ConMinimumLayerControlSize,
        minimumSelectorFrameHeight * 0.9f);
    const float nativeRowHeight = nativeIconSize + std::max(6.5f, selectorStyle.FramePadding.y * 0.65f) * 2.0f;
    const float nativeGap = std::max(ConMinimumLayerRowSpacing, selectorStyle.ItemSpacing.y * 1.15f);
    const bool nativeFeedback = !model.status.empty();
    const float nativeFeedbackHeight = nativeFeedback
        ? ImGui::CalcTextSize(model.status.c_str(),
            nullptr, false, scaledMinimumSelectorWidth - compactWindowPadding.x * 2.0f).y + selectorStyle.ItemSpacing.y
        : 0.0f;
    const float minimumSelectorHeight = compactWindowPadding.y * 2.0f + nativeRowHeight * 3.0f + nativeGap * 4.0f +
        ConSelectorResizeGripSize + minimumHeaderHeight + nativeFeedbackHeight;
    const float defaultSelectorHeight =
        std::max(
            minimumSelectorHeight,
            std::min(
                std::round(io.DisplaySize.y * ConDefaultNativeSelectorHeightRatio),
                io.DisplaySize.y - 32.0f));
    const bool shouldForceSelectorGeometry =
        _isForceSelectorGeometryPending;
    const bool shouldRestoreSelectorGeometry =
        _isRestoreSelectorGeometryPending &&
        _isSelectorGeometryKnown;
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
                    scaledMinimumSelectorWidth,
                    defaultSelectorHeight,
                },
                ImGuiCond_Always);
        } else {
            constexpr float ConCoordinateMaximum =
                static_cast<float>(
                    std::numeric_limits<std::uint16_t>::max());
            ImGui::SetNextWindowPos(
                {
                    std::round(io.DisplaySize.x *
                        _forcedPositionX / ConCoordinateMaximum),
                    std::round(io.DisplaySize.y *
                        _forcedPositionY / ConCoordinateMaximum),
                },
                ImGuiCond_Always);
            ImGui::SetNextWindowSize(
                {
                    std::round(io.DisplaySize.x *
                        _forcedWidth / ConCoordinateMaximum),
                    std::round(io.DisplaySize.y *
                        _forcedHeight / ConCoordinateMaximum),
                },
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
                scaledMinimumSelectorWidth,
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
    const bool canManipulatePointerWindow =
        !_isSuppressInteractionUntilRelease;
    const ImGuiWindowFlags flags =
        layerSelectorWindowFlags(
            canManipulatePointerWindow);
    if (!ImGui::Begin(ConLayerSelectorWindow, nullptr, flags)) {
        cancelLayerSelectorImGuiInteraction();
            _exchange.clearBounds(frame);
        ImGui::End();
        ImGui::PopStyleVar(3);
        return command;
    }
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
    float footerHeight = ConSelectorResizeGripSize;
    if (showStatus) {
        footerHeight += ImGui::CalcTextSize(model.status.c_str(),
            nullptr, false, ImGui::GetContentRegionAvail().x).y + ImGui::GetStyle().ItemSpacing.y;
    }
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        ImVec2(
            0.0f,
            0.0f));
    ImGui::BeginChild(
        "##StrokoraLayerListFrame",
        {0.0f, -footerHeight},
        (ImGuiChildFlags_None) |
            ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        ImVec2(0.0f, 0.0f));
    ImGui::BeginChild(
        "##StrokoraLayerList",
        {0.0f, 0.0f},
        ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    const float listItemSpacingX =
        ImGui::GetStyle().ItemSpacing.x;
    const float iconSize = std::max(
        ConMinimumLayerControlSize,
        ImGui::GetFrameHeight() * 0.9f);
    const float rowPaddingY = std::max(
        6.5f,
        ImGui::GetStyle().FramePadding.y * 0.65f);
    const float rowPaddingX = std::max(
        7.0f,
        ImGui::GetStyle().WindowPadding.x * 0.7f);
    const float rowHeight =
        iconSize + rowPaddingY * 2.0f;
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
        drawLayerSpacing();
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
            ImGuiWindowFlags_NoScrollbar |
                ImGuiWindowFlags_NoScrollWithMouse);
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
            const bool canDelete = model.isDrawingAvailable;
            const float nameGap = itemGap;
            const float lastLeadingControlRight = rowCursor.x + iconSize;
            const float deleteControlLeft = rowCursor.x + contentWidth - buttonWidth;
            const float labelMinimumX = lastLeadingControlRight + nameGap;
            const float labelMaximumX = deleteControlLeft - nameGap;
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
            if (isNamePressed) {
                command.type =
                    LayerCommandType::Select;
                command.layerId = layer.id;
                _armedClearLayerId = 0;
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
                        LayerCommandType::Clear;
                    command.layerId = layer.id;
                    _armedClearLayerId = 0;
                } else {
                    _armedClearLayerId = layer.id;
                }
            }
            if (deleteItem.isHovered && isDeleteArmed) {
                ImGui::SetTooltip(
                    "再次点击清空此图层");
            }
        }
        ImGui::EndChild();

        ImGui::PopID();
    }

    if (!model.layers.empty())
        drawLayerSpacing();
    ImGui::PopStyleVar();

    ImGui::EndChild();
    ImGui::EndChild();

    if (showStatus) {
        ImGui::PushStyleColor(ImGuiCol_Text,
            model.hasStatusError ? Theme::palette().bad : model.status == ConHiddenLayerMessage
                ? ImVec4(0.92f, 0.36f, 0.30f, 1.0f) : Theme::palette().onSurfaceMuted);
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

    publishLayerSelectorBounds(
        frame, selectorPosition.x,
        selectorPosition.y,
        selectorPosition.x + selectorSize.x,
        selectorPosition.y + selectorSize.y);
    ImGui::End();
    ImGui::PopStyleVar(3);
    command = _exchange.bind(frame, command);

    return command;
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
    std::uint16_t normalizedHeight) noexcept {
    _exchange.invalidateLayout();
    {
        std::lock_guard<std::mutex> lock(_geometryMutex);
        auto& profile = _geometryProfile;
        profile = {normalizedWidth != 0 && normalizedHeight != 0, true, false,
            normalizedX, normalizedY, normalizedWidth, normalizedHeight};
    }
    _isCancelInteractionPending.store(true, std::memory_order_release);
}

void LayerOverlayService::resetLayerSelectorGeometry() noexcept {
    _exchange.invalidateLayout();
    {
        std::lock_guard<std::mutex> lock(_geometryMutex);
        _geometryProfile = {};
        _geometryProfile.restorePending = true;
    }
    _isCancelInteractionPending.store(true, std::memory_order_release);
}

bool LayerOverlayService::consumeLayerSelectorGeometry(std::uint16_t& normalizedX, std::uint16_t& normalizedY,
    std::uint16_t& normalizedWidth, std::uint16_t& normalizedHeight) noexcept {
    std::lock_guard<std::mutex> lock(_geometryMutex);
    auto& profile = _geometryProfile;
    if (profile.savePending) {
        normalizedX=profile.x;normalizedY=profile.y;normalizedWidth=profile.width;normalizedHeight=profile.height;
        profile.savePending=false;return true;
    }
    return false;
}

void LayerOverlayService::applyLayerSelectorGeometryRequest() noexcept {
    std::lock_guard<std::mutex> lock(_geometryMutex);
    auto& profile = _geometryProfile;
    if (!profile.restorePending) return;
    _isForceSelectorGeometryPending = true;
    _isForceSelectorGeometryCentered = !profile.valid;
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
    auto& profile = _geometryProfile;
    if (profile.restorePending) return;
    profile.x = normalizedX; profile.y = normalizedY;
    profile.width = normalizedWidth; profile.height = normalizedHeight;
    profile.valid = true;
    profile.savePending = true;
}

bool LayerOverlayService::isLayerSelectorActive() const noexcept { return _exchange.isActive(); }

bool LayerOverlayService::isLayerSelectorHit(float x, float y) const noexcept { return _exchange.isHit(x, y); }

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
