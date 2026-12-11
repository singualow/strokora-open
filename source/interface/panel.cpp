#include "interface/interface.h"
#include "interface/composite.h"

#include <cfloat>
#include "imgui_internal.h"

namespace Strokora::Ui::PanelWidgets {

bool parentBreadcrumb(ImVec2 position, const char* parent, const char* current) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float titleSize = Strokora::Ui::Theme::dp(Theme::ConTextPage);
    const char* separator = "›";
    const ImVec2 parentTextSize = font->CalcTextSizeA(
        titleSize, FLT_MAX, 0.0f, parent);
    const ImVec2 separatorTextSize = font->CalcTextSizeA(
        titleSize, FLT_MAX, 0.0f, separator);
    const ImVec2 currentTextSize = font->CalcTextSizeA(
        titleSize, FLT_MAX, 0.0f, current);
    const float headerHeight = std::max(
        parentTextSize.y,
        std::max(separatorTextSize.y, currentTextSize.y));
    const float headerCenterY = position.y + headerHeight * 0.5f;
    const float parentY =
        headerCenterY - parentTextSize.y * 0.5f;
    const float separatorY =
        headerCenterY - separatorTextSize.y * 0.5f;
    const float currentY =
        headerCenterY - currentTextSize.y * 0.5f;

    const float hitPadding = Strokora::Ui::Theme::dp(4.0f);
    ImGui::SetCursorScreenPos({
        position.x - hitPadding,
        position.y - hitPadding});
    ImGui::PushID("detail_parent_breadcrumb");
    if (ImGui::InvisibleButton(
            "##parent",
            {
                parentTextSize.x + hitPadding * 2.0f,
                headerHeight + hitPadding * 2.0f,
            })) {
        ImGui::PopID();
        return true;
    }
    const bool isParentHovered = ImGui::IsItemHovered();
    if (isParentHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopID();

    float textX = position.x;
    const ImVec4 parentColor = isParentHovered
        ? Strokora::Ui::Theme::palette().primary
        : Strokora::Ui::Theme::palette().primaryHover;
    drawList->AddText(
        font,
        titleSize,
        {textX, parentY},
        ImGui::ColorConvertFloat4ToU32(parentColor),
        parent);
    if (isParentHovered) {
        const float underlineY = parentY + parentTextSize.y +
            Strokora::Ui::Theme::dp(1.0f);
        drawList->AddLine(
            {textX, underlineY},
            {textX + parentTextSize.x, underlineY},
            ImGui::ColorConvertFloat4ToU32(
                Strokora::Ui::Theme::palette().primary),
            Strokora::Ui::Theme::dp(1.0f));
    }
    textX += parentTextSize.x +
        Strokora::Ui::Theme::dp(10.0f);
    drawList->AddText(
        font,
        titleSize,
        {textX, separatorY},
        ImGui::ColorConvertFloat4ToU32(
            Strokora::Ui::Theme::palette().onSurfaceMuted),
        separator);
    textX += separatorTextSize.x +
        Strokora::Ui::Theme::dp(10.0f);
    drawList->AddText(
        font,
        titleSize,
        {textX, currentY},
        ImGui::ColorConvertFloat4ToU32(
            Strokora::Ui::Theme::palette().onSurface),
        current);
    return false;
}

namespace {

ImVec2 layoutTextSpans(const TextSpans& spans, ImVec2 start, float width, bool paint, bool isHelp = false) {
    ImDrawList* drawList = paint ? ImGui::GetWindowDrawList() : nullptr;
    const float fontSize = ImGui::GetFontSize();
    const float lineHeight = std::round(fontSize * Theme::ConTextLineHeight);
    float x = start.x;
    float y = start.y;
    float maximumWidth = 0;
    const float textRight = start.x + width;
    int lineCount = 1;

    const auto newLine = [&] {
        maximumWidth = std::max(maximumWidth, x - start.x);
        x = start.x;
        y += lineHeight;
        ++lineCount;
    };
    for (const auto& span : spans) {
        ImFont* font = span.isStrong
            ? Strokora::Ui::Theme::shortcutFont()
            : ImGui::GetFont();
        const char* text = span.text.c_str();
        const std::size_t length = span.text.size();
        std::size_t offset = 0;
        while (offset < length) {
            const unsigned char lead =
                static_cast<unsigned char>(text[offset]);
            if (text[offset] == '\n') {
                newLine();
                ++offset;
                continue;
            }

            std::size_t tokenLength = 1;
            const bool isSpace = text[offset] == ' ';
            if (lead < 0x80 && !isSpace) {
                while (offset + tokenLength < length) {
                    const unsigned char next = static_cast<unsigned char>(
                        text[offset + tokenLength]);
                    if (next >= 0x80 || text[offset + tokenLength] == ' ' ||
                        text[offset + tokenLength] == '\n') {
                        break;
                    }
                    ++tokenLength;
                }
            } else if (lead >= 0xF0) {
                tokenLength = std::min<std::size_t>(4, length - offset);
            } else if (lead >= 0xE0) {
                tokenLength = std::min<std::size_t>(3, length - offset);
            } else if (lead >= 0xC0) {
                tokenLength = std::min<std::size_t>(2, length - offset);
            }

            const char* tokenBegin = text + offset;
            const char* tokenEnd = tokenBegin + tokenLength;
            float tokenWidth = font->CalcTextSizeA(
                fontSize, FLT_MAX, 0.0f, tokenBegin, tokenEnd).x;
            if (lead < 0x80 && tokenLength > 1 && tokenWidth > width) {
                tokenLength = 1;
                tokenEnd = tokenBegin + tokenLength;
                tokenWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, tokenBegin, tokenEnd).x;
            }
            if (x > start.x && x + tokenWidth > textRight) {
                newLine();
                if (isSpace) {
                    offset += tokenLength;
                    continue;
                }
            }
            if (!isSpace && paint) {
                const ImVec4 ink = isHelp
                    ? (span.isStrong ? Theme::palette().helpShortcut : Theme::palette().helpText)
                    : span.color;
                const ImU32 color = ImGui::GetColorU32(ink);
                drawList->AddText(
                    font,
                    fontSize,
                    {x, y},
                    color,
                    tokenBegin,
                    tokenEnd);
            }
            x += tokenWidth;
            offset += tokenLength;
        }
    }
    if (paint && ImGui::GetCurrentContext()->LogEnabled) {
        for (const auto& span : spans) ImGui::LogRenderedText(&start, span.text.c_str());
    }
    return {std::max(maximumWidth, x - start.x), lineHeight * (lineCount - 1) + fontSize};
}

void drawWrappedTextSpans(const TextSpans& spans, float textRight) {
    const auto start = ImGui::GetCursorScreenPos();
    ImGui::Dummy(layoutTextSpans(spans, start, std::max(1.0f, textRight - start.x), true));
}

bool drawHelp(const TextSpans& description, ImVec2 position, const char* id) {
    const float size = Theme::dp(22);
    ImGui::SetCursorScreenPos(position);
    ImGui::PushID(id);
    ImGui::InvisibleButton("##help", {size, size});
    const ImGuiID helpId = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const bool active = ImGui::IsItemActive();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 center{position.x + size * 0.5f, position.y + size * 0.5f};
    const ImU32 color = ImGui::GetColorU32(hovered ? Theme::palette().primary : Theme::palette().onSurfaceMuted);
    draw->AddCircle(center, Theme::dp(6.5f), color, 0, Theme::dp(1.2f));
    const float textSize = Theme::dp(11);
    const auto glyph = ImGui::GetFont()->CalcTextSizeA(textSize, FLT_MAX, 0, "i");
    draw->AddText(ImGui::GetFont(), textSize, {center.x - glyph.x * 0.5f, center.y - glyph.y * 0.5f}, color, "i");

    auto* storage = ImGui::GetStateStorage();
    const ImGuiID frameKey = ImGui::GetID("##help_frame");
    const ImGuiID dwellKey = ImGui::GetID("##help_dwell");
    const ImGuiID progressKey = ImGui::GetID("##help_progress");
    const int frame = ImGui::GetFrameCount();
    if (storage->GetInt(frameKey, -2) != frame - 1) {
        storage->SetFloat(dwellKey, 0);
        storage->SetFloat(progressKey, 0);
    }
    storage->SetInt(frameKey, frame);
    const float dt = ImGui::GetIO().DeltaTime;
    const float dwell = hovered ? std::min(0.12f, storage->GetFloat(dwellKey) + dt) : 0;
    storage->SetFloat(dwellKey, dwell);
    const float previous = storage->GetFloat(progressKey);
    const bool show = hovered && (dwell >= 0.12f || previous > 0);
    const float progress = std::clamp(previous + (show ? dt / 0.35f : -dt / 0.50f), 0.0f, 1.0f);
    storage->SetFloat(progressKey, progress);
    const float opacity = progress * progress * (3 - 2 * progress);
    const bool visible = opacity > 1.0f / 255.0f;
    if (visible) {
        const auto* viewport = ImGui::GetMainViewport();
        const ImVec2 padding = ImTrunc(Theme::dp({12, 8}));
        const float margin = Theme::dp(8);
        const float wrapWidth = std::max(1.0f, std::min(Theme::dp(520), viewport->Size.x - 2 * (padding.x + margin)));
        ImVec2 textExtent;
        {
            Theme::FontScope font(Theme::ConTextDescription);
            textExtent = layoutTextSpans(description, {0, 0}, wrapWidth, false);
        }
        const ImVec2 extent{std::ceil(textExtent.x) + padding.x * 2, std::ceil(textExtent.y) + padding.y * 2};
        const bool above = position.y - Theme::dp(5) - extent.y >= viewport->Pos.y + margin;
        ImVec2 anchor{center.x - extent.x * 0.5f,
            above ? position.y - extent.y - Theme::dp(5) : position.y + size + Theme::dp(5)};
        anchor.x = std::clamp(anchor.x, viewport->Pos.x + margin,
            std::max(viewport->Pos.x + margin, viewport->Pos.x + viewport->Size.x - margin - extent.x));
        anchor.y = std::clamp(anchor.y, viewport->Pos.y + margin,
            std::max(viewport->Pos.y + margin, viewport->Pos.y + viewport->Size.y - margin - extent.y));
        ImGui::SetNextWindowPos(ImTrunc(anchor));
        ImGui::SetNextWindowSize(extent);
        const float inheritedAlpha = ImGui::GetStyle().Alpha;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Theme::dp(7));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
        const std::string name = "##FeatureHelp_" + std::to_string(helpId);
        if (ImGui::Begin(name.c_str(), nullptr, ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing)) {
            auto& list = *ImGui::GetWindowDrawList();
            Composite::begin(list);
            const ImVec2 minimum = ImGui::GetWindowPos();
            list.AddRectFilled(minimum, {minimum.x + extent.x, minimum.y + extent.y},
                ImGui::GetColorU32(Theme::palette().helpBackground), Theme::dp(7));
            Theme::FontScope font(Theme::ConTextDescription);
            ImGui::Dummy(layoutTextSpans(description, ImGui::GetCursorScreenPos(), wrapWidth, true, true));
            const ImVec2 maximum{minimum.x + extent.x, minimum.y + extent.y};
            const ImVec2 origin{std::clamp(center.x, minimum.x, maximum.x), above ? maximum.y : minimum.y};
            const float remaining = 1.0f - progress;
            const float scale = 1.0f - 0.35f * remaining * remaining * remaining;
            Composite::end(list, opacity * inheritedAlpha, minimum, maximum, scale, origin);
        }
        ImGui::End();
        ImGui::PopStyleVar(4);
    }
    ImGui::PopID();
    return hovered || active;
}

struct ListLayout {
    struct Highlight {
        ImRect bounds;
        ImU32 color;
    };
    bool hasRow = false;
    ImVec2 minimum{};
    float width = 0;
    std::vector<Highlight> highlights;
    ImDrawListSplitter splitter;
};
std::vector<std::unique_ptr<ListLayout>> lists;
std::size_t listDepth = 0;

void beginFeatureRow(const char* id) {
    if (listDepth == 0) {
        Theme::beginCard(id, {0, 0}, 0, {Theme::ConSpacingLarge, Theme::ConFeatureCardPaddingY});
        return;
    }
    auto& list = *lists[listDepth - 1];
    if (list.hasRow) {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(
            {start.x + Theme::dp(16), start.y},
            {start.x + ImGui::GetContentRegionAvail().x - Theme::dp(16), start.y},
            ImGui::GetColorU32(Theme::palette().outlineVariant));
    }
    list.hasRow = true;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
        ImTrunc(Theme::dp({Theme::ConSpacingLarge, Theme::ConFeatureCardPaddingY})));
    ImGui::BeginChild(id, {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize | ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
}

void endFeatureRow() {
    Theme::endCard(listDepth == 0 ? Theme::ConControlGap : 0.0f);
}

void drawAdvancedArrow(ImVec2 center, bool hovered) {
    auto* draw = ImGui::GetWindowDrawList();
    const float r = Theme::dp(3.5f);
    const ImVec2 points[] = {{center.x - r * 0.5f, center.y - r},
        {center.x + r * 0.5f, center.y}, {center.x - r * 0.5f, center.y + r}};
    draw->AddPolyline(points, 3, ImGui::GetColorU32(hovered ? Theme::palette().primary : Theme::palette().onSurfaceMuted), Theme::dp(1.6f));
}

bool toggleRowImpl(
    const char* title,
    const char* id, bool* isEnabled, ImVec4 onColor,
    bool isAvailable, const char* error,
    bool* isActionPressed = nullptr,
    const Strokora::Ui::PanelWidgets::TextSpans*
        richDescription = nullptr,
    ImVec4 titleColor = Strokora::Ui::Theme::palette().onSurface, bool showHelp = false,
    const char* titleNote = nullptr) {
    const bool hasTitleNote = titleNote && titleNote[0];
    const std::string rowId = std::string(id) + ".row";
    beginFeatureRow(rowId.c_str());
    bool hasChanged = false;
    {
        Theme::FontScope bodyFont(Theme::ConTextBody);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImDrawListSplitter rowDraw;
        rowDraw.Split(draw, 2);
        rowDraw.SetCurrentChannel(draw, 1);

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float textOffsetY = Strokora::Ui::Theme::dp(
            Strokora::Ui::Theme::ConFeatureCardTextOffsetY);
        ImGui::SetCursorScreenPos({start.x, start.y + textOffsetY});
        const float right = ImGui::GetWindowPos().x +
            ImGui::GetWindowContentRegionMax().x;
        const float toggleWidth = isEnabled ? Strokora::Ui::Theme::dp(
            Strokora::Ui::Theme::ConToggleWidth) : 0.0f;
        constexpr float ConActionWidth = 28.0f;
        constexpr float ConActionHeight = 28.0f;
        const float actionWidth = isActionPressed != nullptr
            ? Strokora::Ui::Theme::dp(ConActionWidth)
            : 0.0f;
        const float actionGap = actionWidth > 0.0f
            ? Strokora::Ui::Theme::dp(12.0f)
            : 0.0f;
        const float textRight = right - toggleWidth - actionWidth - actionGap -
            Strokora::Ui::Theme::dp(20.0f);

        const float minimumHeight = Theme::dp(28);
        const float helpWidth = showHelp ? Theme::dp(28) : 0;
        const float availableTextWidth = std::max(1.0f, textRight - start.x - helpWidth);
        const float titleWidth = hasTitleNote
            ? std::max(1.0f, std::min(ImGui::CalcTextSize(title).x, availableTextWidth * 0.55f))
            : availableTextWidth;
        const ImVec2 titleSize = ImGui::CalcTextSize(title, nullptr, false, titleWidth);
        const float noteLeft = start.x + std::min(titleSize.x, titleWidth) + helpWidth + Theme::dp(12);
        const float noteWidth = std::max(1.0f, textRight - noteLeft);
        ImVec2 noteSize{};
        if (hasTitleNote) {
            Theme::FontScope noteFont(Theme::ConTextDescription);
            noteSize = ImGui::CalcTextSize(titleNote, nullptr, false, noteWidth);
        }
        const float titleHeight = std::max(minimumHeight, std::max(titleSize.y, noteSize.y));
        ImGui::SetCursorScreenPos({start.x, start.y + (titleHeight - titleSize.y) * 0.5f});
        ImGui::PushStyleColor(ImGuiCol_Text, titleColor);
        ImGui::PushTextWrapPos(start.x + titleWidth - ImGui::GetWindowPos().x);
        ImGui::TextUnformatted(title);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (hasTitleNote) {
            Theme::FontScope noteFont(Theme::ConTextDescription);
            ImGui::SetCursorScreenPos({noteLeft, start.y + (titleHeight - noteSize.y) * 0.5f});
            ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().bad);
            ImGui::PushTextWrapPos(textRight - ImGui::GetWindowPos().x);
            ImGui::TextUnformatted(titleNote);
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        bool helpHovered = false;
        if (showHelp && richDescription) {
            helpHovered = drawHelp(*richDescription,
                {start.x + std::min(titleSize.x, titleWidth) + Theme::dp(4), start.y + (titleHeight - Theme::dp(22)) * 0.5f}, id);
        }
        ImGui::SetCursorScreenPos({start.x, start.y + titleHeight + ImGui::GetStyle().ItemSpacing.y + textOffsetY});
        if (!hasTitleNote && !isAvailable && error && error[0]) {
            Theme::FontScope errorFont(Theme::ConTextDescription);
            ImGui::PushStyleColor(ImGuiCol_Text, Theme::palette().bad);
            ImGui::PushTextWrapPos(textRight - ImGui::GetWindowPos().x);
            ImGui::TextUnformatted(error);
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        const float textBottomY =
            ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y -
            textOffsetY;
        const float contentHeight = std::max(
            textBottomY - start.y,
            std::max(
                Strokora::Ui::Theme::dp(
                    Strokora::Ui::Theme::ConToggleHeight),
                actionWidth > 0.0f
                    ? Strokora::Ui::Theme::dp(ConActionHeight)
                    : 0.0f));
        const float contentBottomY = start.y + contentHeight;
        auto* window = ImGui::GetCurrentWindow();
        const ImRect rowBounds{window->Pos,
            {window->Pos.x + window->Size.x, contentBottomY + window->WindowPadding.y}};
        const ImRect bodyBounds{rowBounds.Min,
            {right - toggleWidth - Theme::dp(6.0f), rowBounds.Max.y}};
        bool bodyHovered = false, bodyHeld = false, bodyPressed = false;
        ImGui::PushID(id);
        ImGui::BeginDisabled(!isAvailable);
        const ImGuiID bodyId = ImGui::GetID("##body");
        if (ImGui::ItemAdd(bodyBounds, bodyId) && !helpHovered) {
            bodyPressed = ImGui::ButtonBehavior(bodyBounds, bodyId, &bodyHovered, &bodyHeld);
        }
        if (bodyHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!hasTitleNote && !helpHovered && !isAvailable && error && error[0] && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", error);
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        auto& gui = ClickGui::instance();
        const bool closing = !gui.isVisible() && gui.shouldRender() &&
            window->RootWindow == ImGui::FindWindowByName("###ClickGui");
        const auto hoverKey = window->GetID("##body_presentation");
        if (closing) {
            const int presentation = window->StateStorage.GetInt(hoverKey);
            bodyHovered = (presentation & 1) != 0;
            bodyHeld = (presentation & 2) != 0;
        } else {
            window->StateStorage.SetInt(hoverKey, (bodyHovered ? 1 : 0) | (bodyHeld ? 2 : 0));
        }
        if (actionWidth > 0.0f) {
            drawAdvancedArrow({right - toggleWidth - actionGap - actionWidth * 0.5f,
                start.y + contentHeight * 0.5f}, bodyHovered);
            if (isActionPressed) *isActionPressed = bodyPressed;
        }
        ImGui::SetCursorScreenPos({
            right - toggleWidth,
            start.y +
                (contentHeight - Strokora::Ui::Theme::dp(
                    Strokora::Ui::Theme::ConToggleHeight)) * 0.5f
        });
        const bool preserveDisabledAlpha = !isAvailable && closing;
        if (preserveDisabledAlpha)
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * Theme::ConDisabledAlpha);
        if (!isAvailable)
            ImGui::BeginDisabled();
        if (isEnabled) hasChanged = Strokora::Ui::Theme::toggle(id, isEnabled, onColor);
        if (!isAvailable) {
            if (!hasTitleNote && error && error[0] && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", error);
            ImGui::EndDisabled();
        }
        if (preserveDisabledAlpha)
            ImGui::PopStyleVar();
        if (bodyPressed && actionWidth == 0.0f && isEnabled) {
            *isEnabled = !*isEnabled;
            hasChanged = true;
        }
        rowDraw.SetCurrentChannel(draw, 0);
        if (bodyHovered || bodyHeld) {
            ImVec4 hoverColor = Theme::palette().primary;
            hoverColor.w = bodyHeld ? 0.08f : 0.04f;
            const ImU32 color = ImGui::GetColorU32(hoverColor);
            if (listDepth > 0) {
                lists[listDepth - 1]->highlights.push_back({rowBounds, color});
            } else {
                draw->AddRectFilled(rowBounds.Min, rowBounds.Max, color, Theme::dp(Theme::ConRadiusLarge));
            }
        }
        rowDraw.Merge(draw);
        ImGui::SetCursorScreenPos({start.x, contentBottomY});
        ImGui::Dummy({0.0f, 0.0f});
    }
    endFeatureRow();
    return hasChanged;
}

}

void beginList(const char* id) {
    if (lists.size() == listDepth) lists.push_back(std::make_unique<ListLayout>());
    auto& list = *lists[listDepth++];
    list.minimum = ImGui::GetCursorScreenPos();
    list.width = ImGui::GetContentRegionAvail().x;
    list.hasRow = false;
    list.highlights.clear();
    ImGui::PushID(id);
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
    list.splitter.Split(ImGui::GetWindowDrawList(), 2);
    list.splitter.SetCurrentChannel(ImGui::GetWindowDrawList(), 1);
}

void endList() {
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    auto& list = *lists[--listDepth];
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 maximum{list.minimum.x + list.width, ImGui::GetItemRectMax().y};
    list.splitter.SetCurrentChannel(draw, 0);
    draw->AddRectFilled(list.minimum, maximum, ImGui::GetColorU32(Theme::palette().surface), Theme::dp(Theme::ConRadiusLarge));
    for (const auto& highlight : list.highlights) {
        draw->PushClipRect(highlight.bounds.Min, highlight.bounds.Max, true);
        draw->AddRectFilled(list.minimum, maximum, highlight.color, Theme::dp(Theme::ConRadiusLarge));
        draw->PopClipRect();
    }
    draw->AddRect(list.minimum, maximum, ImGui::GetColorU32(Theme::palette().cardOutline), Theme::dp(Theme::ConRadiusLarge));
    list.splitter.Merge(draw);
    ImGui::PopID();
    ImGui::Dummy({0, Theme::dp(Theme::ConSpacingSmall)});
}

void beginRow(const char* id) { beginFeatureRow(id); }
void endRow() { endFeatureRow(); }

float logicalWidth() {
    return ImGui::GetContentRegionAvail().x / Strokora::Ui::Theme::dpiScale();
}

void beginColumn(const char* id, ImVec2 size) {
    ImGuiChildFlags childFlags = ImGuiChildFlags_None;
    if (size.y == 0.0f)
        childFlags |= ImGuiChildFlags_AutoResizeY;
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding, {0.0f, Strokora::Ui::Theme::dp(2.0f)});
    ImGui::BeginChild(id, size, childFlags,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
}

void helpIcon(const TextSpans& description, ImVec2 position, const char* id) {
    drawHelp(description, position, id);
}

void wrappedText(const TextSpans& spans, float textRight) {
    Theme::FontScope font(Theme::ConTextDescription);
    drawWrappedTextSpans(
        spans,
        textRight > 0 ? textRight : ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x);
}

ImVec2 measureWrappedText(const TextSpans& spans, float width) {
    Theme::FontScope font(Theme::ConTextDescription);
    return layoutTextSpans(spans, {0, 0}, std::max(1.0f, width), false);
}

bool toggleRow(const char* title,
                const char* id, bool* isEnabled, ImVec4 onColor,
                bool isAvailable, const char* error,
                ImVec4 titleColor) {
    return toggleRowImpl(
        title, id, isEnabled, onColor,
        isAvailable, error, nullptr, nullptr, titleColor);
}

bool toggleRow(
        const char* title,
        const TextSpans& description,
        const char* id,
        bool* isEnabled,
        ImVec4 onColor,
        bool isAvailable,
        const char* error,
        ImVec4 titleColor, bool showHelp, const char* titleNote) {
    return toggleRowImpl(
        title, id, isEnabled, onColor,
        isAvailable, error, nullptr, &description, titleColor, showHelp, titleNote);
}

bool toggleRowWithAction(
        const char* title,
        const char* id,
        bool* isEnabled,
        bool* isActionPressed,
        ImVec4 onColor,
        bool isAvailable,
        const char* error,
        const TextSpans& description) {
    if (isActionPressed)
        *isActionPressed = false;
    return toggleRowImpl(
        title, id, isEnabled, onColor,
        isAvailable, error, isActionPressed, &description,
        Theme::palette().onSurface, !description.empty());
}

void emptyState(const char* title, const char* description,
                 float logicalHeight) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = Strokora::Ui::Theme::dp(logicalHeight);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float titlePixels = Theme::dp(Theme::ConTextSection);
    const float descriptionPixels = Theme::dp(Theme::ConTextDescription);
    const float available = std::max(1.0f, width - Theme::dp(32));
    auto* font = ImGui::GetFont();
    const ImVec2 titleSize = font->CalcTextSizeA(titlePixels, FLT_MAX, available, title);
    const ImVec2 descriptionSize = font->CalcTextSizeA(descriptionPixels, FLT_MAX, available, description);
    const float gap = Theme::dp(8);
    const float top = min.y + (height - titleSize.y - gap - descriptionSize.y) * 0.5f;
    dl->AddText(font, titlePixels, {min.x + (width - titleSize.x) * 0.5f, top},
        ImGui::GetColorU32(Theme::palette().onSurfaceVariant), title, nullptr, available);
    dl->AddText(font, descriptionPixels, {min.x + (width - descriptionSize.x) * 0.5f, top + titleSize.y + gap},
        ImGui::GetColorU32(Theme::palette().onSurfaceMuted), description, nullptr, available);
    ImGui::Dummy({width, height});
}

void metricCard(const char* id, const char* label, const char* value,
                 ImVec4 color) {
    Strokora::Ui::Theme::beginCard(id, {0, 0});
    ImGui::PushStyleColor(ImGuiCol_Text, Strokora::Ui::Theme::palette().onSurfaceMuted);
    {
        Theme::FontScope labelFont(Theme::ConTextDescription);
        ImGui::TextUnformatted(label);
    }
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    {
        Theme::FontScope valueFont(Theme::ConTextSection);
        ImGui::TextUnformatted(value);
    }
    ImGui::PopStyleColor();
    Strokora::Ui::Theme::endCard();
}

}
