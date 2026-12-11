#pragma once

#include "runtime/dispatch.h"
#include "runtime/game/plan.h"
#include "runtime/failure.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/events.h"
#include "runtime/game/contract/controls.h"
#include "runtime/game/contract/names.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>

namespace Strokora::Game::Internal {

using namespace Events;


struct HookRegistryCallbacks {
    std::function<void(const char*)> log;
    std::function<void()> beginShutdown;
    std::function<void()> waitForRenderHooks;
    std::function<void()> finalizeShutdown;
};

struct HookRegistryStatus {
    int installedBusinessHooks = 0;
    int expectedBusinessHooks =
        static_cast<int>(HookPoint::AppQuit);
    bool isHooksReady = false;
    bool isComplete = false;
    bool isShutdownHookReady = false;
    bool isDisabled = false;
    HookFailure failure;
};

class HookRegistry final {
public:
    explicit HookRegistry(HookBus& bus);
    ~HookRegistry() = default;

    HookRegistry(const HookRegistry&) = delete;
    HookRegistry& operator=(const HookRegistry&) = delete;

    bool install(
        const HookTargetResolver& resolver,
        HookRegistryCallbacks callbacks = {}, HookMask requested = ConAllHookTargets);

    void disableBusinessHooks();
    void waitForBusinessHooksToDrain();
    void publishShutdown() noexcept;

    HookRegistryStatus status() const noexcept;
    float sampleRawPressure() const noexcept;

private:
    class DispatchScope;

    using MinPlayersFunction = int (*)(std::uint8_t);
    using PersistentIntSetFunction = void (*)(void*, int);
    using GameShortcutInputFunction = bool (*)(
        std::uint8_t, std::uint8_t);
    using VoidInstanceFunction = void (*)(void*);
    using CreateFillFunction = void (*)(void*, Vector2);
    using AddPointFunction = void (*)(void*, Vector2, bool);
    using DrawWorldCoordsFunction = bool (*)(void*, Vector2*);
    using FinishLineFunction = void (*)(void*, bool);
    using FinishDrawableFunction = void (*)(void*, void*);
    using ExecuteClearFunction = void (*)(void*, int, std::uint8_t);
    using UndoAddFunction = void (*)(void*, void*);
    using DrawHistoryFunction = void (*)(void*, int);
    using ActivateToolFunction = bool (*)(
        void*, int, std::uint8_t, std::uint8_t);
    using IntersectsFunction = bool (*)(void*);
    using PointerEnterFunction = void (*)(void*, void*);
    using LoadBlockedLinesFunction = void (*)(void*, void*);
    using BoolStaticFunction = bool (*)();
    using FloatStaticFunction = float (*)();
    using BoolInstanceFunction = bool (*)(void*);
    using ObjectInstanceFunction = void* (*)(void*);
    using BuildDrawingFunction = void* (*)(
        void*, std::uint8_t, std::uint8_t);
    using SubmitDrawingFunction = void (*)(
        void*, int, void*, std::uint8_t);
    using LobbyPlayerNameSetFunction = void (*)(
        void*, void*, std::uint8_t, std::uint8_t,
        std::uint8_t, void*, std::uint8_t);
    using PlayerListNameSetFunction = void (*)(
        void*, void*, std::uint8_t, void*, std::uint8_t, void*);
    using PlayerAvatarHeadInitFunction = void (*)(
        void*, void*, void*, int, std::uint8_t, int);
    using LobbyChatAddTextFunction = void (*)(
        void*, void*, void*, void*);
    using SendDrawingMessageFunction = int (*)(void*, void*, std::uint8_t, std::uint8_t);
    using SaveSketchbookFunction = void (*)(
        void*, void*, std::uint8_t, int, int, int, std::uint8_t);
    using AppQuitFunction = bool (*)();

    void report(const std::string& message) const;
    void onQuitRequested() noexcept;

    static HookRegistry* isActive() noexcept;
    static void notifyDispatchEnded(HookRegistry& registry) noexcept;

    static int detourMinPlayers(std::uint8_t mode);
    static void detourPersistentIntSet(void* object, int value);
    static bool detourGameShortcutInput(
        std::uint8_t action, std::uint8_t hold);
    static void detourTryAddPoint(
        void* drawModule, Vector2 point, bool isDistanceCheck);
    static void detourCreateNewLine(void* drawModule);
    static void detourDrawUpdate(void* drawModule);
    static void detourFillPointerEnter(void* selector, void* pointerEvent);
    static void detourFillSelectedColor(void* selector);
    static void detourCreateNewFill(
        void* drawModule, Vector2 point);
    static void detourFinishLine(
        void* drawModule, bool isAddFinishingPoint);
    static void detourFinishDrawable(
        void* drawModule, void* drawable);
    static void detourExecuteClear(
        void* drawModule,
        int trigger,
        std::uint8_t sync);
    static void detourUndoAdd(void* undoSystem, void* undo);
    static void detourDrawUndo(void* drawModule, int trigger);
    static void detourDrawRedo(void* drawModule, int trigger);
    static void detourScrollBrushUpdate(void* object);
    static void detourMultiEraserActivate(void* object);
    static void detourMultiEraserUpdate(void* object);
    static void detourPaletteUpdate(void* object);
    static bool detourActivateTool(
        void* drawModule,
        int tool,
        std::uint8_t force,
        std::uint8_t allowColorReset);
    static bool detourComicActivateTool(void* drawModule, int tool, std::uint8_t force, std::uint8_t allowColorReset);
    static void detourFinishShape(void* object);
    static void detourShapeUpdate(void* object);
    static bool detourLineIntersectsItself(void* points);
    static void detourScissorPointerEnter(
        void* eraser, void* pointerEvent);
    static void detourEraseDrawable(void* drawModule, void* drawable);
    static void* detourBuildLobbyDrawing(void* module, std::uint8_t finish, std::uint8_t normalize);
    static void detourLoadBlockedLines(
        void* matrix, void* existingLines);
    static bool detourGetPrimaryDown();
    static float detourGetAnyPressure();
    static bool detourChainCanDraw(void* drawModule);
    static bool detourDrawCanDraw(void* drawModule);
    static bool detourSyncCanDraw(void* drawModule);
    static void* detourBuildSyncDrawing(void* module, std::uint8_t finish, std::uint8_t normalize);
    static void* detourBuildComicDrawing(void* module, std::uint8_t finish, std::uint8_t normalize);
    static bool detourGamePaused();
    static bool detourLayerPreventDraw(void* drawModule);
    static void* detourGetOwnedDrawables(void* drawModule);
    static void* detourGetLayerOwnedDrawables(
        void* drawModule);
    static void* detourBuildDrawing(
        void* drawModule,
        std::uint8_t finishActiveLines,
        std::uint8_t normalizeForExport);
    static void detourSubmitChainDrawing(
        void* player,
        int drawingId,
        void* lines,
        std::uint8_t isResend);
    static bool detourDrawWorldCoords(
        void* drawModule, Vector2* worldPoint);
    static bool detourDrawSurfaceHit();
    static void detourLobbyPlayerNameSet(
        void* playerInfo,
        void* playerName,
        std::uint8_t isSelf,
        std::uint8_t isHost,
        std::uint8_t isMuted,
        void* character,
        std::uint8_t isCharacterLoaded);
    static void detourPlayerListNameSet(
        void* playerCard,
        void* playerId,
        std::uint8_t playerIndex,
        void* playerName,
        std::uint8_t isSelf,
        void* platformInfo);
    static void detourPlayerAvatarHeadInit(
        void* avatarHead,
        void* characterHead,
        void* playerName,
        int state,
        std::uint8_t isSelf,
        int streamingService);
    static void detourLobbyChatAddText(
        void* chatLine,
        void* playerName,
        void* message,
        void* formattedText);
    static int detourSendDrawingMessage(void*, void*, std::uint8_t, std::uint8_t);
    static void detourSaveSketchbook(
        void* sketchbook,
        void* lines,
        std::uint8_t isPixelArt,
        int granularity,
        int canvasWidth,
        int canvasHeight,
        std::uint8_t layerOverride);
    static bool detourAppQuit();
    static void detourEndingAccolades(void* manager, void* infos);
    template<HookPoint Point> static void detourBoardOutput(void* module);
    static void detourSketchFileSaved(void* tab, void* drawing);
    static void detourRepairDrawingLines(void* manager, void* missing);
    FinishDrawableFunction _originalRepairDrawingLines = nullptr;
    VoidInstanceFunction _originalBoardOutput[5]{};
    FinishDrawableFunction _originalSketchFileSaved = nullptr;
    static void detourReceiveSyncLine(void* module, void* message);

    HookBus& _bus;
    HookRegistryCallbacks _callbacks;
    std::atomic<bool> _isShuttingDown{false};
    std::atomic<bool> _isBusinessDisabled{false};
    std::atomic<bool> _isQuitEntered{false};
    std::atomic<std::uint32_t> _activeDispatches{0};
    mutable std::mutex _drainMutex;
    std::condition_variable _drainCv;
    mutable std::mutex _statusMutex;
    HookRegistryStatus _status{};

    MinPlayersFunction _originalMinPlayers = nullptr;
    PersistentIntSetFunction _originalPersistentIntSet = nullptr;
    GameShortcutInputFunction _originalGameShortcutInput = nullptr;
    AddPointFunction _originalAddPoint = nullptr;
    VoidInstanceFunction _originalCreateNewLine = nullptr;
    VoidInstanceFunction _originalDrawUpdate = nullptr;
    PointerEnterFunction _originalFillPointerEnter = nullptr;
    VoidInstanceFunction _originalFillSelectedColor = nullptr;
    CreateFillFunction _originalCreateNewFill = nullptr;
    FinishLineFunction _originalFinishLine = nullptr;
    FinishDrawableFunction _originalFinishDrawable = nullptr;
    ExecuteClearFunction _originalExecuteClear = nullptr;
    UndoAddFunction _originalUndoAdd = nullptr;
    DrawHistoryFunction _originalDrawUndo = nullptr;
    DrawHistoryFunction _originalDrawRedo = nullptr;
    VoidInstanceFunction _originalScrollBrushUpdate = nullptr;
    VoidInstanceFunction _originalMultiEraserActivate = nullptr;
    VoidInstanceFunction _originalMultiEraserUpdate = nullptr;
    VoidInstanceFunction _originalPaletteUpdate = nullptr;
    ActivateToolFunction _originalActivateTool = nullptr;
    ActivateToolFunction _originalComicActivateTool = nullptr;
    VoidInstanceFunction _originalFinishShape = nullptr;
    VoidInstanceFunction _originalShapeUpdate = nullptr;
    IntersectsFunction _originalIntersects = nullptr;
    PointerEnterFunction _originalScissorPointerEnter = nullptr;
    void* (*_originalBuildLobbyDrawing)(void*, std::uint8_t, std::uint8_t) = nullptr;
    LoadBlockedLinesFunction _originalLoadBlockedLines = nullptr;
    BoolStaticFunction _originalGetPrimaryDown = nullptr;
    FloatStaticFunction _originalGetAnyPressure = nullptr;
    BoolInstanceFunction _originalChainCanDraw = nullptr;
    BoolInstanceFunction _originalDrawCanDraw = nullptr;
    BoolInstanceFunction _originalSyncCanDraw = nullptr;
    void* (*_originalBuildSyncDrawing)(void*, std::uint8_t, std::uint8_t) = nullptr;
    void* (*_originalBuildComicDrawing)(void*, std::uint8_t, std::uint8_t) = nullptr;
    FinishDrawableFunction _originalReceiveSyncLine = nullptr;
    FinishDrawableFunction _originalEraseDrawable = nullptr;
    BoolStaticFunction _originalGamePaused = nullptr;
    BoolInstanceFunction _originalLayerPreventDraw = nullptr;
    ObjectInstanceFunction _originalGetOwnedDrawables = nullptr;
    ObjectInstanceFunction _originalGetLayerOwnedDrawables = nullptr;
    BuildDrawingFunction _originalBuildDrawing = nullptr;
    SubmitDrawingFunction _originalSubmitChainDrawing = nullptr;
    DrawWorldCoordsFunction _originalDrawWorldCoords = nullptr;
    BoolStaticFunction _originalDrawSurfaceHit = nullptr;
    LobbyPlayerNameSetFunction _originalLobbyPlayerNameSet = nullptr;
    PlayerListNameSetFunction _originalPlayerListNameSet = nullptr;
    PlayerAvatarHeadInitFunction _originalPlayerAvatarHeadInit = nullptr;
    LobbyChatAddTextFunction _originalLobbyChatAddText = nullptr;
    SendDrawingMessageFunction _originalSendDrawingMessage = nullptr;
    SaveSketchbookFunction _originalSaveSketchbook = nullptr;
    FinishDrawableFunction _originalEndingAccolades = nullptr;
    AppQuitFunction _originalAppQuit = nullptr;
};

}
