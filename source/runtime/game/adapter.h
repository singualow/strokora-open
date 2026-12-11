#pragma once

#include <memory>
#include <optional>

#include "runtime/game/contract/capability.h"
#include "runtime/game/contract/input.h"
#include "modules/brush_controls/contract.h"
#include "modules/pen_pressure/contract.h"
#include "modules/drag_scissors/contract.h"
#include "modules/free_polygon/contract.h"
#include "runtime/game/contract/gameplay.h"
#include "runtime/game/contract/privacy.h"
#include "runtime/game/contract/drawing.h"
#include "modules/native_layers/contract/session.h"
#include "modules/native_layers/contract/editing.h"
#include "modules/native_layers/contract/presentation.h"
#include "modules/color_mixing/contract.h"
#include "modules/immersive_mode/contract.h"
#include "modules/canvas_transform/contract.h"
#include "runtime/game/plan.h"
#include "runtime/game/contract/scene.h"


namespace Strokora::Game::Internal {

using namespace Events;
class PersistenceService;

class MonoApi final :
    public Capabilities::Brush,
    public Capabilities::LayerSession,
    public Capabilities::LayerEditing,
    public Capabilities::LayerPresentation,
    public Capabilities::Pressure,
    public Capabilities::Palette,
    public Capabilities::Scissors,
    public Capabilities::Shapes,
    public Capabilities::Immersive,
    public Capabilities::Chain,
    public Capabilities::Canvas,
    public Capabilities::Privacy {
public:
    using RawPressureReader = std::function<float()>;
    using Logger = std::function<void(std::string_view)>;

    MonoApi();
    ~MonoApi() override;

    MonoApi(const MonoApi&) = delete;
    MonoApi& operator=(const MonoApi&) = delete;

    void reset();
    bool resolve();
    void beginShutdown() noexcept;
    bool isReady() const noexcept;
    bool isLegacyBrushReady() const noexcept;
    Core::Result applyLegacyBrush(bool enabled);
    HookTargetResolution resolveHookTarget(HookPoint point);
    Core::Result validateBindings(Capability required) const;
    bool isLevelUnlockBridgeReady() const noexcept;
    bool isLassoReady() const noexcept;
    bool activateLasso(Events::MultiEraserRef eraser);
    bool eraseLassoBatchItem(Events::DrawModuleRef module, Events::DrawableRef item);
    bool updateLasso(Events::MultiEraserRef eraser, bool inputAvailable);
    void resetLasso();
    void restoreNativeEraser();
    bool isButtonLimitsBridgeReady() const noexcept;
    bool isFillManagementReady() const noexcept;
    void resetFillManagement();
    void stopPendingFill();
    bool suppressPublishedHover(SelectiveFillableRef selector);
    void fillToolTransition(DrawModuleRef module, int tool, bool force);
    void fillToolHistory(DrawModuleRef module, bool after);
    float tickFill(DrawModuleRef module, int clientWidth, int clientHeight, bool cursorPreview);
    void observeFillRecolor(SelectiveFillableRef selector);
    Core::Result applyLevelUnlock(bool enabled);
    Core::Result applyButtonLimits(bool enabled);
    void setRawPressureReader(RawPressureReader reader);
    void setLogger(Logger logger);
    void setResourceModule(void* module) noexcept;
    void setPersistenceService(PersistenceService* persistence) noexcept;
    void refreshScenePhase();
    ScenePhase scenePhase() const noexcept;
    void resetPressureSession() override;
    bool captureUndo(UndoSystemRef history, UndoEventRef undo, bool scoped);
    bool applyNativeRoomPrivacy(bool isHidden);
    void preparePrivacyPlayerName(
        PlayerNameOwnerRef owner,
        ManagedStringRef playerName,
        bool isSelf);
    void tickPrivacy();
    void resetPrivacyPresentation();
    Core::Result setGameMouseEnabled(bool isEnabled, bool finishReleasedStroke);
    bool persistenceHasKey(std::string_view key);
    int persistenceLoadInt(std::string_view key, int fallback);
    std::string persistenceLoadString(std::string_view key);
    bool persistenceStoreInt(std::string_view key, int value);
    bool persistenceStoreString(
        std::string_view key,
        std::string_view value);
    bool persistenceFlush();
    ShortcutSnapshot gameShortcutBindings();
    DrawModuleRef drawModule() override;
    bool isBrushSize(PersistentIntRef object) const noexcept override;
    int persistentIntValue(PersistentIntRef object);
    void rememberBrushValue(int value) noexcept override;
    bool setBrushRangeEnabled(bool isEnabled) override;
    int brushSize() override;
    void setBrushSize(int value) override;
    void configureBrushSlider(ScrollBrushRef object) override;
    void applyBrushToCurrentLine(DrawModuleRef module) override;
    int loadBrushSlot(int slot, int defaultValue) override;
    void saveBrushSlot(int slot, int value) override;

    bool isStraightLineReady() const noexcept;
    bool beginStraightLine(DrawModuleRef module);
    bool straightenCurrentLine(DrawModuleRef module);
    void resetStraightLine();
    bool isStrokeSmoothingReady() const noexcept;
    bool beginStrokeSmoothing(DrawModuleRef module, int strengthPercent);
    bool observeStrokeSmoothing(DrawModuleRef module, bool observeAppend);
    void resetStrokeSmoothing();

    bool isNativeLayerBridgeReady() const noexcept override;
    int tickNativeLayers(
        DrawModuleRef module, int defaultLayerId) override;
    bool isNativeLayerChainModule(DrawModuleRef module) override;
    bool usesNativeLayerPreciseClear(DrawModuleRef module) override;
    bool suppressHiddenNativeLayerMessage(
        SyncControllerRef controller, PartyMessageRef message) override;
    bool isPointerOverNativeLayerDrawSurface(
        DrawModuleRef module) override;
    bool tryGetNativeLayerExpandHintAnchor(
        Capabilities::LayerHintAnchor& anchor) override;
    bool readNativeLayerDocument(DrawModuleRef module, Capabilities::LayerDocumentSnapshot& snapshot) override;
    Capabilities::LayerEditResult applyNativeLayerCommand(DrawModuleRef module, const Capabilities::LayerCommand& command) override;
    void stopNativeLayerEditing(DrawModuleRef module) override;
    bool finishComicShape(ShapeCreatorRef creator) override;
    void trackNativeLayerDrawable(
        DrawModuleRef module,
        DrawableRef drawable) override;
    void trackNativeLayerActiveDrawables(
        DrawModuleRef module) override;
    void completeNativeLayerHistoryMutation(
        DrawModuleRef module) override;
    DrawableListRef filterNativeLayerDrawables(
        DrawModuleRef module,
        DrawableListRef original) override;
    bool isDrawableInSelectedNativeLayer(
        DrawModuleRef module,
        DrawableRef drawable) override;
    ExistingLinesRef filterNativeFillLines(
        DrawModuleRef module,
        ExistingLinesRef original);
    bool tryCreateOptimizedFill(
        DrawModuleRef module,
        Vector2 point);
    bool tryCreateCentralFill(DrawModuleRef module);
    bool shouldSuppressFillRecolor(SelectiveFillableRef selector);
    Capabilities::LayerClearOperation beginNativeLayerClear(
        DrawModuleRef module,
        bool isSync) override;
    void completeNativeLayerClear(
        DrawModuleRef module,
        Capabilities::LayerClearOperation operation,
        bool isOriginalCalled) override;
    std::string nativeLayerStatus() override;
    void resetNativeLayers() override;
    bool loadNativeLayerPanelGeometry(std::uint16_t& x,
        std::uint16_t& y,
        std::uint16_t& width,
        std::uint16_t& height, bool virtualBoard = false) override;
    void saveNativeLayerPanelGeometry(std::uint16_t x,
        std::uint16_t y,
        std::uint16_t width,
        std::uint16_t height, bool virtualBoard = false) override;

    bool isGameTextInputFocused() override;
    bool isQuickPaletteBridgeReady() const noexcept override;
    bool isDropperBridgeReady() const noexcept override;
    void tickQuickPalette(
        DrawModuleRef module,
        bool shouldToggle) override;
    void resetQuickPalette() override;
    bool isPaletteFillDragReady() const noexcept override;
    bool setPaletteFillDragEnabled(bool isEnabled) override;
    bool shouldSuppressPalettePrimaryDown() override;
    bool tickPaletteFillDrag(
        DrawModuleRef module,
        bool isInputAllowed,
        Capabilities::PaletteFillDragSnapshot& snapshot) override;
    bool tryPickDrawableColor(
        DrawModuleRef module,
        ColorPickFallback emptyFallback,
        std::uint32_t& packedRgb) override;
    std::optional<bool> tryActivateOptimizedDropper(
        DrawModuleRef module,
        int tool,
        bool force,
        bool allowColorReset,
        bool allowComic) override;
    bool tryApplyNativePick(
        DrawModuleRef module,
        ColorPickFallback emptyFallback,
        bool allowDrawablePick,
        bool allowEmptyFallback) override;
    bool isPointerOverDrawableSurface(
        DrawModuleRef module) override;
    void setRgbColor(
        DrawModuleRef module,
        std::uint32_t packedRgb) override;

    bool isPenPressureEnabled() override;
    void togglePenPressure() override;
    float readRawPressure() override;
    void beginPressureStroke(
        DrawModuleRef module,
        Capabilities::Pressure::StrokeOptions options) override;
    bool isPressureStrokeActive(DrawModuleRef module) override;
    Capabilities::Pressure::FinishResult buildPressureStroke(
        DrawModuleRef module,
        bool addFinishingPoint) override;
    void commitPressureUndo(DrawModuleRef module) override;
    void cancelPressureStroke() override;
    void finishEnhancedStroke() override;
    void tickPressureStrokes() override;
    bool recordSyncDrawingLine(DrawModuleRef module, PartyMessageRef message) override;
    bool flushPressureStrokes(bool finishActive = false) override;
    void stopPressureWork() override;
    float addPressureSample(
        DrawModuleRef module,
        Vector2 point,
        float pressure) override;
    void setLastPointThickness(
        DrawModuleRef module,
        float factor) override;

    Capabilities::Scissors::EraseResult deletePressureGroup(
        DrawModuleRef module,
        DrawableRef drawable) override;
    bool commitCapturedUndo(DrawModuleRef module) override;
    bool readScissorTarget(
        SelectiveLineEraseRef eraser,
        DrawModuleRef& module,
        DrawableRef& drawable) override;
    void deleteDrawable(
        DrawModuleRef module,
        DrawableRef drawable) override;
    void setPolygonMinimumDistance(
        ShapeCreatorRef creator,
        float distance) override;

    bool isImmersiveModeBridgeReady() const noexcept override;
    bool isReconnectDrawingReady() const noexcept;
    std::optional<std::string> tickReconnectDrawing();
    void resetReconnectDrawing();
    bool shouldIgnoreReconnectPause();
    int beginReconnectDrawing(DrawModuleRef module);
    void endReconnectDrawing(bool completed);
    bool isLobbyFullscreenReady() const noexcept;
    int tickLobbyFullscreen(bool inputAvailable);
    bool commitLobbyFullscreen();
    void resetLobbyFullscreen();
    int lobbyFullscreenPoint(DrawModuleRef module, Events::Vector2& point);
    Capabilities::ImmersiveSnapshot tickImmersiveMode() override;
    bool setImmersiveModeHidden(bool isHidden) override;
    bool setImmersiveModeOptions(
        bool blockChat,
        bool keepDrawingTools) override;
    void resetImmersiveMode() override;

    void tryHostSkipChainPresentation() override;
    bool isCanvasTransformBridgeReady() const noexcept override;
    Capabilities::Canvas::TransformSnapshot tickCanvasTransform(
        DrawModuleRef module,
        bool shouldKeepTransform,
        int wheelSteps,
        int navigationLeft,
        int navigationTop,
        int dragDeltaX,
        int dragDeltaY,
        int cursorX,
        int cursorY,
        int clientWidth,
        int clientHeight) override;
    void remapCanvasTransformPoint(
        DrawModuleRef module,
        Vector2& point) noexcept override;
    bool isCanvasTransformActive() const noexcept override;
    void resetCanvasTransform() override;
    Core::Result setRoomCodeHidden(bool isHidden) override;
    Core::Result setNameHidden(bool isHidden) override;

private:
    bool tryGetGameViewport(std::uint32_t& width, std::uint32_t& height);
    void applyBrushToDrawable(DrawableRef drawable);

    class Impl;
    std::unique_ptr<Impl> _impl;
    PersistenceService* _persistence = nullptr;
};

}
