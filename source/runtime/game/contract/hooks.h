#pragma once

#include <cstdint>
#include <cstddef>

namespace Strokora::Game::Events {

enum class HookPoint : std::uint8_t {
    MinPlayers,
    PersistentIntSet,
    GameShortcutInput,
    TryAddPoint,
    CreateNewLine,
    CreateNewFill,
    FinishLine,
    FinishDrawable,
    ExecuteClear,
    UndoAdd,
    DrawUndo,
    DrawRedo,
    ScrollBrushUpdate,
    PaletteUpdate,
    ActivateTool,
    ShapeUpdate,
    LineIntersectsItself,
    ScissorPointerEnter,
    LoadBlockedLines,
    GetPrimaryDown,
    GetAnyPressure,
    ChainCanDraw,
    DrawCanDraw,
    LayerPreventDraw,
    GetOwnedDrawables,
    GetLayerOwnedDrawables,
    BuildDrawing,
    SubmitChainDrawing,
    DrawWorldCoords,
    LobbyPlayerNameSet,
    PlayerListNameSet,
    PlayerAvatarHeadInit,
    LobbyChatAddText,
    DrawUpdate,
    FillSelectedColor,
    SendDrawingMessage,
    BuildLobbyDrawing,
    GamePaused,
    DrawSurfaceHit,
    SaveSketchbook,
    EndingAccolades,
    SyncCanDraw,
    BuildSyncDrawing,
    ReceiveSyncLine,
    EraseDrawable,
    BeginVirtualSubmission,
    SketchSave,
    SketchDuplicate,
    SketchSaveExit,
    BeginComicSubmission,
    BuildComicDrawing,
    SketchFileSaved,
    RepairDrawingLines,
    MultiEraserUpdate,
    MultiEraserActivate,
    FillPointerEnter,
    ComicActivateTool,
    FinishShape,
    AppQuit
};

enum class HookPhase : std::uint8_t {
    Before,
    After
};

const char* hookPointName(HookPoint point) noexcept;

}

namespace Strokora::Game::Internal {

using HookMask = std::uint64_t;
inline constexpr std::size_t ConHookTargetCount = static_cast<std::size_t>(Events::HookPoint::AppQuit) + 1;
static_assert(ConHookTargetCount < 64);
inline constexpr HookMask ConAllHookTargets = (HookMask{1} << ConHookTargetCount) - 1;
constexpr HookMask hookBit(Events::HookPoint point) noexcept {
    const auto index = static_cast<std::size_t>(point);
    return index < ConHookTargetCount ? HookMask{1} << index : 0;
}

}
