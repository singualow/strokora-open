#include "interface/interface.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cstdio>
#include <vector>

namespace Strokora::Ui::Theme {
namespace {
float currentDpiScale = 1.0f;
ImFont* currentShortcutFont = nullptr;

ImVec2 scaleExplicitSize(ImVec2 size) {
    if (size.x > 0.0f) size.x = dp(size.x);
    if (size.y > 0.0f) size.y = dp(size.y);
    return size;
}
}

void setDpiScale(float scale) {
    currentDpiScale = std::max(1.0f, std::min(scale, 3.0f));
}

float dpiScale() {
    return currentDpiScale;
}

float dp(float value) {
    return value * currentDpiScale;
}

ImVec2 dp(ImVec2 value) {
    return {dp(value.x), dp(value.y)};
}

FontScope::FontScope(float logicalSize) {
    const auto& style = ImGui::GetStyle();
    float inheritedScale = style.FontScaleMain * style.FontScaleDpi * ImGui::GetCurrentWindowRead()->FontWindowScale;
#ifndef IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    inheritedScale *= ImGui::GetIO().FontGlobalScale * ImGui::GetFont()->Scale;
#endif
    ImGui::PushFont(nullptr, dp(logicalSize) / inheritedScale);
}

FontScope::~FontScope() { ImGui::PopFont(); }

void setShortcutFont(ImFont* font) {
    currentShortcutFont = font;
}

ImFont* shortcutFont() {
    return currentShortcutFont ? currentShortcutFont : ImGui::GetFont();
}

void apply() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.DisabledAlpha = ConDisabledAlpha;
    s.WindowPadding     = ImVec2(ConSpacingLarge, ConSpacingLarge);
    s.FramePadding      = ImVec2(ConSpacingMedium, ConSpacingSmall);
    s.ItemSpacing       = ImVec2(ConSpacingMedium, ConSpacingSmall);
    s.ItemInnerSpacing  = ImVec2(ConSpacingSmall, ConSpacingExtraSmall);
    s.WindowRounding    = ConRadiusExtraLarge;
    s.FrameRounding     = ConRadiusMedium;
    s.GrabRounding      = 99.0f;
    s.TabRounding       = ConRadiusSmall;
    s.ChildRounding     = ConRadiusMedium;
    s.PopupRounding     = ConRadiusMedium;
    s.ScrollbarRounding = 99.0f;
    s.ScrollbarSize     = 10.0f;
    s.GrabMinSize       = 10.0f;
    s.WindowBorderSize  = 1.0f;
    s.FrameBorderSize   = 0.0f;
    s.ChildBorderSize   = 1.0f;
    s.ScaleAllSizes(currentDpiScale);

    applyColors();
}

void applyColors() {
    auto& s = ImGui::GetStyle();
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]            = palette().surfaceBackground;
    c[ImGuiCol_ChildBg]             = {0,0,0,0};
    c[ImGuiCol_PopupBg]             = palette().popupBackground;
    c[ImGuiCol_Border]              = palette().outline;
    c[ImGuiCol_Header]              = palette().primarySoft;
    c[ImGuiCol_HeaderHovered]       = palette().surfaceContainerHigh;
    c[ImGuiCol_HeaderActive]        = palette().surfaceContainerHighest;
    c[ImGuiCol_Button]              = palette().surfaceContainer;
    c[ImGuiCol_ButtonHovered]       = palette().surfaceContainerHigh;
    c[ImGuiCol_ButtonActive]        = palette().surfaceContainerHighest;
    c[ImGuiCol_FrameBg]             = palette().surfaceContainerLow;
    c[ImGuiCol_FrameBgHovered]      = palette().surfaceContainer;
    c[ImGuiCol_FrameBgActive]       = palette().surfaceContainerHigh;
    c[ImGuiCol_TitleBg]             = palette().surface;
    c[ImGuiCol_TitleBgActive]       = palette().surface;
    c[ImGuiCol_SliderGrab]          = palette().primary;
    c[ImGuiCol_SliderGrabActive]    = palette().primaryHover;
    c[ImGuiCol_CheckMark]           = palette().primary;
    c[ImGuiCol_Separator]           = palette().outline;
    c[ImGuiCol_ScrollbarBg]         = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab]       = palette().surfaceContainerHighest;
    c[ImGuiCol_ScrollbarGrabHovered]= palette().surfaceContainerHighest;
    c[ImGuiCol_ScrollbarGrabActive] = palette().primary;
    c[ImGuiCol_Text]                = palette().onSurface;
    c[ImGuiCol_TextDisabled]        = palette().onSurfaceMuted;
    c[ImGuiCol_ResizeGrip]          = {palette().primary.x, palette().primary.y, palette().primary.z, 0.15f};
    c[ImGuiCol_ResizeGripHovered]   = {palette().primary.x, palette().primary.y, palette().primary.z, 0.35f};
    c[ImGuiCol_ResizeGripActive]    = palette().primary;
    c[ImGuiCol_TableHeaderBg]       = palette().surfaceContainerLow;
    c[ImGuiCol_TableBorderStrong]   = palette().outline;
    c[ImGuiCol_TableBorderLight]    = palette().outlineVariant;
    c[ImGuiCol_NavHighlight]        = palette().primary;
    static const ImVec4 defaultSelection = ImGuiStyle().Colors[ImGuiCol_TextSelectedBg];
    c[ImGuiCol_TextSelectedBg]      = defaultSelection;
}

void glassSheen(ImDrawList& draw, ImVec2 minimum, ImVec2 maximum,
        float radius, float hover, bool held, float lighting) {
    const float height = maximum.y - minimum.y;
    if (maximum.x <= minimum.x || height <= 0) return;
    hover = std::clamp(hover, 0.0f, 1.0f);
    const float reflection = std::clamp(lighting, 0.0f, 1.0f);
    const int start = draw.VtxBuffer.Size;
    draw.AddRectFilled(minimum, maximum, ImGui::GetColorU32(ImVec4{1, 1, 1, 1}), radius);
    const float shine = held ? 0.04f : 0.18f + hover * 0.12f;
    for (int index = start; index < draw.VtxBuffer.Size; ++index) {
        auto& vertex = draw.VtxBuffer[index];
        const float y = std::clamp((vertex.pos.y - minimum.y) / height, 0.0f, 1.0f);
        const float originalAlpha = static_cast<float>((vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) / 255;
        const float alpha = originalAlpha * (shine * (1 - y) + 0.015f * y) * reflection;
        vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha * 255) << IM_COL32_A_SHIFT);
    }
    const float inset = std::max(1.0f, dp(1.0f));
    const int edge = draw.VtxBuffer.Size;
    draw.AddRect({minimum.x + inset, minimum.y + inset}, {maximum.x - inset, maximum.y - inset},
        ImGui::GetColorU32(ImVec4{1, 1, 1, 0.68f * reflection}), std::max(0.0f, radius - inset), inset);
    const ImVec2 pointer = ImGui::GetIO().MousePos;
    for (int index = edge; index < draw.VtxBuffer.Size; ++index) {
        auto& vertex = draw.VtxBuffer[index];
        const float y = std::clamp((vertex.pos.y - minimum.y) / height, 0.0f, 1.0f);
        const float proximity = std::max(0.0f, 1.0f - std::abs(vertex.pos.x - pointer.x) / dp(100));
        const float alpha = static_cast<float>((vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) / 255;
        vertex.col = ImGui::ColorConvertFloat4ToU32({1.0f - y * 0.18f, 1.0f - y * 0.10f, 1,
            alpha * (0.9f - y * 0.65f + hover * proximity * 0.30f)});
    }
}

bool toggle(
        const char* id, bool* isEnabled, ImVec4 onColor) {
    float dt = ImGui::GetIO().DeltaTime;
    auto& knob = Strokora::Ui::Animation::channel(std::string("t.k.") + id, *isEnabled ? 1.0f : 0.0f, 0.08f);
    auto& track = Strokora::Ui::Animation::channel(std::string("t.t.") + id, *isEnabled ? 1.0f : 0.0f, 0.10f);
    float kt = knob.step(*isEnabled ? 1.0f : 0.0f, dt);
    float tt = track.step(*isEnabled ? 1.0f : 0.0f, dt);

    const float w = dp(ConToggleWidth);
    const float h = dp(ConToggleHeight);
    const float kr = h * 0.5f - dp(3.0f);
    const float kp = dp(3.0f);
    ImGui::PushID(id);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    bool isPressed = ImGui::InvisibleButton("##t", {w, h});
    if (isPressed) *isEnabled = !(*isEnabled);
    bool isHovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 trackOff = palette().toggleOff;
    ImVec4 trackOn = onColor;
    ImVec4 trackColor = {
        trackOff.x + (trackOn.x - trackOff.x) * tt,
        trackOff.y + (trackOn.y - trackOff.y) * tt,
        trackOff.z + (trackOn.z - trackOff.z) * tt,
        1.0f
    };
    dl->AddRectFilled(cur, {cur.x+w, cur.y+h},
                      ImGui::GetColorU32(trackColor), h*0.5f);
    glassSheen(*dl, cur, {cur.x + w, cur.y + h}, h * 0.5f, isHovered ? 1.0f : 0.0f, ImGui::IsItemActive());
    float kx = cur.x + kp + kr + kt * (w - 2*kp - 2*kr);
    float ky = cur.y + h * 0.5f;
    dl->AddCircleFilled(
        {kx, ky + dp(1.5f)},
        kr + dp(1.0f),
        ImGui::ColorConvertFloat4ToU32(
            ImVec4{0.10f, 0.16f, 0.18f, 0.12f}));
    const float stretch = ImGui::IsItemActive() ? dp(1.5f) : 0;
    dl->AddRectFilled({kx - kr - stretch, ky - kr}, {kx + kr + stretch, ky + kr},
        ImGui::GetColorU32(
            isHovered ? ImVec4{1,1,1,1} : palette().toggleKnob), kr);
    ImGui::PopID();
    return isPressed;
}

void ActionFeedback::requested(bool accepted, std::uint64_t previousCompletion) {
    retryAfter = ImGui::GetTime() + 0.3;
    awaiting = accepted;
    completion = previousCompletion;
}

bool ActionFeedback::update(bool ready, std::uint64_t currentCompletion, bool succeeded) {
    if (!ready) {
        awaiting = false;
        successUntil = blockedUntil = 0;
        check.snapTo(0);
    }
    if (!awaiting || currentCompletion == completion) return false;
    awaiting = false;
    if (succeeded) {
        successUntil = ImGui::GetTime() + 1.0;
        blockedUntil = successUntil + 0.5;
    }
    return true;
}

bool actionButton(const char* label, ActionFeedback& action, bool ready, bool pending, bool primary) {
    const double now = ImGui::GetTime();
    const bool successLocked = now < action.blockedUntil;
    const bool disabled = !ready || pending || action.awaiting || successLocked || now < action.retryAfter;
    const ImVec2 size{ImGui::GetContentRegionAvail().x, dp(40.0f)};
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    ImGui::BeginDisabled(disabled);
    const bool pressed = ImGui::InvisibleButton("##b", size, ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const bool held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    ImGui::PopID();
    const float dt = ImGui::GetIO().DeltaTime;
    action.check.setHalfLife(0.055f);
    const float feedback = action.check.step(now < action.successUntil ? 1.0f : 0.0f, dt);
    action.hover.setHalfLife(0.08f);
    const float hover = action.hover.step(hovered ? 1.0f : 0.0f, dt);
    ImVec4 fill = primary ? ImLerp(palette().actionBackground, palette().actionHover, hover) :
        ImLerp(palette().surfaceContainerLow, palette().primarySoft, hover);
    fill = ImLerp(fill, palette().primarySoft, feedback);
    const bool unavailable = !ready || (pending && !action.awaiting && !successLocked);
    const float alpha = ImGui::GetStyle().Alpha * (unavailable ? ConDisabledAlpha : 1.0f);
    fill.w = alpha * (primary ? 0.86f : 0.60f + hover * 0.16f);
    auto* draw = ImGui::GetWindowDrawList();
    const float inset = held ? dp(1) : 0;
    const ImVec2 minimum{pos.x + inset, pos.y + inset}, maximum{pos.x + size.x - inset, pos.y + size.y - inset};
    const float radius = dp(16);
    draw->AddRectFilled(minimum, maximum, ImGui::ColorConvertFloat4ToU32(fill), radius);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    draw->AddRect(minimum, maximum, ImGui::GetColorU32(palette().windowOutline), radius, dp(1));
    glassSheen(*draw, minimum, maximum, radius, disabled ? 0 : hover, held);
    ImGui::PopStyleVar();
    const ImVec2 text = ImGui::CalcTextSize(label);
    ImVec4 textColor = primary || hover > 0.01f ? palette().primaryHover : palette().onSurfaceVariant;
    textColor.w = alpha * (std::max)(0.0f, 1.0f - feedback * 3.0f);
    draw->AddText({pos.x + (size.x - text.x) * 0.5f, pos.y + (size.y - text.y) * 0.5f},
        ImGui::ColorConvertFloat4ToU32(textColor), label);
    const float checkProgress = (std::max)(0.0f, (feedback - 0.35f) / 0.65f);
    if (checkProgress > 0.01f) {
        const ImVec2 center{pos.x + size.x * 0.5f, pos.y + size.y * 0.5f};
        const ImVec2 a{center.x - dp(9.0f), center.y}, b{center.x - dp(2.0f), center.y + dp(7.0f)},
            c{center.x + dp(11.0f), center.y - dp(8.0f)};
        ImVec4 check = palette().good; check.w *= alpha * checkProgress;
        draw->PathLineTo(a);
        draw->PathLineTo(ImLerp(a, b, (std::min)(1.0f, checkProgress * 2.0f)));
        if (checkProgress > 0.5f) draw->PathLineTo(ImLerp(b, c, checkProgress * 2.0f - 1.0f));
        draw->PathStroke(ImGui::ColorConvertFloat4ToU32(check), 0, dp(3.0f));
    }
    return pressed;
}

bool primaryButton(const char* label, ImVec2 size) {
    float dt = ImGui::GetIO().DeltaTime;
    auto& ch = Strokora::Ui::Animation::channel(std::string("pb.") + label, 0.0f, 0.08f);
    size = scaleExplicitSize(size);
    ImGui::PushID(label);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    if (size.x < 0) size.x = ImGui::GetContentRegionAvail().x;
    else if (size.x == 0) size.x = ImGui::CalcTextSize(label).x + dp(ConSpacingExtraLarge * 2);
    if (size.y <= 0) size.y = dp(36.0f);
    bool isPressed = ImGui::InvisibleButton("##b", size);
    bool isHovered = ImGui::IsItemHovered();
    bool isHeld = ImGui::IsItemActive();
    float ht = ch.step(isHovered ? 1.0f : 0.0f, dt);
    ImVec4 fill = {
        palette().actionBackground.x + (palette().actionHover.x - palette().actionBackground.x) * ht,
        palette().actionBackground.y + (palette().actionHover.y - palette().actionBackground.y) * ht,
        palette().actionBackground.z + (palette().actionHover.z - palette().actionBackground.z) * ht,
        0.86f
    };
    if (isHeld) {
        fill.x *= 0.92f;
        fill.y *= 0.92f;
        fill.z *= 0.92f;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float inset = isHeld ? dp(1) : 0;
    const ImVec2 minimum{cur.x + inset, cur.y + inset}, maximum{cur.x + size.x - inset, cur.y + size.y - inset};
    const float radius = std::min(dp(16), size.y * 0.5f);
    dl->AddRectFilled(minimum, maximum, ImGui::GetColorU32(fill), radius);
    dl->AddRect(minimum, maximum, ImGui::GetColorU32(palette().windowOutline), radius, dp(1.0f));
    glassSheen(*dl, minimum, maximum, radius, ht, isHeld);
    ImVec2 tsz = ImGui::CalcTextSize(label);
    dl->AddText({cur.x+(size.x-tsz.x)*0.5f, cur.y+(size.y-tsz.y)*0.5f},
                ImGui::GetColorU32(palette().primaryHover), label);
    ImGui::PopID();
    return isPressed;
}

bool ghostButton(const char* label, ImVec2 size) {
    float dt = ImGui::GetIO().DeltaTime;
    auto& ch = Strokora::Ui::Animation::channel(std::string("gb.") + label, 0.0f, 0.08f);
    size = scaleExplicitSize(size);
    ImGui::PushID(label);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    if (size.x < 0) size.x = ImGui::GetContentRegionAvail().x;
    else if (size.x == 0) size.x = ImGui::CalcTextSize(label).x + dp(ConSpacingExtraLarge * 2);
    if (size.y <= 0) size.y = dp(36.0f);
    bool isPressed = ImGui::InvisibleButton("##b", size);
    bool isHovered = ImGui::IsItemHovered();
    const bool isHeld = ImGui::IsItemActive();
    float ht = ch.step(isHovered ? 1.0f : 0.0f, dt);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bg = {
        palette().surfaceContainerLow.x + (palette().primarySoft.x - palette().surfaceContainerLow.x) * ht,
        palette().surfaceContainerLow.y + (palette().primarySoft.y - palette().surfaceContainerLow.y) * ht,
        palette().surfaceContainerLow.z + (palette().primarySoft.z - palette().surfaceContainerLow.z) * ht,
        0.60f + ht * 0.16f
    };
    const float inset = isHeld ? dp(1) : 0;
    const ImVec2 minimum{cur.x + inset, cur.y + inset}, maximum{cur.x + size.x - inset, cur.y + size.y - inset};
    const float radius = std::min(dp(16), size.y * 0.5f);
    dl->AddRectFilled(minimum, maximum, ImGui::GetColorU32(bg), radius);
    dl->AddRect(minimum, maximum, ImGui::GetColorU32(palette().windowOutline), radius, dp(1.0f));
    glassSheen(*dl, minimum, maximum, radius, ht, isHeld);
    ImVec2 tsz = ImGui::CalcTextSize(label);
    ImVec4 textColor = ht > 0.01f ? palette().primaryHover : palette().onSurfaceVariant;
    dl->AddText({cur.x+(size.x-tsz.x)*0.5f, cur.y+(size.y-tsz.y)*0.5f},
                ImGui::GetColorU32(textColor), label);
    ImGui::PopID();
    return isPressed;
}

bool shortcutButton(const char* label, ImVec2 size, bool isSelected) {
    float dt = ImGui::GetIO().DeltaTime;
    auto& ch = Strokora::Ui::Animation::channel(
        std::string("sb.") + label, 0.0f, 0.08f);
    size = scaleExplicitSize(size);
    ImGui::PushID(label);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    if (size.x < 0)
        size.x = ImGui::GetContentRegionAvail().x;
    else if (size.x == 0)
        size.x = ImGui::CalcTextSize(label).x +
            dp(ConSpacingExtraLarge * 2);
    if (size.y <= 0)
        size.y = dp(36.0f);
    const bool isPressed = ImGui::InvisibleButton("##b", size);
    const bool isHovered = ImGui::IsItemHovered();
    const float ht = ch.step(isHovered ? 1.0f : 0.0f, dt);
    const ImVec4 baseBackground =
        isSelected ? palette().shortcutSoft : palette().primarySoft;
    const ImVec4 hoverBackground =
        isSelected
        ? ImVec4{1.000f, 0.875f, 0.855f, 1.00f}
        : palette().surfaceContainerHigh;
    const ImVec4 accent = isSelected ? palette().shortcutText : palette().primary;
    const ImVec4 background{
        baseBackground.x +
            (hoverBackground.x - baseBackground.x) * ht,
        baseBackground.y +
            (hoverBackground.y - baseBackground.y) * ht,
        baseBackground.z +
            (hoverBackground.z - baseBackground.z) * ht,
        1.0f,
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(
        cur,
        {cur.x + size.x, cur.y + size.y},
        ImGui::ColorConvertFloat4ToU32(background),
        dp(ConRadiusMedium));
    dl->AddRect(
        cur,
        {cur.x + size.x, cur.y + size.y},
        ImGui::ColorConvertFloat4ToU32(
            ImVec4{
                accent.x,
                accent.y,
                accent.z,
                0.45f + ht * 0.35f}),
        dp(ConRadiusMedium),
        dp(1.0f));
    glassSheen(*dl, cur, {cur.x + size.x, cur.y + size.y}, dp(ConRadiusMedium), ht, ImGui::IsItemActive());
    ImFont* font = shortcutFont();
    const float fontSize = ImGui::GetFontSize();
    const ImVec2 textSize = font->CalcTextSizeA(
        fontSize, FLT_MAX, 0.0f, label);
    dl->AddText(
        font,
        fontSize,
        {cur.x + (size.x - textSize.x) * 0.5f,
         cur.y + (size.y - textSize.y) * 0.5f},
        ImGui::ColorConvertFloat4ToU32(
            isSelected ? palette().shortcutText : palette().primaryHover),
        label);
    ImGui::PopID();
    return isPressed;
}

bool dangerButton(const char* label, ImVec2 size) {
    float dt = ImGui::GetIO().DeltaTime;
    auto& ch = Strokora::Ui::Animation::channel(std::string("db.") + label, 0.0f, 0.08f);
    size = scaleExplicitSize(size);
    ImGui::PushID(label);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    if (size.x < 0) size.x = ImGui::GetContentRegionAvail().x;
    else if (size.x == 0) size.x = ImGui::CalcTextSize(label).x + dp(ConSpacingExtraLarge * 2);
    if (size.y <= 0) size.y = dp(36.0f);
    bool isPressed = ImGui::InvisibleButton("##b", size);
    bool isHovered = ImGui::IsItemHovered();
    float ht = ch.step(isHovered ? 1.0f : 0.0f, dt);
    float alpha = 0.08f + ht * 0.12f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cur, {cur.x+size.x, cur.y+size.y}, ImGui::ColorConvertFloat4ToU32({palette().bad.x,palette().bad.y,palette().bad.z,alpha}), dp(ConRadiusMedium));
    dl->AddRect(cur, {cur.x+size.x, cur.y+size.y}, ImGui::ColorConvertFloat4ToU32({palette().bad.x,palette().bad.y,palette().bad.z,0.4f+ht*0.3f}), dp(ConRadiusMedium), dp(1.0f));
    ImVec2 tsz = ImGui::CalcTextSize(label);
    dl->AddText({cur.x+(size.x-tsz.x)*0.5f, cur.y+(size.y-tsz.y)*0.5f}, ImGui::ColorConvertFloat4ToU32({palette().bad.x,palette().bad.y,palette().bad.z,0.8f+ht*0.2f}), label);
    ImGui::PopID();
    return isPressed;
}

void statusPill(const char* text, ImVec4 color) {
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImVec2 tsz = ImGui::CalcTextSize(text);
    float pad = dp(8.0f);
    float h = tsz.y + dp(6.0f);
    float dot = dp(6.0f);
    float w = tsz.x + pad * 2 + dot + dp(5.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cur, {cur.x+w, cur.y+h}, ImGui::ColorConvertFloat4ToU32({color.x, color.y, color.z, 0.15f}), dp(99.0f));
    dl->AddCircleFilled({cur.x + pad + dot * 0.5f, cur.y + h * 0.5f},
                        dot * 0.5f, ImGui::ColorConvertFloat4ToU32(color));
    dl->AddText({cur.x+pad+dot+dp(5.0f),
                 cur.y + (h - tsz.y) * 0.5f},
                ImGui::ColorConvertFloat4ToU32(color), text);
    ImGui::Dummy({w, h});
}

void beginCard(
        const char* id,
        ImVec2 size,
        ImGuiWindowFlags flags,
        ImVec2 padding) {
    if (size.x > 0.0f)
        size.x = dp(size.x);
    else if (size.x == 0.0f)
        size.x = ImGui::GetContentRegionAvail().x;

    ImGuiChildFlags childFlags =
        ImGuiChildFlags_Borders |
        ImGuiChildFlags_AlwaysUseWindowPadding;
    if (size.y > 0.0f)
        size.y = dp(size.y);
    else if (size.y == 0.0f)
        childFlags |= ImGuiChildFlags_AutoResizeY;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette().surface);
    ImGui::PushStyleColor(ImGuiCol_Border, palette().cardOutline);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, dp(ConRadiusLarge));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, dp(1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImTrunc(dp(padding)));
    ImGui::BeginChild(
        id, size, childFlags, flags | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void endCard(float itemSpacingY) {
    if (itemSpacingY >= 0.0f) {
        const ImVec2 spacing = ImGui::GetStyle().ItemSpacing;
        ImGui::PushStyleVar(
            ImGuiStyleVar_ItemSpacing,
            ImVec2{spacing.x, dp(itemSpacingY)});
    }
    ImGui::EndChild();
    if (itemSpacingY >= 0.0f)
        ImGui::PopStyleVar();
}

void cardHeader(const char* title) {
    ImGui::PushStyleColor(ImGuiCol_Text, palette().sectionText);
    {
        FontScope font(ConTextSection);
        ImGui::TextUnformatted(title);
    }
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

void mutedText(const char* text) {
    PanelWidgets::wrappedText({{text, palette().onSurfaceMuted}});
}

}


namespace Strokora::Ui::Notifications {
namespace {

constexpr float ConDurationMilliseconds = 3000.0f;

struct Toast {
    char message[256]{};
    float createdAt = 0.0f;
};

std::vector<Toast>& toasts() {
    static std::vector<Toast> values;
    return values;
}

}

void insert(const char* message) {
    Toast toast;
    std::snprintf(toast.message, sizeof(toast.message), "%s", message);
    toast.createdAt = static_cast<float>(ImGui::GetTime());
    toasts().push_back(toast);
}

void render() {
    auto& values = toasts();
    float verticalOffset = 30.0f;
    const float now = static_cast<float>(ImGui::GetTime());
    const ImVec2 viewportSize = ImGui::GetMainViewport()->Size;

    for (int index = static_cast<int>(values.size()) - 1;
         index >= 0;
         --index) {
        const float elapsedMilliseconds =
            (now - values[index].createdAt) * 1000.0f;
        if (elapsedMilliseconds > ConDurationMilliseconds) {
            values.erase(values.begin() + index);
            continue;
        }

        float alpha = 1.0f;
        if (elapsedMilliseconds >
            ConDurationMilliseconds - 500.0f) {
            alpha = (ConDurationMilliseconds -
                     elapsedMilliseconds) /
                500.0f;
        }
        if (elapsedMilliseconds < 300.0f)
            alpha = elapsedMilliseconds / 300.0f;

        const ImVec4 backgroundColor(0.91f, 0.98f, 0.94f, 0.98f * alpha);
        const ImVec4 textColor(0.12f, 0.55f, 0.36f, 1.0f);

        ImGui::SetNextWindowPos(
            ImVec2(viewportSize.x - 310.0f, verticalOffset),
            ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(300.0f, 0.0f));
        char windowId[32];
        std::snprintf(windowId, sizeof(windowId), "##toast%d", index);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(
            ImGuiStyleVar_WindowPadding,
            ImVec2(12.0f, 8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, backgroundColor);
        ImGui::PushStyleColor(
            ImGuiCol_Border,
            ImVec4(
                textColor.x,
                textColor.y,
                textColor.z,
                0.55f * alpha));
        ImGui::Begin(
            windowId,
            nullptr,
            ImGuiWindowFlags_NoDecoration |
                ImGuiWindowFlags_NoNav |
                ImGuiWindowFlags_NoFocusOnAppearing |
                ImGuiWindowFlags_NoInputs |
                ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::SetWindowFontScale(1.08f);
        const ImVec2 dotMinimum = ImGui::GetCursorScreenPos();
        constexpr float ConDotSlot = 16.0f;
        ImGui::Dummy(ImVec2(ConDotSlot, ImGui::GetTextLineHeight()));
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(
                dotMinimum.x + ConDotSlot * 0.5f,
                dotMinimum.y + ImGui::GetTextLineHeight() * 0.5f),
            4.0f,
            ImGui::ColorConvertFloat4ToU32(ImVec4(
                textColor.x,
                textColor.y,
                textColor.z,
                alpha)));
        ImGui::SameLine();
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            ImVec4(0.10f, 0.16f, 0.17f, 1.0f));
        ImGui::Text("%s", values[index].message);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);
        verticalOffset += ImGui::GetWindowHeight() + 6.0f;

        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
    }
}

}
