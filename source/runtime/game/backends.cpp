#include "runtime/game/backends.h"
#include "runtime/game/layers.h"
#include "runtime/game/adapter.h"
#include "runtime/ui.h"
#include "runtime/manager.h"
#include "modules/straight_lines/contract.h"
#include "modules/stroke_smoothing/contract.h"
#include "modules/reconnect_drawing/contract.h"
#include "modules/fill_management/contract.h"
#include "modules/fill_management/internal.h"
#include "modules/level_unlock/internal.h"
#include "modules/legacy_brush/internal.h"
#include "modules/button_limits/internal.h"
#include "modules/lasso_erase/internal.h"
#include "modules/lobby_fullscreen/contract.h"
#include "modules/color_mixing/contract.h"
#include "modules/ending_guard/contract.h"
#include "modules/canvas_mask/contract.h"
#include "runtime/game/bindings/mono.h"
#include "runtime/mono/api.h"

#include <stdexcept>
#include <thread>

#include "modules/brush_palette/contract.h"
#include "host/platform.h"
#include "resources/resources.h"
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace Strokora::Game::Internal {
namespace {


class CanvasMaskBridge final : public CanvasMask::Backend {
public:
    explicit CanvasMaskBridge(MonoApi& game) : _game(game) {}
    void updateMask(bool toggle) override {
        if (!toggle && !_method) return;
        if (!_game.isReady()) throw std::runtime_error("画布遮挡桥不可用");
        if (!_method) {
            _thread = std::this_thread::get_id();
            auto* image = Strokora::Mono::monoImageLoaded("Strokora.GameBridge");
#define STROKORA_MASK_BRIDGE(SLOT, ...) \
            if (image) _method = Bindings::resolveMethod(image, Bindings::method("Strokora.GameBridge", __VA_ARGS__)).method;
#include "runtime/game/bindings/mask.inc"
#undef STROKORA_MASK_BRIDGE
            if (!_method) throw std::runtime_error("画布遮挡桥签名不匹配");
        }
        if (_thread != std::this_thread::get_id()) throw std::runtime_error("画布遮挡需要窗口主线程");
        int value = toggle ? 1 : 0;
        void* arguments[] = {&value};
        auto result = Strokora::Mono::Bridge::invoke(_method, nullptr, arguments);
        if (result.exception) throw std::runtime_error(Strokora::Mono::Bridge::describeException(result.exception));
    }
private:
    MonoApi& _game;
    std::thread::id _thread;
    void* _method = nullptr;
};

class EndingBridge final {
public:
    explicit EndingBridge(MonoApi& game) : _game(game) {}
    bool ready() {
        if (!_game.isReady()) return false;
        if (_resolved) return _available;
        _resolved = true;
        _thread = std::this_thread::get_id();
        auto* image = Strokora::Mono::monoImageLoaded("Strokora.GameBridge");
        if (!image) return false;
        _available = true;
#define STROKORA_ENDING_BRIDGE(SLOT, ...) \
        _##SLOT = Bindings::resolveMethod(image, Bindings::method("Strokora.GameBridge", __VA_ARGS__)).method; \
        _available = _available && _##SLOT != nullptr;
#include "runtime/game/bindings/endings.inc"
#undef STROKORA_ENDING_BRIDGE
        if (!_available) return false;
        bool value = false;
        _available = Bindings::readBoxedValue(invoke(_ready), &value, sizeof(value)) && value;
        return _available;
    }
    bool configure(bool enabled) {
        int value = enabled ? 1 : 0;
        void* arguments[] = {&value};
        return integer(invoke(_configure, arguments)) == 1;
    }
    bool setup(EndingGuard::ManagerRef manager) {
        void* arguments[] = {manager.get()};
        return integer(invoke(_setup, arguments)) == 1;
    }
    void reset() {
        if (_available && _game.isReady()) invoke(_reset);
    }

private:
    void* invoke(void* method, void** arguments = nullptr) {
        if (!_available || !_game.isReady() || std::this_thread::get_id() != _thread)
            throw std::runtime_error("接龙颁奖展示桥当前不可用");
        const auto result = Strokora::Mono::Bridge::invoke(method, nullptr, arguments);
        if (result.exception)
            throw std::runtime_error(Strokora::Mono::Bridge::describeException(result.exception));
        return result.value;
    }
    static int integer(void* boxed) {
        int result = 0;
        if (!Bindings::readBoxedValue(boxed, &result, sizeof(result)))
            throw std::runtime_error("接龙颁奖展示桥返回值无效");
        return result;
    }
    MonoApi& _game;
    bool _resolved = false, _available = false;
    std::thread::id _thread;
#define STROKORA_ENDING_BRIDGE(SLOT, ...) void* _##SLOT = nullptr;
#include "runtime/game/bindings/endings.inc"
#undef STROKORA_ENDING_BRIDGE
};

class LayerSettingsPort final : public Core::SettingsPort {
public:
    explicit LayerSettingsPort(ModuleManager& modules, Core::ModuleId owner = Core::ModuleIds::ConNativeLayers) : _modules(modules), _owner(owner) {}
    Core::SettingsSnapshot snapshot() const override { return _modules.settings(_owner); }
    Core::Result submit(Core::SettingId key, Core::SettingValue value) override {
        return _modules.requestSetting(_owner, key, std::move(value));
    }
private:
    ModuleManager& _modules;
    Core::ModuleId _owner;
};

class BrushPaletteBridge final : public BrushPalette::Backend {
public:
    explicit BrushPaletteBridge(MonoApi& game) : _game(game) {}
    bool ready() override {
        if (!_game.isReady()) return false;
        auto* image = Strokora::Mono::monoImageLoaded("Strokora.GameBridge");
        if (!image) return false;
        _thread = std::this_thread::get_id();
#define STROKORA_BRUSH_BRIDGE(slot, ...) \
        _##slot = Bindings::resolveMethod(image, Bindings::method("Strokora.GameBridge", __VA_ARGS__)).method; \
        if (!_##slot) return false;
#include "runtime/game/bindings/brushes.inc"
#undef STROKORA_BRUSH_BRIDGE
        const auto atlas = Platform::Windows::loadRcDataResource(
            reinterpret_cast<HMODULE>(&__ImageBase), STROKORA_RESOURCE_BRUSHES);
        if (!atlas || atlas.size > INT_MAX) return false;
        auto bytes = atlas.bytes;
        int size = static_cast<int>(atlas.size);
        return success(_ready, {&bytes, &size});
    }
    BrushPalette::Anchor tick(bool available, bool expanded, BrushPalette::ToolPosition options) override {
        auto* array = call(_tick, {&available, &expanded, &options.kind, &options.x, &options.y});
        if (!array) return {};
        if (Strokora::Mono::monoArrayLength(array) != 15)
            throw std::runtime_error("笔刷栏快照格式错误");
        auto* p = reinterpret_cast<const std::int32_t*>(Strokora::Mono::monoArrayAddrWithSize(array, sizeof(std::int32_t), 0));
        return {p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13], p[14]};
    }
    bool configure(int session, int selected, const BrushPalette::Profile& profile, bool activate) override {
        auto v = profile;
        return success(_configure, {&session, &selected, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &activate});
    }
    bool push(DrawModuleRef module, bool available) override {
        int gap = FillManagement::gapTolerance();
        return success(_push, {module.get(), &available, &gap});
    }
    void start(DrawModuleRef module) override { call(_start, {module.get()}); }
    void stop() override { if (_stop && _game.isReady()) call(_stop, {}); }
private:
    void* call(void* method, std::initializer_list<void*> args) {
        if (!method || !_game.isReady() || std::this_thread::get_id() != _thread)
            throw std::runtime_error("笔刷工具桥当前不可用");
        auto result = Strokora::Mono::Bridge::invoke(method, nullptr, const_cast<void**>(args.begin()));
        if (result.exception) throw std::runtime_error(Strokora::Mono::Bridge::describeException(result.exception));
        return result.value;
    }
    bool success(void* method, std::initializer_list<void*> args) {
        bool result = false;
        if (!Bindings::readBoxedValue(call(method, args), &result, sizeof(result)))
            throw std::runtime_error("无效的笔刷工具返回值");
        return result;
    }
    MonoApi& _game;
    std::thread::id _thread;
#define STROKORA_BRUSH_BRIDGE(slot, ...) void* _##slot = nullptr;
#include "runtime/game/bindings/brushes.inc"
#undef STROKORA_BRUSH_BRIDGE
};


class Backends final : public ModuleBackendServices {
public:
    Backends(MonoApi& game, UiService& ui, ModuleManager& modules)
        : _brushBridge(game), _brushSettings(modules, Core::ModuleIds::ConBrushPalette),
          _lines{[&game] { return game.isStraightLineReady(); },
              [&game](DrawModuleRef module) { return game.beginStraightLine(module); },
              [&game](DrawModuleRef module) { return game.straightenCurrentLine(module); },
              [&game] { game.resetStraightLine(); }},
          _smoothing{
              [&game] { return game.isStrokeSmoothingReady(); },
              [&game](DrawModuleRef module, int strengthPercent) { return game.beginStrokeSmoothing(module, strengthPercent); },
              [&game](DrawModuleRef module, bool observeAppend) { return game.observeStrokeSmoothing(module, observeAppend); },
              [&game] { game.resetStrokeSmoothing(); }},
          _ui(ui), _layers(game, game, game, ui),
          _fillManagement{
              [&game] { return game.isFillManagementReady(); },
              [&game] { game.resetFillManagement(); },
              [&game, &ui](DrawModuleRef module, bool cursorPreview) {
                  int width = 0, height = 0;
                  ui.tryGetCanvasClientSize(width, height);
                  return game.tickFill(module, width, height, cursorPreview);
              },
              [&game](DrawModuleRef module, Vector2 point) { return game.tryCreateOptimizedFill(module, point); },
              [&game](DrawModuleRef module) { return game.tryCreateCentralFill(module); },
              [&game](SelectiveFillableRef selector) { return game.shouldSuppressFillRecolor(selector); },
              [&game](DrawModuleRef module, ExistingLinesRef lines) { return game.filterNativeFillLines(module, lines); },
              [&game](SelectiveFillableRef selector) { game.observeFillRecolor(selector); }},
          _legacyBrush{[&game] { return game.isLegacyBrushReady(); },
              [&game](bool enabled) { return game.applyLegacyBrush(enabled); }},
          _room{
              [&game] { return game.isLevelUnlockBridgeReady(); },
              [&game](bool enabled) { return game.applyLevelUnlock(enabled); }}, _layerSettings(modules),
          _lasso{[&game] { return game.isLassoReady(); },
              [&game](MultiEraserRef eraser) { return game.activateLasso(eraser); },
              [&game](DrawModuleRef module, DrawableRef item) { return game.eraseLassoBatchItem(module, item); },
              [&game, &ui](MultiEraserRef eraser, bool available) { return game.updateLasso(eraser, available && !ui.isGameMouseBlocked()); },
              [&game] { game.resetLasso(); }, [&game] { game.restoreNativeEraser(); }},
          _buttonLimits{[&game] { return game.isButtonLimitsBridgeReady(); },
              [&game](bool enabled) { return game.applyButtonLimits(enabled); }},
          _reconnect{
              [&game] { return game.isReconnectDrawingReady(); },
              [&game] { return game.tickReconnectDrawing(); },
              [&game] { game.resetReconnectDrawing(); },
              [&game] { return game.shouldIgnoreReconnectPause(); },
              [&game](DrawModuleRef module) {
                  return static_cast<ReconnectDrawing::Backend::Drawing>(game.beginReconnectDrawing(module));
              },
              [&game](bool completed) { game.endReconnectDrawing(completed); }},
          _fullscreen{
              [&game] { return game.isLobbyFullscreenReady(); },
              [&game](bool input) { return game.tickLobbyFullscreen(input); },
              [&game, &ui] {
                  if (!game.commitLobbyFullscreen())
                      return false;
                  if (game.isPaletteFillDragReady() &&
                      !game.setPaletteFillDragEnabled(false)) {
                      game.resetLobbyFullscreen();
                      return false;
                  }
                  game.resetCanvasTransform();
                  ui.resetCanvasTransformOverlay();
                  ColorMixing::suspendPickingForFullscreen();
                  return true;
              },
              [&game] { game.resetLobbyFullscreen(); },
              [&game](DrawModuleRef module, Vector2& point) { return game.lobbyFullscreenPoint(module, point); }},
          _mask(game), _endingBridge(game),
          _ending{
              [this] { return _endingBridge.ready(); },
              [this](bool enabled) { return _endingBridge.configure(enabled); },
              [this](EndingGuard::ManagerRef manager) { return _endingBridge.setup(manager); },
              [this] { _endingBridge.reset(); }} {}

    void* resolve(Core::ModuleId owner, const std::type_info& type) noexcept override {
        if (owner == Core::ModuleIds::ConBrushPalette) {
            if (type == typeid(BrushPalette::Backend)) return static_cast<BrushPalette::Backend*>(&_brushBridge);
            if (type == typeid(BrushPalette::Overlay)) return static_cast<BrushPalette::Overlay*>(&_ui);
            if (type == typeid(Core::SettingsPort)) return static_cast<Core::SettingsPort*>(&_brushSettings);
        }
        if (owner == Core::ModuleIds::ConCanvasMask && type == typeid(CanvasMask::Backend)) return &_mask;
        if (owner == Core::ModuleIds::ConEndingGuard && type == typeid(EndingGuard::Backend)) return &_ending;
        if (owner == Core::ModuleIds::ConLobbyFullscreen && type == typeid(LobbyFullscreen::Backend)) return &_fullscreen;
        if (owner == Core::ModuleIds::ConReconnectDrawing && type == typeid(ReconnectDrawing::Backend)) return &_reconnect;
        if (owner == Core::ModuleIds::ConNativeLayers && type == typeid(Core::SettingsPort)) return static_cast<Core::SettingsPort*>(&_layerSettings);
        if (owner == Core::ModuleIds::ConLevelUnlock && type == typeid(LevelUnlock::Backend)) return &_room;
        if (owner == Core::ModuleIds::ConLegacyBrush && type == typeid(LegacyBrush::Backend)) return &_legacyBrush;
        if (owner == Core::ModuleIds::ConLassoErase && type == typeid(LassoErase::Backend)) return &_lasso;
        if (owner == Core::ModuleIds::ConButtonLimits && type == typeid(ButtonLimits::Backend)) return &_buttonLimits;
        if (owner == Core::ModuleIds::ConImmersiveMode && type == typeid(Capabilities::ImmersiveOverlay)) return static_cast<Capabilities::ImmersiveOverlay*>(&_ui);
        if (owner == Core::ModuleIds::ConCanvasTransform && type == typeid(Capabilities::CanvasOverlay)) return static_cast<Capabilities::CanvasOverlay*>(&_ui);
        if (owner == Core::ModuleIds::ConFillManagement && type == typeid(FillManagement::Backend)) return &_fillManagement;
        if (owner == Core::ModuleIds::ConStraightLines && type == typeid(StraightLines::Backend)) return &_lines;
        if (owner == Core::ModuleIds::ConStrokeSmoothing && type == typeid(StrokeSmoothing::Backend)) return &_smoothing;
        return _layers.resolve(owner, type);
    }

private:
    BrushPaletteBridge _brushBridge;
    LayerSettingsPort _brushSettings;
    StraightLines::Backend _lines;
    StrokeSmoothing::Backend _smoothing;
    UiService& _ui;
    LayerServices _layers;
    FillManagement::Backend _fillManagement;
    LegacyBrush::Backend _legacyBrush;
    LevelUnlock::Backend _room;
    LayerSettingsPort _layerSettings;
    LassoErase::Backend _lasso;
    ButtonLimits::Backend _buttonLimits;
    ReconnectDrawing::Backend _reconnect;
    LobbyFullscreen::Backend _fullscreen;
    CanvasMaskBridge _mask;
    EndingBridge _endingBridge;
    EndingGuard::Backend _ending;
};

}

std::unique_ptr<ModuleBackendServices> makeModuleBackends(MonoApi& game, UiService& ui, ModuleManager& modules) {
    return std::make_unique<Backends>(game, ui, modules);
}

}
