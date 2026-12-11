#include "interface/backdrop.h"
#include "interface/composite.h"
#include "interface/brand.h"
#include "interface/interface.h"
#include "interface/menu/menu.h"
#include "interface/failure.h"
#include "interface/layout.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace Strokora::Ui {

using namespace Panels;

namespace {
std::mutex runtimeVersionMutex;
std::string runtimeVersion{"未知"};

void fadeVertices(ImDrawList& list, int first, float opacity) {
    if (Composite::multiplyOpacity(list, opacity)) return;
    for (int i = first; i < list.VtxBuffer.Size; ++i) {
        auto& color = list.VtxBuffer[i].col;
        const ImU32 alpha = (color & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT;
        color = (color & ~IM_COL32_A_MASK) |
            (static_cast<ImU32>(alpha * opacity + 0.5f) << IM_COL32_A_SHIFT);
    }
}

void drawWindowShadow(ImDrawList& draw, ImVec2 minimum, ImVec2 maximum, float radius) {
    constexpr int ConSegments = 12, ConCount = (ConSegments + 1) * 4;
    const float spread = Theme::dp(18), offset = Theme::dp(5);
    const ImVec2 centers[] = {
        {maximum.x - radius, minimum.y + radius + offset},
        {maximum.x - radius, maximum.y - radius + offset},
        {minimum.x + radius, maximum.y - radius + offset},
        {minimum.x + radius, minimum.y + radius + offset}};
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const ImU32 inner = ImGui::GetColorU32(ImVec4{0.06f, 0.10f, 0.18f, 0.16f});
    const ImU32 outer = inner & ~IM_COL32_A_MASK;
    draw.PrimReserve(ConCount * 6, ConCount * 2);
    const unsigned int first = draw._VtxCurrentIdx;
    for (int corner = 0; corner < 4; ++corner) {
        for (int sample = 0; sample <= ConSegments; ++sample) {
            const float angle = (corner - 1 + static_cast<float>(sample) / ConSegments) * IM_PI * 0.5f;
            const float x = std::cos(angle), y = std::sin(angle);
            const auto center = centers[corner];
            draw.PrimWriteVtx({center.x + x * radius, center.y + y * radius}, uv, inner);
            draw.PrimWriteVtx({center.x + x * (radius + spread), center.y + y * (radius + spread)}, uv, outer);
        }
    }
    for (int sample = 0; sample < ConCount; ++sample) {
        const auto a = static_cast<ImDrawIdx>(first + sample * 2);
        const auto b = static_cast<ImDrawIdx>(first + ((sample + 1) % ConCount) * 2);
        draw.PrimWriteIdx(a); draw.PrimWriteIdx(b); draw.PrimWriteIdx(a + 1);
        draw.PrimWriteIdx(a + 1); draw.PrimWriteIdx(b); draw.PrimWriteIdx(b + 1);
    }
}

void resetImguiInteractionState() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context)
        return;

    ImGui::ClearActiveID();
    context->InputTextState.ID = 0;
    context->InputTextState.EditedBefore = false;
    context->InputTextState.EditedThisFrame = false;
    context->InputTextState.WantReloadUserBuf = false;
    context->InputTextDeactivatedState.ID = 0;
    context->InputTextReactivateId = 0;
    context->TempInputId = 0;
    context->WantTextInputNextFrame = 0;
    context->PlatformImeData.WantTextInput = false;
    context->PlatformImeData.WantVisible = false;

    ImGuiIO& io = ImGui::GetIO();
    io.WantTextInput = false;
    for (int button = 0; button < ImGuiMouseButton_COUNT; ++button)
        io.AddMouseButtonEvent(button, false);
}
}

ClickGui& ClickGui::instance() {
    static ClickGui gui;
    return gui;
}

void ClickGui::bindRuntimeViews(const Game::RuntimeInfoSource& info,
        const Game::ShortcutSource& shortcuts, const Game::RightClickPolicy& rightClick) noexcept {
    _runtimeInfo = &info; _shortcuts = &shortcuts; _rightClick = &rightClick;
}

void initializeRuntimeVersion(std::string version) {
    std::lock_guard<std::mutex> lock(runtimeVersionMutex);
    runtimeVersion = version.empty() ? "未知" : std::move(version);
}

std::string runtimeVersionText() {
    std::lock_guard<std::mutex> lock(runtimeVersionMutex);
    return runtimeVersion;
}

ClickGui::PanelEntry::PanelEntry(
    PanelMetadata metadata,
    std::unique_ptr<IPanel> panel)
    : _metadata(metadata),
      _panel(std::move(panel)) {}

void ClickGui::init(float dpiScale, std::function<std::optional<float>()> pendingDpi) {
    _pendingDpi = std::move(pendingDpi);
    Strokora::Ui::Theme::setDpiScale(dpiScale);
    Strokora::Ui::Theme::apply();
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig config;
    config.OversampleH = 1;
    config.OversampleV = 1;
    ImFont* font = io.Fonts->AddFontFromFileTTF(
        "C:\\Windows\\Fonts\\msyh.ttc", Strokora::Ui::Theme::dp(Theme::ConTextBody), &config,
        io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    if (!font) {
        font = io.Fonts->AddFontFromFileTTF(
            "C:\\Windows\\Fonts\\simhei.ttf", Strokora::Ui::Theme::dp(Theme::ConTextBody), &config,
            io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    }
    if (!font) io.Fonts->AddFontDefault();
    Strokora::Ui::Theme::setShortcutFont(font);
    Brand::initialize();
}

void ClickGui::prepareInitialDpi() {
    if (!_pendingDpi)
        return;
    const auto scale = _pendingDpi();
    if (!scale) {
        if (isVisible())
            _pendingDpi = {};
        return;
    }
    _pendingDpi = {};
    const float previousScale = Theme::dpiScale();
    Theme::setDpiScale(*scale);
    ImGui::GetStyle() = ImGuiStyle();
    Theme::apply();
    ImGui::GetStyle().FontScaleDpi = Theme::dpiScale() / previousScale;
}


void ClickGui::shutdown() {
    _pendingDpi = {};
    notifyUiClosed();
    Brand::shutdown();
    _runtimeInfo = nullptr;
    _shortcuts = nullptr;
    _rightClick = nullptr;
    _isVisible.store(false, std::memory_order_release);
    _isFadingOut.store(false, std::memory_order_release);
    _visibilityProgress = 0;
    _isSuppressed.store(false, std::memory_order_release);
    _panels.clear();
    Strokora::Ui::Animation::Registry::get().clear();
}


void ClickGui::setSuppressed(bool isSuppressed) {
    const bool previous = _isSuppressed.exchange(
        isSuppressed, std::memory_order_acq_rel);
    if (previous == isSuppressed)
        return;

    if (isSuppressed) {
        notifyUiClosed();
        _isFadingOut.store(false, std::memory_order_release);
        _visibilityProgress = 0;
    }

    resetImguiInteractionState();
    if (!isSuppressed &&
        _isVisible.load(std::memory_order_acquire)) {
        _isFocusPending = true;
    }
}

void ClickGui::toggle() {
    if (isSuppressed())
        return;

    resetImguiInteractionState();

    if (_isVisible) {
        if (ImGui::GetCurrentContext() != nullptr) {
            if (ImGuiWindow* window =
                    ImGui::FindWindowByName("###ClickGui")) {
                _restoreWindowPosition = window->Pos;
                _hasWindowPosition = true;
            }
        }
        notifyUiClosed();
        _isFadingOut.store(_visibilityProgress > 0, std::memory_order_release);
        _isVisible = false;
        return;
    }

    _isVisible = true;
    _isFadingOut.store(false, std::memory_order_release);
    _isFocusPending = true;
    if (_hasWindowPosition)
        _isRestorePositionPending = true;
}

void ClickGui::addPanel(const PanelDefinition& definition) {
    if (!definition.factory || !definition.metadata.id)
        return;
    for (const auto& panel : _panels) {
        if (std::strcmp(
                panel.metadata().id,
                definition.metadata.id) == 0) {
            return;
        }
    }

    std::unique_ptr<IPanel> panel = definition.factory();
    if (!panel)
        return;
    _panels.emplace_back(
        definition.metadata, std::move(panel));
}

ClickGui::PanelEntry* ClickGui::activePanel() {
    if (_activeIndex >= 0 && _activeIndex < (int)_panels.size())
        return &_panels[_activeIndex];
    return nullptr;
}

void ClickGui::notifyUiClosed() {
    _contentScroll.valid = false;
    _contentMotion = {};
    if (ImGui::GetCurrentContext()) {
        auto& context = *ImGui::GetCurrentContext();
        if (auto* root = ImGui::FindWindowByName("###ClickGui")) {
            for (int i = 0; i < context.OpenPopupStack.Size; ++i) {
                auto* popup = context.OpenPopupStack[i].Window;
                if (popup && ImGui::IsWindowWithinBeginStackOf(popup, root)) {
                    ImGui::ClosePopupToLevel(i, false);
                    break;
                }
            }
        }
    }
    for (auto& panel : _panels)
        panel.panel().onUiClosed();
}

void ClickGui::render() {
    if (isSuppressed()) {
        return;
    }

    Strokora::Ui::Notifications::render();

    if (!shouldRender()) {
        return;
    }
    const bool interactive = isVisible();
    const float dt = std::max(0.0f, ImGui::GetIO().DeltaTime);
    _visibilityProgress = std::clamp(_visibilityProgress + (interactive ? dt : -dt) / 0.25f, 0.0f, 1.0f);
    if (_visibilityProgress == 0) {
        _isFadingOut.store(false, std::memory_order_release);
        notifyUiClosed();
        return;
    }
    const float opacity = _visibilityProgress * _visibilityProgress * (3 - 2 * _visibilityProgress);
    auto& context = *ImGui::GetCurrentContext();
    const int firstWindow = context.WindowsActiveCount;
    auto* background = ImGui::GetBackgroundDrawList();
    const int firstBackgroundVertex = background->VtxBuffer.Size;
    auto* foreground = ImGui::GetForegroundDrawList();
    const int firstForegroundVertex = foreground->VtxBuffer.Size;

    ImGuiIO& io = ImGui::GetIO();
    ImVec2 windowSize = Strokora::Ui::Theme::dp({1180, 760});
    const float margin = Strokora::Ui::Theme::dp(16.0f);
    if (io.DisplaySize.x > margin * 2.0f)
        windowSize.x = std::min(
            windowSize.x, io.DisplaySize.x - margin * 2.0f);
    if (io.DisplaySize.y > margin * 2.0f)
        windowSize.y = std::min(
            windowSize.y, io.DisplaySize.y - margin * 2.0f);
    ImGui::SetNextWindowSize(windowSize, ImGuiCond_Always);
    if (_isRestorePositionPending) {
        ImGui::SetNextWindowPos(
            _restoreWindowPosition, ImGuiCond_Always);
        _isRestorePositionPending = false;
    } else {
        ImGui::SetNextWindowPos(
            {io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f},
            ImGuiCond_Appearing, {0.5f, 0.5f});
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    if (_isFocusPending && interactive) {
        ImGui::SetNextWindowFocus();
        _isFocusPending = false;
    }

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                           | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBackground;
    if (!interactive) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;

    if (!interactive) {
        ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
        ImGui::BeginDisabled();
    }
    ImGui::Begin("###ClickGui", nullptr, flags);
    _restoreWindowPosition = ImGui::GetWindowPos();
    _hasWindowPosition = true;

    {
        Theme::FontScope bodyFont(Theme::ConTextBody);
        drawHeader();
        const auto startupState =
            (_runtimeInfo ? _runtimeInfo->startupState() : Game::RuntimeState::Starting);
        if (startupState ==
            Strokora::Game::RuntimeState::Ready) {
            drawSidebar();
            drawContent();
        } else {
            drawStartup(
                startupState == Strokora::Game::RuntimeState::Failed);
        }
        drawFrameOutline();
    }

    ImGui::End();
    if (!interactive) {
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
    }
    ImGui::PopStyleVar();
    if (opacity < 1) {
        fadeVertices(*background, firstBackgroundVertex, opacity);
        fadeVertices(*foreground, firstForegroundVertex, opacity);
        for (auto* window : context.Windows) {
            if (window->LastFrameActive == context.FrameCount && window->BeginOrderWithinContext >= firstWindow)
                fadeVertices(*window->DrawList, 0, opacity);
        }
    }
}

void ClickGui::drawHeader() {
    const ImVec2 position = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const ImVec2 maximum{position.x + size.x, position.y + size.y};
    const float radius = Theme::dp(Theme::ConRadiusExtraLarge);
    auto* shadow = ImGui::GetBackgroundDrawList();
    const auto* viewport = ImGui::GetMainViewport();
    shadow->AddRectFilled(viewport->Pos,
        {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y},
        ImGui::GetColorU32(Theme::palette().backdropDim));
    drawWindowShadow(*shadow, position, maximum, radius);
    auto* draw = ImGui::GetWindowDrawList();
    const bool glass = Backdrop::drawGlass(*draw, position, maximum, radius, Theme::dpiScale());
    const ImVec4 material = glass ? Backdrop::materialTint(position, maximum) : Theme::palette().surfaceBackground;
    draw->AddRectFilled(position, maximum, ImGui::GetColorU32(material), radius);
    const float sidebar = Theme::dp(Theme::ConSidebarWidth);
    Theme::glassSheen(*draw, position, maximum, radius, 0, false, 1 - Backdrop::materialStrength() * 0.65f);
}

void ClickGui::drawFrameOutline() {
    const ImVec2 winPosition = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const float thickness = std::max(1.0f, Strokora::Ui::Theme::dp(1.0f));
    const float inset = thickness * 0.5f;
    auto* draw = ImGui::GetWindowDrawList();
    draw->PathRect(
        {winPosition.x + inset, winPosition.y + inset},
        {winPosition.x + winSize.x - inset,
         winPosition.y + winSize.y - inset},
        std::max(0.0f, Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConRadiusExtraLarge) - inset));
    draw->PathStroke(ImGui::GetColorU32(Theme::palette().windowOutline), thickness, ImDrawFlags_Closed);
}

void ClickGui::drawSidebar() {
    if (_panels.empty()) return;
    if (_activeIndex >= (int)_panels.size()) _activeIndex = (int)_panels.size() - 1;

    ImVec2 winPosition = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float dt = ImGui::GetIO().DeltaTime;

    float sx = winPosition.x;
    float sy = winPosition.y;
    float sw = Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConSidebarWidth);
    float sh = winSize.y;

    const float edgeInset = std::max(1.0f, Theme::dp(1));
    dl->AddRectFilled({sx + edgeInset, sy + edgeInset}, {sx + sw, sy + sh - edgeInset},
                      ImGui::GetColorU32(Theme::palette().sidebarBackground),
                      Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConRadiusExtraLarge) - edgeInset,
                      ImDrawFlags_RoundLeft);
    dl->AddLine({sx + sw, sy + Theme::dp(20)}, {sx + sw, sy + sh - Theme::dp(20)},
                ImGui::GetColorU32(Theme::palette().cardOutline));

    const char* brandText = "咕咕插件";
    const float brandTextSizePixels = Theme::dp(Theme::ConTextBrand);
    const ImVec2 brandTextSize = ImGui::GetFont()->CalcTextSizeA(
        brandTextSizePixels, FLT_MAX, 0, brandText);
    const ImVec2 brandMin{
        sx + (sw - Theme::dp(42) - brandTextSize.x) * 0.5f - Theme::dp(6),
        sy + Theme::dp(22)};
    drawBrandIcon(
        dl,
        {brandMin.x + Strokora::Ui::Theme::dp(15.0f),
         brandMin.y + Strokora::Ui::Theme::dp(21.0f)});
    dl->AddText(ImGui::GetFont(), brandTextSizePixels, {brandMin.x + Strokora::Ui::Theme::dp(42.0f),
                 brandMin.y +
                     (Strokora::Ui::Theme::dp(42.0f) - brandTextSize.y) * 0.5f},
                ImGui::ColorConvertFloat4ToU32(
                    Strokora::Ui::Theme::palette().onSurface),
                brandText);

    const float navigationStart =
        sy + Strokora::Ui::Theme::dp(96.0f);
    const float navigationSpace = std::max(Theme::dp(144.0f), sh - Theme::dp(226.0f));
    const float navigationStride = std::min(Theme::dp(54.0f), navigationSpace / static_cast<float>(_panels.size()));
    const float navigationItemHeight = std::min(Theme::dp(44.0f), navigationStride - Theme::dp(4.0f));

    const float targetX = sx + Theme::dp(14.0f);
    const float targetY = navigationStart + _activeIndex * navigationStride;
    auto& indX = Animation::channel("sb.selection.x", targetX, 0.10f);
    auto& indY = Animation::channel("sb.selection.y", targetY, 0.10f);
    const float curX = isVisible() ? indX.step(targetX, dt) : indX.current();
    const float curY = isVisible() ? indY.step(targetY, dt) : indY.current();
    const float capsuleWidth = sw - Theme::dp(28.0f);
    dl->AddRectFilled({curX, curY},
                      {curX + capsuleWidth,
                       curY + navigationItemHeight},
                      ImGui::ColorConvertFloat4ToU32(Strokora::Ui::Theme::palette().primarySoft),
                      Strokora::Ui::Theme::dp(14.0f));
    dl->AddRect({curX, curY},
        {curX + capsuleWidth, curY + navigationItemHeight},
        ImGui::GetColorU32(Theme::palette().windowOutline), Theme::dp(14));
    Theme::glassSheen(*dl, {curX, curY}, {curX + capsuleWidth, curY + navigationItemHeight}, Theme::dp(14));
    dl->AddRectFilled({curX + Theme::dp(6), curY + Theme::dp(12)},
        {curX + Theme::dp(9), curY + navigationItemHeight - Theme::dp(12)},
        ImGui::GetColorU32(Theme::palette().navigationMark), Theme::dp(1.5f));

    float itemY = navigationStart;

    for (int i = 0; i < (int)_panels.size(); i++) {
        auto& panel = _panels[i];

        ImGui::SetCursorScreenPos({sx + Strokora::Ui::Theme::dp(14.0f), itemY});
        ImGui::PushID(i);
        ImGui::InvisibleButton("##sb",
            {sw - Strokora::Ui::Theme::dp(28.0f), navigationItemHeight});
        bool isHovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) {
            if (auto* previous = activePanel()) previous->panel().onUiClosed();
            _activeIndex = i;
            panel.panel().onNavigationSelected();
        }
        ImGui::PopID();

        auto& hover = Animation::channel(std::string("sb.hover.") + panel.metadata().id, 0.0f, 0.06f);
        hover.setHalfLife(isHovered ? 0.06f : 0.05f);
        const float hovered = isVisible() ? hover.step(isHovered ? 1.0f : 0.0f, dt) : hover.current();
        if (hovered > 1.0f / 255.0f && i != _activeIndex) {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * hovered);
            const ImVec4 tint{1, 1, 1, 0.28f};
            dl->AddRectFilled({sx + Strokora::Ui::Theme::dp(14.0f), itemY},
                {sx + sw - Strokora::Ui::Theme::dp(14.0f),
                 itemY + navigationItemHeight},
                ImGui::GetColorU32(tint),
                Strokora::Ui::Theme::dp(12.0f));
            Theme::glassSheen(*dl, {sx + Theme::dp(14), itemY},
                {sx + sw - Theme::dp(14), itemY + navigationItemHeight}, Theme::dp(12), hovered, ImGui::IsItemActive());
            ImGui::PopStyleVar();
        }

        ImU32 tcol = ImGui::ColorConvertFloat4ToU32(
            i == _activeIndex ? Strokora::Ui::Theme::palette().navigationInk
                              : Strokora::Ui::Theme::palette().onSurfaceVariant);
        const float navigationFontSize = Theme::dp(Theme::ConTextNavigation);
        const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(navigationFontSize, FLT_MAX, 0, panel.metadata().navigationTitle);
        const float iconWidth = Theme::dp(20), gap = Theme::dp(14);
        const float groupLeft = sx + (sw - iconWidth - gap - textSize.x) * 0.5f - Theme::dp(6.0f);
        drawNavIcon(dl, panel.metadata().icon,
            {groupLeft + iconWidth * 0.5f, itemY + navigationItemHeight * 0.5f}, tcol);
        dl->AddText(ImGui::GetFont(), navigationFontSize, {groupLeft + iconWidth + gap,
            itemY + (navigationItemHeight - textSize.y) * 0.5f}, tcol, panel.metadata().navigationTitle);


        itemY += navigationStride;
    }

    const std::string toggleShortcut =
        Strokora::Game::shortcutBindingText(
            (_shortcuts ? _shortcuts->shortcut(Game::ShortcutId::ToggleUi) :
                Game::ConDefaultShortcutBindings[static_cast<std::size_t>(Game::ShortcutId::ToggleUi)]));
    std::string hintSuffix;
    if (_rightClick && _rightClick->isRightClickReserved()) {
        hintSuffix = "  显示 / 隐藏  ·  右键取色";

    } else if (_rightClick && _rightClick->shouldToggleOnRightClick()) {
        hintSuffix = " / 右键  显示 / 隐藏";
    } else {
        hintSuffix = "  显示 / 隐藏";
    }
    const std::string hint = toggleShortcut + hintSuffix;
    const float hintSize = Theme::dp(Theme::ConTextCaption);
    const auto layout = layoutStartupDetail(*Theme::shortcutFont(), hintSize,
        sw - Theme::dp(36), Theme::dp(3), hint);
    const float hintY = sy + sh - Theme::dp(24) - layout.height;
    for (const auto& row : layout.rows) {
        dl->AddText(Theme::shortcutFont(), hintSize,
            {sx + Theme::dp(18), hintY + row.top}, ImGui::GetColorU32(Theme::palette().onSurfaceMuted),
            row.text.data(), row.text.data() + row.text.size());
    }
}

void ClickGui::drawBrandIcon(ImDrawList* draw, ImVec2 center) {
    Brand::draw(*draw, center, Theme::dp(30.0f));
}

void ClickGui::prepareContentScroll(ImVec2 size) {
    if (!isVisible()) { _contentScroll.valid = false; return; }
    auto* window = ImGui::FindWindowByID(_contentWindowId);
    if (!window) { _contentScroll.valid = false; return; }
    auto& state = _contentScroll;
    auto& g = *ImGui::GetCurrentContext();
    const bool wheel = g.WheelingWindow == window && g.WheelingWindowScrolledFrame == g.FrameCount &&
        g.IO.MouseWheel != 0 && !g.IO.KeyCtrl && !g.IO.MouseWheelRequestAxisSwap &&
        window->ScrollTarget.y < FLT_MAX;
    const bool reset = !state.valid || state.frame != g.FrameCount - 1 || state.panel != _activeIndex ||
        state.dpi != Theme::dpiScale() || state.size.x != size.x || state.size.y != size.y ||
        std::abs(window->Scroll.y - state.applied) > 0.5f;
    if (reset) {
        state.position = state.target = window->Scroll.y;
        state.applied = window->Scroll.y;
    }
    state.frame = g.FrameCount; state.panel = _activeIndex;
    state.dpi = Theme::dpiScale(); state.size = size; state.valid = true;
    if (g.IO.AppFocusLost || g.IO.MouseDown[0] ||
        (!wheel && window->ScrollTarget.y < FLT_MAX)) {
        state.valid = false;
        return;
    }
    if (wheel) {
        const float delta = window->ScrollTarget.y - window->Scroll.y;
        if (delta * (state.target - state.position) < 0) state.target = state.position;
        state.target += delta;
    }
    state.target = std::clamp(state.target, 0.0f, window->ScrollMax.y);
    state.position = std::clamp(state.position, 0.0f, window->ScrollMax.y);
    if (wheel || std::abs(state.target - state.position) > 0.01f) {
        const float blend = 1 - std::pow(0.5f, std::max(0.0f, g.IO.DeltaTime) / 0.035f);
        state.position += (state.target - state.position) * blend;
        if (std::abs(state.target - state.position) < 0.25f) state.position = state.target;
        ImGui::SetNextWindowScroll({-1, state.position});
    }
}

void ClickGui::drawContent() {
    ImVec2 winPosition = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    float cx = winPosition.x + Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConSidebarWidth);
    float cy = winPosition.y;
    float cw = winSize.x - Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConSidebarWidth);
    float ch = winSize.y;

    PanelEntry* panel = activePanel();
    const char* title =
        panel ? panel->metadata().pageTitle : "";
    const auto& context = *ImGui::GetCurrentContext();
    bool returnRequested = false;

    const ImVec2 closeMin{cx + cw - Theme::dp(42), cy + Theme::dp(18)};
    ImGui::SetCursorScreenPos(closeMin);
    if (ImGui::InvisibleButton("##close_menu", Theme::dp({26, 26}))) toggle();
    const ImU32 closeColor = ImGui::GetColorU32(ImGui::IsItemHovered() ? Theme::palette().primary : Theme::palette().onSurfaceMuted);
    dl->AddLine({closeMin.x + Theme::dp(8), closeMin.y + Theme::dp(8)},
        {closeMin.x + Theme::dp(18), closeMin.y + Theme::dp(18)}, closeColor, Theme::dp(1.5f));
    dl->AddLine({closeMin.x + Theme::dp(18), closeMin.y + Theme::dp(8)},
        {closeMin.x + Theme::dp(8), closeMin.y + Theme::dp(18)}, closeColor, Theme::dp(1.5f));
    const ImVec2 pageMin{cx + Theme::dp(4), cy + Theme::dp(8)};
    const ImVec2 pageMax{cx + cw - Theme::dp(4), cy + ch - Theme::dp(12)};
    const bool initialHeaderActions = panel &&
        (panel->panel().canReturnToParentPage() || panel->panel().pageHeaderActionWidth() > 0);
    const float headerHeight = initialHeaderActions && cw < Theme::dp(620)
        ? (panel->panel().canReturnToParentPage() ? 96.0f : 112.0f) : 64.0f;
    ImGui::SetCursorScreenPos({cx, cy});
    ImGui::BeginChild("##page_header", {cw - Theme::dp(52), Theme::dp(headerHeight)}, false,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    dl = ImGui::GetWindowDrawList();
    ImVec2 titlePosition = {cx + Theme::dp(Theme::ConContentPaddingX),
                        cy + Theme::dp(28.0f)};
    const bool hasCustomHeader = panel &&
        panel->panel().drawPageHeader(titlePosition);
    float measuredHeaderHeight = Theme::dp(70.0f);
    if (!hasCustomHeader) {
        dl->AddText(nullptr, Theme::dp(Theme::ConTextPage), titlePosition,
            ImGui::ColorConvertFloat4ToU32(Strokora::Ui::Theme::palette().onSurface), title);
    }

    const bool hasHeaderActions = panel && (panel->panel().canReturnToParentPage() || panel->panel().pageHeaderActionWidth() > 0);
    const bool compactHeader = hasHeaderActions && cw < Theme::dp(620);
    if (panel && (panel->panel().canReturnToParentPage() || panel->panel().pageHeaderActionWidth() > 0)) {
        const float returnWidth = panel->panel().canReturnToParentPage() ? 80.0f : 0.0f;
        constexpr float ConReturnHeight = 32.0f;
        constexpr float ConHeaderActionGap = 10.0f;
        const float returnX = cx + cw -
            Strokora::Ui::Theme::dp(
                Strokora::Ui::Theme::ConContentPaddingX + returnWidth + 34.0f);
        const float returnY = compactHeader
            ? cy + (hasCustomHeader ? Theme::dp(54) : measuredHeaderHeight)
            : cy + Theme::dp((Theme::ConHeaderHeight - ConReturnHeight) * 0.5f);
        const float actionWidth =
            panel->panel().pageHeaderActionWidth();
        if (actionWidth > 0.0f) {
            ImGui::SetCursorScreenPos({
                returnX - Strokora::Ui::Theme::dp(
                    actionWidth + (returnWidth > 0 ? ConHeaderActionGap : 0)),
                returnY,
            });
            panel->panel().drawPageHeaderAction(
                {actionWidth, ConReturnHeight});
        }
        ImGui::SetCursorScreenPos({
            returnX,
            returnY,
        });
        if (panel->panel().canReturnToParentPage() && Strokora::Ui::Theme::ghostButton(
                "返回", {returnWidth, ConReturnHeight})) {
            returnRequested = true;
        }
    }
    ImGui::EndChild();

    float contentX = cx + Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConContentPaddingX);
    constexpr float ConSecondaryPageContentTop = 78.0f;
    const float pageContentTop = compactHeader
        ? (hasCustomHeader ? 100.0f : measuredHeaderHeight / Theme::dpiScale() + 46.0f)
        : (hasCustomHeader ? ConSecondaryPageContentTop : measuredHeaderHeight / Theme::dpiScale());
    const float contentTop = pageContentTop;
    float contentY = cy + Strokora::Ui::Theme::dp(contentTop);
    constexpr float ConScrollbarRightInset = 10.0f;
    float contentW = cw - Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConContentPaddingX) -
                      Strokora::Ui::Theme::dp(ConScrollbarRightInset);
    float contentH = ch - Strokora::Ui::Theme::dp(contentTop) -
                      Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConContentPaddingY);

    auto& motion = _contentMotion;
    const bool secondary = panel && panel->panel().canReturnToParentPage();
    const bool settledShell = isVisible() && _visibilityProgress == 1 && !context.IO.AppFocusLost;
    const bool resetMotion = !settledShell || motion.frame != context.FrameCount - 1 ||
        motion.dpi != Theme::dpiScale() || motion.size.x != winSize.x || motion.size.y != winSize.y ||
        motion.position.x != winPosition.x || motion.position.y != winPosition.y;
    const bool changed = !resetMotion && (motion.panel != _activeIndex || motion.secondary != secondary);
    if (resetMotion) motion.elapsed = 0.25f;
    else if (changed) {
        motion.elapsed = 0;
        _contentScroll.valid = false;
    }
    motion.elapsed = std::min(0.25f, motion.elapsed + std::max(0.0f, context.IO.DeltaTime));
    motion.frame = context.FrameCount; motion.panel = _activeIndex; motion.secondary = secondary;
    motion.dpi = Theme::dpiScale(); motion.size = winSize; motion.position = winPosition;
    const float progress = motion.elapsed / 0.25f;
    const ImVec2 minimum{contentX, contentY}, maximum{contentX + contentW, contentY + contentH};
    ImGui::PushClipRect(minimum, maximum, true);
    ImGui::SetCursorScreenPos({contentX, contentY});
    const bool fillsViewport = panel && panel->panel().fillsContentViewport();
    if (fillsViewport) _contentScroll.valid = false;
    else prepareContentScroll({contentW, contentH});
    ImGui::BeginChild(fillsViewport ? "##content_viewport" : "##content", {contentW, contentH}, false,
                      ImGuiWindowFlags_NoBackground | (fillsViewport
                          ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : 0));
    if (!fillsViewport) {
        _contentWindowId = ImGui::GetCurrentWindow()->ID;
        _contentScroll.applied = ImGui::GetScrollY();
    }

    auto* contentWindow = ImGui::GetCurrentWindow();
    if (fillsViewport) {
        panel->panel().draw();
    } else if (panel) {
        constexpr float ConScrollbarContentGap = 20.0f;
        if (ImGui::BeginTable(
                "##panel_scroll_gap", 2,
                ImGuiTableFlags_SizingStretchProp |
                    ImGuiTableFlags_NoPadOuterX |
                    ImGuiTableFlags_NoPadInnerX)) {
            ImGui::TableSetupColumn(
                "##panel_body", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn(
                "##scroll_gap", ImGuiTableColumnFlags_WidthFixed,
                Strokora::Ui::Theme::dp(ConScrollbarContentGap));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            panel->panel().draw();
            ImGui::EndTable();
        }
        ImGui::Dummy({0.0f, Strokora::Ui::Theme::dp(Strokora::Ui::Theme::ConSpacingExtraLarge)});
    }
    if (ImGui::GetCurrentWindow()->ScrollTarget.y < FLT_MAX) _contentScroll.valid = false;
    ImGui::EndChild();
    ImGui::PopClipRect();
    auto* last = contentWindow;
    for (auto* window : context.Windows)
        if (window->LastFrameActive == context.FrameCount && window->Active && !window->Hidden &&
            !(window->RootWindow->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)) &&
            ImGui::IsWindowWithinBeginStackOf(window, contentWindow) &&
            window->BeginOrderWithinContext > last->BeginOrderWithinContext) last = window;
    Composite::page(*last->DrawList, pageMin, pageMax, progress,
        changed, resetMotion, settledShell);
    if (returnRequested && panel) panel->panel().returnToParentPage();
}

void ClickGui::drawNavIcon(ImDrawList* dl, PanelIcon icon,
                             ImVec2 center, ImU32 color) {
    const float t = Strokora::Ui::Theme::dp(1.8f);
    if (icon == PanelIcon::Enhancements) {
        const float outer = Strokora::Ui::Theme::dp(9.0f);
        const float inner = Strokora::Ui::Theme::dp(2.8f);
        ImVec2 sparkle[] = {
            {center.x, center.y - outer},
            {center.x + inner, center.y - inner},
            {center.x + outer, center.y},
            {center.x + inner, center.y + inner},
            {center.x, center.y + outer},
            {center.x - inner, center.y + inner},
            {center.x - outer, center.y},
            {center.x - inner, center.y - inner},
        };
        dl->AddPolyline(
            sparkle, IM_ARRAYSIZE(sparkle), color, t,
            ImDrawFlags_Closed);
        const ImVec2 smallMark = {
            center.x + Strokora::Ui::Theme::dp(8.0f),
            center.y - Strokora::Ui::Theme::dp(8.0f)};
        dl->AddLine(
            {smallMark.x - Strokora::Ui::Theme::dp(2.5f), smallMark.y},
            {smallMark.x + Strokora::Ui::Theme::dp(2.5f), smallMark.y}, color, t);
        dl->AddLine(
            {smallMark.x, smallMark.y - Strokora::Ui::Theme::dp(2.5f)},
            {smallMark.x, smallMark.y + Strokora::Ui::Theme::dp(2.5f)}, color, t);
    } else if (icon == PanelIcon::Settings) {
        dl->AddCircle(center, Strokora::Ui::Theme::dp(6.0f), color, 20, t);
        dl->AddCircleFilled(center, Strokora::Ui::Theme::dp(2.3f), color);
        for (int i = 0; i < 8; ++i) {
            float a = i * 0.785398f;
            ImVec2 p1 = {center.x + std::cos(a) * Strokora::Ui::Theme::dp(7.0f),
                         center.y + std::sin(a) * Strokora::Ui::Theme::dp(7.0f)};
            ImVec2 p2 = {center.x + std::cos(a) * Strokora::Ui::Theme::dp(10.0f),
                         center.y + std::sin(a) * Strokora::Ui::Theme::dp(10.0f)};
            dl->AddLine(p1, p2, color, t);
        }
    } else if (icon == PanelIcon::About) {
        dl->AddCircle(
            center, Strokora::Ui::Theme::dp(9.0f), color, 24, t);
        dl->AddCircleFilled(
            {center.x, center.y - Strokora::Ui::Theme::dp(4.2f)},
            Strokora::Ui::Theme::dp(1.0f), color, 12);
        dl->AddLine(
            {center.x, center.y - Strokora::Ui::Theme::dp(0.8f)},
            {center.x, center.y + Strokora::Ui::Theme::dp(5.0f)},
            color, t);
    }
}

void ClickGui::drawStartup(bool isFailed) {
    const ImVec2 winPosition = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const StartupFailureText failure = isFailed
        ? startupFailureText((_runtimeInfo ? _runtimeInfo->statusText() : std::string{}))
        : StartupFailureText{};
    const char* title = isFailed ? failure.title.c_str() : "启动中";
    const float titleSize = Strokora::Ui::Theme::dp(27.0f);
    const ImVec2 titleExtent = ImGui::GetFont()->CalcTextSizeA(
        titleSize, FLT_MAX, 0.0f, title);
    const char* detail = isFailed ? failure.detail.c_str()
        : "正在连接游戏运行环境并安装功能，请稍候…";
    const float detailSize = Strokora::Ui::Theme::dp(16.5f);
    const float wrapWidth = (std::min)(Strokora::Ui::Theme::dp(560.0f),
        winSize.x - Strokora::Ui::Theme::dp(96.0f));
    const auto detailLayout = layoutStartupDetail(*ImGui::GetFont(), detailSize,
        wrapWidth, Strokora::Ui::Theme::dp(12.0f), detail);
    ImVec2 center = {
        winPosition.x + winSize.x * 0.5f,
        winPosition.y + winSize.y * 0.5f -
            Strokora::Ui::Theme::dp(isFailed ? 76.0f : 36.0f)};
    float controlsReserve = 0;
    const float requiredBottom = center.y + Strokora::Ui::Theme::dp(72.0f) +
        titleExtent.y + detailLayout.height + controlsReserve;
    const float maximumBottom = winPosition.y + winSize.y - Strokora::Ui::Theme::dp(32.0f);
    center.y -= (std::max)(0.0f, requiredBottom - maximumBottom);
    const ImVec4 accent = isFailed
        ? Strokora::Ui::Theme::palette().bad
        : Strokora::Ui::Theme::palette().primary;
    const ImU32 accentColor =
        ImGui::ColorConvertFloat4ToU32(accent);

    if (isFailed) {
        const float radius = Strokora::Ui::Theme::dp(30.0f);
        drawList->AddCircle(
            center, radius, accentColor, 48,
            Strokora::Ui::Theme::dp(3.0f));
        const float markHalf = Strokora::Ui::Theme::dp(9.0f);
        drawList->AddLine(
            {center.x - markHalf, center.y - markHalf},
            {center.x + markHalf, center.y + markHalf},
            accentColor, Strokora::Ui::Theme::dp(3.0f));
        drawList->AddLine(
            {center.x + markHalf, center.y - markHalf},
            {center.x - markHalf, center.y + markHalf},
            accentColor, Strokora::Ui::Theme::dp(3.0f));
    } else {
        const float time = static_cast<float>(ImGui::GetTime());
        const float start = std::fmod(time * 3.2f, 6.2831853f);
        drawList->PathArcTo(
            center,
            Strokora::Ui::Theme::dp(30.0f),
            start,
            start + 4.8f,
            40);
        drawList->PathStroke(
            accentColor, Strokora::Ui::Theme::dp(3.0f));
        drawBrandIcon(drawList, center);
    }

    const float titleY = center.y + Strokora::Ui::Theme::dp(55.0f);
    drawList->AddText(
        ImGui::GetFont(), titleSize,
        {center.x - titleExtent.x * 0.5f, titleY},
        ImGui::ColorConvertFloat4ToU32(
            Strokora::Ui::Theme::palette().onSurface),
        title);

    const float detailY =
        titleY + titleExtent.y + Strokora::Ui::Theme::dp(17.0f);
    const ImU32 detailColor = ImGui::ColorConvertFloat4ToU32(
        Strokora::Ui::Theme::palette().onSurfaceMuted);
    for (const auto& row : detailLayout.rows) {
        drawList->AddText(
            ImGui::GetFont(), detailSize,
            {center.x - row.width * 0.5f, detailY + row.top},
            detailColor, row.text.data(), row.text.data() + row.text.size());
    }

}

}
