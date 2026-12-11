#pragma once

#include "interface/canvas.h"
#include "interface/palette.h"


#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <imgui.h>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;


namespace Strokora::Ui::Animation {


class Channel {
public:
    Channel() = default;

    float step(float target, float deltaTime) noexcept {
        if (_halfLife <= 0.0f || deltaTime <= 0.0f) {
            _current = target;
            return _current;
        }
        const float interpolation =
            1.0f - std::pow(0.5f, deltaTime / _halfLife);
        _current += (target - _current) * interpolation;
        return _current;
    }

    void snapTo(float value) noexcept { _current = value; }
    float current() const noexcept { return _current; }

    void setHalfLife(float halfLife) noexcept { _halfLife = halfLife; }

private:
    float _current = 0.0f;
    float _halfLife = 0.10f;
};


class Registry {
public:
    static Registry& get() noexcept {
        static Registry registry;
        return registry;
    }

    Channel& acquire(std::string_view key,
                     float initial    = 0.0f,
                     float halfLife  = 0.10f) noexcept {
        std::string keyString(key);
        auto [iterator, inserted] =
            _channels.try_emplace(std::move(keyString));
        if (inserted) {
            iterator->second.snapTo(initial);
            iterator->second.setHalfLife(halfLife);
        }
        return iterator->second;
    }

    void clear() noexcept { _channels.clear(); }

private:
    std::unordered_map<std::string, Channel> _channels;
};

inline Channel& channel(std::string_view key,
                        float initial   = 0.0f,
                        float halfLife = 0.10f) noexcept {
    return Registry::get().acquire(key, initial, halfLife);
}

}

namespace Strokora::Ui::Notifications {

void insert(const char* message);
void render();

}


namespace Strokora::Ui::Theme {
    constexpr float ConDisabledAlpha = 0.60f;
    constexpr float ConTextLineHeight = 1.45f;

    constexpr float ConSpacingExtraSmall = 4.0f, ConSpacingSmall = 8.0f;
    constexpr float ConSpacingMedium = 12.0f, ConSpacingLarge = 16.0f;
    constexpr float ConSpacingExtraLarge = 24.0f;

    constexpr float ConRadiusSmall = 7.0f, ConRadiusMedium = 10.0f;
    constexpr float ConRadiusLarge = 14.0f, ConRadiusExtraLarge = 22.0f;

    constexpr float ConHeaderHeight = 86.0f;
    constexpr float ConSidebarWidth = 190.0f;
    constexpr float ConContentPaddingX = 26.0f;
    constexpr float ConContentPaddingY = 24.0f;
    constexpr float ConToggleWidth = 42.0f;
    constexpr float ConToggleHeight = 22.0f;
    constexpr float ConControlGap = 11.0f;
    constexpr float ConFeatureCardPaddingY = 15.0f;
    constexpr float ConFeatureCardTextOffsetY = -1.0f;

    constexpr float ConTextPage = 22.0f;
    constexpr float ConTextBrand = 20.0f;
    constexpr float ConTextSection = 17.0f;
    constexpr float ConTextNavigation = 16.0f;
    constexpr float ConTextBody = 16.0f;
    constexpr float ConTextDescription = 14.0f;
    constexpr float ConTextCaption = 12.0f;

    class FontScope final {
    public:
        explicit FontScope(float logicalSize);
        ~FontScope();
        FontScope(const FontScope&) = delete;
        FontScope& operator=(const FontScope&) = delete;
    };

    void setDpiScale(float scale);
    float dpiScale();
    float dp(float value);
    ImVec2 dp(ImVec2 value);
    void setShortcutFont(ImFont* font);
    ImFont* shortcutFont();

    void apply();
    void glassSheen(ImDrawList&, ImVec2 minimum, ImVec2 maximum, float radius,
                    float hover = 0.0f, bool held = false, float lighting = 1.0f);

    bool toggle(const char* id, bool* isEnabled,
                ImVec4 onColor = palette().primary);
    bool primaryButton(const char* label, ImVec2 size = {0, 0});
    bool ghostButton(const char* label, ImVec2 size = {0, 0});
    struct ActionFeedback {
        bool awaiting = false;
        std::uint64_t completion = 0;
        double successUntil = 0, blockedUntil = 0, retryAfter = 0;
        Animation::Channel check, hover;

        void requested(bool accepted, std::uint64_t previousCompletion);
        bool update(bool ready, std::uint64_t currentCompletion, bool succeeded);
    };
    bool actionButton(const char* label, ActionFeedback& action, bool ready, bool pending, bool primary = true);
    bool shortcutButton(const char* label, ImVec2 size = {0, 0},
                        bool isSelected = false);
    bool dangerButton(const char* label, ImVec2 size = {0, 0});
    void statusPill(const char* text, ImVec4 color);
    void beginCard(const char* id, ImVec2 size = {0, 0},
                    ImGuiWindowFlags flags = 0,
                    ImVec2 padding = {ConSpacingLarge, ConSpacingLarge});
    void endCard(float itemSpacingY = -1.0f);
    void cardHeader(const char* title);
    void mutedText(const char* text);
}


#include <cstdint>

namespace Strokora::Ui {

enum class MainMenu : std::uint32_t {
    Enhancements = 1u << 1,
    Settings = 1u << 3,
    About = 1u << 6,
};

}

namespace Strokora::Ui {

void initializeRuntimeVersion(std::string version);
std::string runtimeVersionText();

}


namespace Strokora::Ui::Panels {

enum class PanelIcon {
    Enhancements,
    Settings,
    About,
};

struct PanelMetadata {
    const char* id;
    const char* navigationTitle;
    const char* pageTitle;
    PanelIcon icon;
};

class IPanel {
public:
    virtual ~IPanel() = default;
    virtual void draw() = 0;
    virtual bool drawPageHeader(ImVec2) { return false; }
    virtual float pageHeaderActionWidth() const { return 0.0f; }
    virtual void drawPageHeaderAction(ImVec2) {}
    virtual bool fillsContentViewport() const { return false; }
    virtual bool canReturnToParentPage() const { return false; }
    virtual void returnToParentPage() {}
    virtual void onNavigationSelected() {}
    virtual void onUiClosed() {}
};

using PanelFactory = std::unique_ptr<IPanel> (*)();

struct PanelDefinition {
    PanelMetadata metadata;
    PanelFactory factory;
};

}

namespace Strokora::Ui::PanelWidgets {

bool parentBreadcrumb(ImVec2 position, const char* parent, const char* current);

struct TextSpan {
    std::string text;
    ImVec4 color{};
    bool isStrong = false;
};

using TextSpans = std::vector<TextSpan>;

void beginList(const char* id);
void endList();
void beginRow(const char* id);
void endRow();
float logicalWidth();
void beginColumn(const char* id, ImVec2 size);
void wrappedText(const TextSpans& spans, float textRight = 0.0f);
ImVec2 measureWrappedText(const TextSpans& spans, float width);
void helpIcon(const TextSpans& description, ImVec2 position, const char* id);
bool toggleRow(const char* title,
                const char* id, bool* isEnabled, ImVec4 onColor = Strokora::Ui::Theme::palette().primary,
                bool isAvailable = true, const char* error = nullptr,
                ImVec4 titleColor = Strokora::Ui::Theme::palette().onSurface);
bool toggleRow(const char* title, const TextSpans& description,
               const char* id, bool* isEnabled, ImVec4 onColor,
               bool isAvailable, const char* error,
               ImVec4 titleColor = Strokora::Ui::Theme::palette().onSurface, bool showHelp = false,
               const char* titleNote = nullptr);
bool toggleRowWithAction(
    const char* title,
    const char* id, bool* isEnabled, bool* isActionPressed,
    ImVec4 onColor, bool isAvailable, const char* error,
    const TextSpans& description = {});
void emptyState(const char* title, const char* description,
                 float logicalHeight);
void metricCard(const char* id, const char* label, const char* value,
                 ImVec4 color);
}


#include "runtime/contract/modules.h"
#include "runtime/contract/settings.h"
#include "runtime/contract/info.h"
#include "runtime/game/contract/shortcuts.h"
#include "runtime/contract/click.h"
#include "modules/native_layers/contract/model.h"
#include "modules/canvas_transform/contract.h"
#include "modules/immersive_mode/contract.h"

#include <atomic>

namespace Strokora::Ui {

bool isShortcutCaptureActive() noexcept;

class ClickGui {
public:
    static ClickGui& instance();
    void bindRuntimeViews(const Game::RuntimeInfoSource& info,
        const Game::ShortcutSource& shortcuts, const Game::RightClickPolicy& rightClick) noexcept;

    void init(float dpiScale, std::function<std::optional<float>()> pendingDpi = {});
    void prepareInitialDpi();
    void render();
    void shutdown();
    void toggle();
    void setSuppressed(bool isSuppressed);
    bool isSuppressed() const {
        return _isSuppressed.load(std::memory_order_acquire);
    }
    bool isVisible() const {
        return !isSuppressed() &&
               _isVisible.load(std::memory_order_acquire);
    }
    bool shouldRender() const {
        return !isSuppressed() && (isVisible() || _isFadingOut.load(std::memory_order_acquire));
    }
    bool isMousePassthrough() const {
        return _isMousePassthrough.load(std::memory_order_acquire);
    }
    void setMousePassthrough(bool isEnabled) {
        _isMousePassthrough.store(isEnabled, std::memory_order_release);
    }
    bool isGameMouseBlocked() const {
        return isVisible() && !isMousePassthrough();
    }
    void addPanel(const Panels::PanelDefinition& definition);

private:
    class PanelEntry {
    public:
        PanelEntry(
            Panels::PanelMetadata metadata,
            std::unique_ptr<Panels::IPanel> panel);

        const Panels::PanelMetadata& metadata() const noexcept {
            return _metadata;
        }
        Panels::IPanel& panel() noexcept {
            return *_panel;
        }

    private:
        Panels::PanelMetadata _metadata;
        std::unique_ptr<Panels::IPanel> _panel;
    };

    ClickGui() = default;
    PanelEntry* activePanel();
    void drawStartup(bool isFailed);
    void drawSidebar();
    void drawContent();
    void prepareContentScroll(ImVec2 size);
    void drawHeader();
    void drawFrameOutline();
    void drawBrandIcon(ImDrawList* drawList, ImVec2 center);
    void drawNavIcon(ImDrawList* drawList, Panels::PanelIcon icon,
                       ImVec2 center, ImU32 color);
    void notifyUiClosed();

    std::vector<PanelEntry> _panels;
    const Game::RuntimeInfoSource* _runtimeInfo = nullptr;
    const Game::ShortcutSource* _shortcuts = nullptr;
    const Game::RightClickPolicy* _rightClick = nullptr;
    int _activeIndex = 0;
    ImGuiID _contentWindowId = 0;
    struct ContentScroll {
        float position = 0, target = 0, applied = 0, dpi = 0;
        ImVec2 size{};
        int frame = -1, panel = -1;
        bool valid = false;
    } _contentScroll;
    struct ContentMotion {
        float elapsed = 0.25f, dpi = 0;
        ImVec2 size{}, position{};
        int frame = -1, panel = -1;
        bool secondary = false;
    } _contentMotion;
    std::atomic<bool> _isVisible{false};
    std::atomic<bool> _isFadingOut{false};
    float _visibilityProgress = 0.0f;
    std::atomic<bool> _isSuppressed{false};
    std::atomic<bool> _isMousePassthrough{false};
    bool _isRestorePositionPending = false;
    bool _isFocusPending = false;
    bool _hasWindowPosition = false;
    ImVec2 _restoreWindowPosition = {0.0f, 0.0f};
    std::function<std::optional<float>()> _pendingDpi;
};

struct ModuleMenuBinding {
    Core::ModuleId id{};
    MainMenu menu = MainMenu::Enhancements;
    const char* title = "";
    const char* description = "";
    const char* warning = "";
    int order = 0;
    Core::ModuleControl control = Core::ModuleControl::Toggle;
};

class MenuCatalog final {
public:
    static std::vector<ModuleMenuBinding> pluginBindings(const Core::ModuleAdmin& modules);
    static std::optional<ModuleMenuBinding> find(const Core::ModuleAdmin& modules, Core::ModuleId id);

    static void registerMenus(ClickGui& gui);
};

}


#include "interface/immersion.h"
#include "interface/layers.h"

namespace Strokora::Ui::Overlay {

class PaletteFillOverlayService final {
public:
    void renderDragSwatch(
        std::uint32_t packedRgb,
        std::uint16_t normalizedX,
        std::uint16_t normalizedY);
};

class ImmersiveOverlayService final {
public:
    explicit ImmersiveOverlayService(ImmersiveOverlayPort& port) : _port(port) {}
    void renderToggle(const std::string& reconnectNotice) noexcept;

private:
    ImmersiveOverlayPort& _port;
    std::string _previousNotice;
    double _noticeVisibleUntil = 0;
    std::optional<std::uint64_t> _pressedGeneration;
    std::uint64_t _observedGeneration = 0;
    bool _suppressUntilRelease = false;
};

class LayerOverlayService final {
public:
    void onOverlayFrame() noexcept;
    void publishLayerSelector(const Game::Capabilities::LayerSelectorModel& model) { _exchange.publish(model); }
    Game::Capabilities::LayerCommand renderLayerSelector();
    bool isLayerSelectorRequestCurrent(const Game::Capabilities::LayerCommand& command) const noexcept { return _exchange.isCurrent(command); }
    void setInputAvailable(bool available) noexcept { _exchange.setInputAvailable(available); }
    void invalidateLayout() noexcept { _exchange.invalidateLayout(); }
    void resetLayerSelector() noexcept;
    void restoreLayerSelectorGeometry(std::uint16_t normalizedX,
        std::uint16_t normalizedY,
        std::uint16_t normalizedWidth,
        std::uint16_t normalizedHeight, bool virtualBoard = false) noexcept;
    void resetLayerSelectorGeometry() noexcept;
    bool consumeLayerSelectorGeometry(std::uint16_t& normalizedX,
        std::uint16_t& normalizedY,
        std::uint16_t& normalizedWidth,
        std::uint16_t& normalizedHeight, bool virtualBoard = false) noexcept;
    bool isLayerSelectorActive() const noexcept;
    bool isLayerSelectorHit(float x, float y) const noexcept;

private:
    void applyLayerSelectorGeometryRequest(bool virtualBoard) noexcept;
    void publishLayerSelectorGeometry(float x,
        float y,
        float width,
        float height,
        float displayWidth,
        float displayHeight) noexcept;
    void publishLayerSelectorBounds(
        const LayerOverlayFrame& frame,
        float minX,
        float minY,
        float maxX,
        float maxY) noexcept;

    LayerOverlayState _exchange;
    void clearLayerDrag() noexcept;
    std::uint64_t _layerLayoutVersion = 0;
    std::uint64_t _warningFrameVersion = 0;
    std::uint64_t _warningVirtualGeneration = 0;
    int _armedClearLayerId = 0;
    int _draggingLayerId = 0;
    float _dragGrabOffsetY = 0.0f;
    LayerOverlayFrame _dragFrame;
    Game::Capabilities::LayerCommand _pendingReorder;
    bool _isSuppressInteractionUntilRelease = false;
    bool _isSelectorGeometryKnown = false;
    bool _isRestoreSelectorGeometryPending = false;
    bool _isForceSelectorGeometryPending = false;
    bool _isForceSelectorGeometryCentered = false;
    bool _isSelectorGeometryDirty = false;
    std::uint16_t _forcedPositionX = 0;
    std::uint16_t _forcedPositionY = 0;
    std::uint16_t _forcedWidth = 0;
    std::uint16_t _forcedHeight = 0;
    float _selectorPositionX = 0.0f;
    float _selectorPositionY = 0.0f;
    float _selectorWidth = 0.0f;
    float _selectorHeight = 0.0f;
    std::atomic<double> _hiddenLayerDrawWarningUntil{0.0};
    std::atomic<bool> _isCancelInteractionPending{false};
    std::mutex _geometryMutex;
    struct GeometryProfile {
        bool valid = false;
        bool restorePending = false;
        bool savePending = false;
        std::uint16_t x = 0, y = 0, width = 0, height = 0;
    };
    GeometryProfile _geometryProfiles[2];
    bool _virtualGeometry = false;
};

class CanvasTransformOverlayService final {
public:
    void publish(
        const Game::Capabilities::CanvasTransformOverlayModel& model)
        noexcept;
    bool consumeNavigationRequest(
        std::uint16_t& normalizedLeft,
        std::uint16_t& normalizedTop) noexcept;
    void reset() noexcept;
    void render() noexcept;
    bool isActive() const noexcept;
    bool isHit(float x, float y) const noexcept;
    bool isCanvasHit(float x, float y) const noexcept;
    void setInputAvailable(bool available) noexcept { _exchange.setInputAvailable(available); }
    void invalidateLayout() noexcept { _exchange.invalidateLayout(); }
    bool tryGetClientSize(int& width, int& height) const noexcept { return _exchange.tryGetClientSize(width, height); }
private:
    CanvasOverlayState _exchange;
};

}
