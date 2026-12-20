#include "interface/brushes.h"
#include "interface/brand.h"
#include "interface/interface.h"
#include "interface/viewport.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Strokora::Ui::Overlay {
using namespace Game::BrushPalette;

namespace {
constexpr float ConMargin = 13, ConHeader = 34, ConGap = 5, ConSample = 52;
constexpr float ConRowGap = 9, ConParameterRow = 36;
constexpr float ConPanelBase = 2*ConMargin + ConHeader + 2*ConGap + ConSample + ConRowGap;
}

BrushLayout layoutBrushes(const Model& model, ImVec2 display, float dpi) {
    const auto& a = model.anchor;
    if (!a.visible() || display.x <= 0 || display.y <= 0 || dpi <= 0 || !std::isfinite(dpi)) return {};
    const auto viewport = fitGameViewport(display, a.width, a.height);
    const auto origin = viewport.minimum;
    const float scale = viewport.size.y / a.height;
    const float gap = std::round(std::max(5 * dpi, (a.right - a.left) * scale * .18f));
    const float native = (a.bottom - a.top) * scale;
    const float edge = std::max(6 * dpi, native * .26f);
    const float top = origin.y + a.safeTop * scale + (a.belowWidth() ? std::max(edge, native * .4f) : edge);
    const float bottom = origin.y + (a.safeBottom > 0 ? a.safeBottom * scale : viewport.size.y) - edge;
    const float span = bottom - top;
    if (span < dpi * 50) return {};
    BrushLayout result;
    result.button = {origin.x + (a.left + a.right) * scale * .5f, origin.y + (a.top + a.bottom) * scale * .5f};
    const float padding = result.padding = std::round(std::max(3 * dpi, native * .074f));
    const float ideal = std::clamp(native * (a.mode == 3 ? 1.05f : 1.28f), 36 * dpi, 78 * dpi);
    int rows = 0, selectedRow = -1;
    for (int i = 0; i < ConStripCount; ++i) {
        if (!a.shows(i)) continue;
        if (i == model.selected) selectedRow = rows;
        ++rows;
    }
    result.row = std::floor(std::max(30 * dpi, std::min(ideal, (span - padding * 2) / rows)));
    const float contentHeight = result.row * rows + padding * 2;
    result.scroll = contentHeight > span;
    result.size = {std::round(result.row + padding * 2 + (result.scroll ? 8 * dpi : 0)), std::min(contentHeight, span)};
    const float railGap = std::max(gap, native * (a.mode == 2 ? .52f : a.mode == 3 ? .57f : a.mode == 4 ? .34f : .74f));
    const float x = std::round(origin.x + std::max(a.railRight, a.right) * scale + railGap);
    if (x + result.size.x > origin.x + viewport.size.x - gap) return {};

    const float spare = span - result.size.y;
    const float y = std::clamp(result.button.y - result.size.y * .5f, top, top + spare);
    const float balance = a.belowWidth() ? 0.f : std::clamp(result.size.y / span, .33f, .68f);
    result.origin = {x, std::round(y + (top + spare * .5f - y) * balance)};
    if (model.details && selectedRow >= 0) {
        const float panelX = x + result.size.x + std::max(gap,10*dpi);
        const float width = std::min(280 * dpi, origin.x + viewport.size.x - gap - panelX);
        if (width < 221 * dpi) return result;
        int options = 0;
        for (int i = 0; i < ConFields; ++i) if (ConPresets[model.selected].field(i).label) ++options;
        const float height = std::min(span, std::round(ConPanelBase * dpi + options * std::round(ConParameterRow * dpi)));
        const float center = result.origin.y + padding + result.row * (selectedRow + .5f);
        result.panel = {panelX, std::round(std::clamp(center - height * .42f, top, std::max(top, bottom - height)))};
        result.panelSize = {width, height};
    }
    return result;
}

void Brushes::invalidateLocked() {
    _bounds = {};
    _pending = {};
    ++_revision;
}

void Brushes::publish(const Model& model) noexcept {
    std::lock_guard<std::mutex> lock(_mutex);

    const auto& old = _model.anchor;
    const auto& a = model.anchor;
    if (old.session != a.session || old.mode != a.mode || old.width != a.width || old.height != a.height ||
        old.left != a.left || old.top != a.top || old.right != a.right || old.bottom != a.bottom ||
        old.railRight != a.railRight || old.safeTop != a.safeTop || old.safeBottom != a.safeBottom ||
        old.shows(ConGradient) != a.shows(ConGradient) || old.shows(ConSelection) != a.shows(ConSelection) ||
        old.canPush() != a.canPush() || old.busy() != a.busy() || old.belowWidth() != a.belowWidth() ||
        _model.open != model.open || _model.details != model.details || (model.details && _model.selected != model.selected))
        invalidateLocked();
    _model = model;
}

void Brushes::invalidateLayout() noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    invalidateLocked();
}

void Brushes::setInputAvailable(bool available) noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    if (available != _available) {
        _available = available;
        invalidateLocked();
    }
}

bool Brushes::active() const noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    return _available && _bounds.size.x > 0;
}

bool Brushes::hit(float x, float y) const noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    const auto inside = [x, y](ImVec2 p, ImVec2 size) {
        return x >= p.x && x < p.x + size.x && y >= p.y && y < p.y + size.y;
    };
    return _available && (inside(_bounds.origin, _bounds.size) || inside(_bounds.panel, _bounds.panelSize));
}

Command Brushes::consume() noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    auto command = _pending;
    command.options = _bounds.options;
    _pending = {};

    if (command.action == Command::Action::Set)
        _model.values[command.column] = command.value;
    return command;
}

namespace {
using Action = Command::Action;

void drawSample(ImDrawList& list, ImVec2 p, ImVec2 size, Kind kind, const Profile& v, int rgb) {
    const float h = size.y;
    const float r = std::clamp(std::sqrt(std::max(1, v[0]) / 99.f) * h * .37f, 1.0f, h * .37f);
    const auto ink = [rgb](int alpha) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha); };
    const float luminance = ((rgb >> 16)&255)*.213f + ((rgb >> 8)&255)*.715f + (rgb&255)*.072f;
    const auto& bg = Theme::palette().popupBackground;
    if (std::abs(luminance - 255.f*(bg.x*.213f+bg.y*.715f+bg.z*.072f))<60 && kind!=Kind::Push) {
        const auto back = luminance>128 ? IM_COL32(83,96,118,255) : IM_COL32(228,234,245,255);
        list.AddLine({p.x+h*.5f,p.y+h*.5f},{p.x+size.x-h*.5f,p.y+h*.5f},back,h);
        list.AddCircleFilled({p.x+h*.5f,p.y+h*.5f},h*.5f,back);
        list.AddCircleFilled({p.x+size.x-h*.5f,p.y+h*.5f},h*.5f,back);
    }
    const float span = size.x - h;
    if (kind == Kind::Push) {
        for (int i = -5; i <= 5; ++i) {
            const float x = p.x + size.x * .5f + i * span * .085f;
            const float bend = r * v[3] * .028f * std::exp(-i*i*(.035f+.002f*v[4]));
            list.AddBezierCubic({x,p.y+h*.12f},{x+bend,p.y+h*.28f},{x+bend,p.y+h*.72f},{x,p.y+h*.88f},
                ImGui::GetColorU32(Theme::palette().primary), std::max(1.f,h*.036f));
        }
        return;
    }
    if (kind == Kind::Spray) {

        static const auto grains = [] {
            std::array<ImVec2, 640> sample{};
            std::uint32_t state = 721941;
            auto random = [&state] {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                return static_cast<float>(state >> 8) / 16777216.f;
            };
            for (auto& point : sample)
                point = {random(), (random() + random() - 1.f)};
            return sample;
        }();
        const int count = std::clamp(int(v[4] * (2.f + .044f * v[3])), 1, int(grains.size()));
        const float dot = h * (.013f + v[5] * .00025f);
        for (int i = 0; i < count; ++i) {
            const auto grain = grains[i];
            const float x = p.x + h*.5f + grain.x * span;
            const float y = p.y + h*.5f + grain.y * r;
            const float d = dot * (.72f + .14f * (i % 5));
            list.AddCircleFilled({x,y},d,ink(235),8);
        }
        return;
    }
    std::array<ImVec2, 130> contour{};
    for (int i = 0; i <= 64; ++i) {
        float t = i / 64.f;
        float wave = std::sin(6.2831853f*t);
        float variation = std::clamp(.56f + .38f * wave + .06f * std::sin(t*12.f), .06f, 1.f);
        if (kind == Kind::Nib) variation = std::max(0.f, (variation - v[6]*.01f)/(1.f-v[6]*.01f));
        float minimum = kind == Kind::Liner ? v[4]/100.f : kind == Kind::Nib ?
            (v[5] ? std::min(1.f, float(v[5])/std::max(1,v[0])) : .08f) : .18f;
        float width = r * (1.f - (1.f - minimum) * v[1] / 100.f * (1.f - variation));
        if (kind == Kind::Nib || kind == Kind::Ink || kind == Kind::Pencil) {
            const bool hair = kind == Kind::Ink;
            const float head = (hair ? v[5] : kind == Kind::Pencil ? v[4] : v[3]) * .004f + .03f;
            const float tail = (hair ? v[6] : v[4]) * .004f + .03f;
            width *= std::min({1.f,t/head,(1.f-t)/tail});
            if (hair) width *= 1.f - v[4]*.004f * (1.f - t);
            if (kind == Kind::Pencil) width *= v[3] / 100.f;
        }
        float slope = std::cos(6.2831853f*t) * h / std::max(1.f,span) * .95f;
        float angle = kind == Kind::Marker ? v[3]*.017453293f : std::atan(slope) + 1.5707963f;
        if (kind == Kind::Flat) width *= 1.f - v[3] * .006f;
        if (kind == Kind::Marker) width *= 1.f - .45f * (1.f - v[4] / 100.f);
        const float x = p.x + h*.5f + t*span;
        const float y = p.y + h*(.5f + .15f*wave);
        const float dx = std::cos(angle)*width, dy = std::sin(angle)*width;
        ImVec2 a{x-dx,y-dy}, b{x+dx,y+dy};
        contour[i]=a;
        contour[129-i]=b;
        if ((i == 0 || i == 64) && (kind == Kind::Liner || kind == Kind::Ordinary))
            list.AddCircleFilled({x,y},width * (kind == Kind::Liner ? v[3]/100.f : 1.f),ink(255));
    }
    int skip = kind == Kind::Ink || kind == Kind::Pencil || kind == Kind::Nib ? 1 : 0;
    if (skip) for (int j=65;j<129;++j) contour[j]=contour[j+1];
    list.AddConcavePolyFilled(contour.data(),static_cast<int>(contour.size())-2*skip,ink(255));
}

void toolTooltip(const char* name,const char* action,ImVec2 at,float dpi) {
    ImGui::SetNextWindowPos(at,ImGuiCond_Always,{0,.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{12*dpi,8*dpi});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding,9*dpi);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7*dpi,0});
    ImGui::PushStyleColor(ImGuiCol_PopupBg,Theme::palette().helpBackground);
    ImGui::PushStyleColor(ImGuiCol_Text,Theme::palette().helpText);
    if (ImGui::BeginTooltip()) {
        ImGui::TextUnformatted(name);
        if (action) {
            ImGui::SameLine();
            ImGui::TextColored(Theme::palette().helpShortcut,"%s",action);
        }
        ImGui::EndTooltip();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}
}

static void renderFillToolHint(int snapshot) {
    if (snapshot<=0 || !ImGui::GetCurrentContext() || ImGui::IsMouseDown(0)) return;
    constexpr const char* names[]={"单层（仅当前图层）","全层（所有可编辑图层）","选区渐变","起始色","终点色","拖动取色或点击进入调色板"};
    const int id=snapshot>>28;
    if (id<1 || id>6) return;
    const auto display=ImGui::GetIO().DisplaySize;
    const float dpi=Theme::dpiScale();
    const float x=((snapshot>>14)&16383)/16383.f*display.x;
    const float y=(snapshot&16383)/16383.f*display.y;
    toolTooltip(names[id-1],nullptr,{x+10*dpi,y},dpi);
}

void Brushes::render() {
    if (!ImGui::GetCurrentContext()) return;
    const auto display = ImGui::GetIO().DisplaySize;
    const float dpi = Theme::dpiScale();
    Model model;
    std::uint64_t revision;
    bool enabled;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (display.x != _display.x || display.y != _display.y || dpi != _dpi) {
            invalidateLocked();
            _display = display;
            _dpi = dpi;
        }
        model = _model;
        if (_pending.action == Command::Action::Set)
            model.values[_pending.column] = _pending.value;
        revision = _revision;
        enabled = _available;
    }

    const int previousMutedHint = _hintSession == model.anchor.session ? _mutedHint : -1;
    _hintSession = model.anchor.session;
    _mutedHint = -1;
    if (!model.open || !model.anchor.visible() || model.selected < 0 || model.selected >= ConCount) return;
    auto layout = layoutBrushes(model, display, dpi);
    if (layout.size.x <= 0) return;
    if (model.anchor.activeTool() >= ConCount) renderFillToolHint(model.anchor.scopeHint);
    if (_shown != revision) {
        _release = ImGui::IsMouseDown(0);
        _editing = -1;
        _shown = revision;
    }
    if (!ImGui::IsMouseDown(0)) _release = false;
    Command command;
    const auto& colors = Theme::palette();
    constexpr auto ConFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing;
    const float pad = layout.padding;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, layout.row * .28f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.f,dpi*.75f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0,0});
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 8*dpi);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, colors.surfaceContainerLow);
    ImGui::PushStyleColor(ImGuiCol_Border, colors.outlineVariant);
    ImGui::PushStyleColor(ImGuiCol_Text, colors.onSurface);
    ImGui::SetNextWindowPos(layout.origin);
    ImGui::SetNextWindowSize(layout.size);
    if (ImGui::Begin("##BrushPaletteStrip", nullptr, ConFlags | (layout.scroll ? 0 : ImGuiWindowFlags_NoScrollbar))) {
        ImGui::BeginDisabled(!enabled || _release || model.anchor.busy());
        for (int i = 0; i < ConStripCount; ++i) {
            if (!model.anchor.shows(i)) continue;
            const bool selected = i<ConCount ? model.anchor.brush() && model.selected==i : model.anchor.activeTool()==i;
            const bool blocked = i == static_cast<int>(Kind::Push) && !model.anchor.canPush();
            const float row = layout.row;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            ImGui::BeginDisabled(blocked);
            const bool picked = ImGui::InvisibleButton("##brush", {row,row});
            if (picked) command = {Action::Pick, 0, i};
            auto& list = *ImGui::GetWindowDrawList();
            const bool hot = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            const ImVec2 center{p.x+row*.5f,p.y+row*.5f};
            if (i>=ConCount && (selected || picked) && ImGui::IsItemVisible() &&
                center.y>=layout.origin.y && center.y<layout.origin.y+layout.size.y) {
                const auto view=fitGameViewport(display,model.anchor.width,model.anchor.height);
                layout.options={i,
                    static_cast<int>(std::round((layout.origin.x+layout.size.x-view.minimum.x)*model.anchor.width/view.size.x)),
                    static_cast<int>(std::round((center.y-view.minimum.y)*model.anchor.height/view.size.y))};
            }
            const float inset = row * .036f;
            const ImVec2 p1{p.x+inset,p.y+inset}, p2{p.x+row-inset,p.y+row-inset};
            if (selected || hot) list.AddRectFilled(p1,p2,
                ImGui::GetColorU32(selected ? colors.primarySoft : colors.surface),row*.22f);
            if (selected) list.AddRect(p1,p2,ImGui::GetColorU32(
                ImGui::ColorConvertFloat4ToU32(colors.primary),.55f),row*.22f,std::max(1.f,dpi));
            constexpr const char* tools[]={"渐变上色工具","选区渐变","矩形选区","套索选区"};
            const char* title = i<ConCount ? ConPresets[i].title : tools[i-ConCount];
            if (!Brand::drawBrush(list, i, center, std::round(row*.83f))) {
                const char* label = title;
                const float font = std::min(ImGui::GetFontSize(),row*.88f*ImGui::GetFontSize()/ImGui::CalcTextSize(label).x);
                list.AddText(ImGui::GetFont(),font,{p.x+row*.06f,p.y+(row-font)*.5f},ImGui::GetColorU32(colors.onSurface),label);
            }
            if (picked || (hot && previousMutedHint == i)) _mutedHint = i;
            if (hot && _mutedHint != i && !ImGui::IsMouseDown(0) && !(selected && model.details))
                toolTooltip(title, blocked ? "当前画板不可液化" : selected && i<ConCount ? "点击调整" : nullptr,
                    {layout.origin.x+layout.size.x+10*dpi,center.y},dpi);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }
    ImGui::End();
    if (layout.panelSize.x > 0) {
        ImGui::SetNextWindowPos(layout.panel);
        ImGui::SetNextWindowSize(layout.panelSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18*dpi, ConMargin*dpi});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 15*dpi);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, colors.popupBackground);
        if (ImGui::Begin("##BrushPaletteDetails", nullptr, ConFlags)) {
            ImGui::BeginDisabled(!enabled || _release || model.anchor.busy());
            const auto& preset = ConPresets[model.selected];
            auto& list = *ImGui::GetWindowDrawList();
            const auto start = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            const float end = start.x + width;
            const float font = ImGui::GetFontSize();
            const float header = ConHeader*dpi;
            const float labelY = start.y + header*.5f;
            const float titleSize = font*1.14f;
            const auto text = ImGui::GetColorU32(colors.onSurface);
            const auto muted = ImGui::GetColorU32(colors.onSurfaceVariant);
            list.AddText(ImGui::GetFont(),titleSize,{start.x, std::round(labelY - titleSize*.5f)},text,preset.title);

            const char* reset = "恢复默认";
            const float padX = 10*dpi;
            const float resetX = end - ImGui::CalcTextSize(reset).x;
            ImGui::SetCursorScreenPos({resetX-padX,start.y});
            if (ImGui::InvisibleButton("##reset", {end-resetX+2*padX,header})) command = {Action::Reset};
            const bool resetHot = ImGui::IsItemHovered() || ImGui::IsItemActive();
            const auto resetColor = ImGui::GetColorU32(resetHot ? colors.primaryHover : colors.primary);
            list.AddText({resetX,std::round(labelY-font*.5f)},resetColor,reset);
            if (resetHot) {
                float underline = labelY + font*.5f + 2*dpi;
                list.AddLine({resetX,underline},{end,underline},resetColor,dpi);
            }
            const float sampleTop = start.y + (ConHeader + ConGap)*dpi;
            const float separator = sampleTop + (ConSample+ConGap)*dpi;
            list.AddLine({start.x,separator},{end,separator},ImGui::GetColorU32(colors.outlineVariant),dpi);
            const float labelWidth = std::max(74*dpi,ImGui::CalcTextSize("最小笔宽").x+12*dpi);
            const float trackLeft = start.x + labelWidth;
            const float trackRight = end - std::max(47*dpi,ImGui::CalcTextSize("100%").x+13*dpi);
            const float inset = std::round(6*dpi);
            const float grabWidth = std::round(9*dpi), grabHeight = std::round(21*dpi);
            const float hitHeight = std::round(ConParameterRow*dpi);
            float rowTop = separator + ConRowGap*dpi;
            for (int i = 0; i < ConFields; ++i) {
                const auto opt = preset.field(i);
                if (!opt.label) continue;
                const int lower = i == 0 ? (model.anchor.extended() ? 1 : 2) : opt.minimum;
                const int upper = i == 0 && !model.anchor.extended() ? 35 : opt.maximum;
                int& value = model.values[i];
                const float y = std::round(rowTop + hitHeight*.5f);
                const float baseline = std::round(y-font*.5f);
                list.AddText({start.x,baseline},muted,opt.label);
                ImGui::PushID(i);
                ImGui::SetCursorScreenPos({trackLeft-inset,rowTop});
                ImGui::InvisibleButton("##value",{trackRight-trackLeft + 2*inset,hitHeight});
                const bool active = ImGui::IsItemActive();
                const bool hot = ImGui::IsItemHovered();
                const float length = trackRight-trackLeft;
                if (active) _editing = i;
                const bool released = ImGui::IsItemDeactivated() && _editing == i;
                if ((active || released) && !_release) {
                    float t = std::clamp((ImGui::GetIO().MousePos.x-trackLeft)/length,0.f,1.f);
                    const int next = lower + int(std::round(t*(upper-lower)));
                    if (released && next != value) command = {Action::Set,i,next};
                    value = next;
                }
                if (released) _editing = -1;
                const float fraction = std::clamp(float(value-lower)/(upper-lower),0.f,1.f);
                const float x = trackLeft + fraction*length;
                const auto blue = ImGui::GetColorU32(active || hot ? colors.primaryHover : colors.primary);
                const auto track = ImGui::GetColorU32(colors.surfaceContainerLow);
                const float top = y - std::round(grabHeight*.5f);
                const float left = std::round(x - grabWidth*.5f);

                list.AddRectFilled({trackLeft-inset,y-std::round(10*dpi)},
                                   {trackRight+inset,y+std::round(10*dpi)},track,5*dpi);
                list.AddRectFilled({left,top},{left+grabWidth,top+grabHeight},blue,grabWidth*.42f);
                char buffer[32];
                const char* label = value < 0 ? "跟随" : opt.maximum == 1 ? (value ? "开启" : "关闭") :
                                    opt.maximum == 99 && value == 0 ? "自动" : nullptr;
                if (!label) {
                    const char* format = opt.maximum==99 ? "%d" : opt.maximum==179 ? "%d°" : "%d%%";
                    std::snprintf(buffer,sizeof(buffer),format,value);
                    label=buffer;
                }
                list.AddText({end-ImGui::CalcTextSize(label).x,baseline},active ? blue : text,label);
                ImGui::PopID();
                rowTop+=hitHeight;
            }
            drawSample(list,{start.x,sampleTop},{width,ConSample*dpi},
                       static_cast<Kind>(model.selected),model.values,model.anchor.rgb);
            ImGui::EndDisabled();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(5);
    std::lock_guard<std::mutex> lock(_mutex);
    if (revision != _revision || !_available) return;
    _bounds = layout;
    if (_pending.action == Action::None || (command.action == Action::Set &&
        _pending.action == Action::Set && _pending.column == command.column))
        _pending = command;
}
}
