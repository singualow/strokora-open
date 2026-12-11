#pragma once

#include "runtime/game/contract/objects.h"
#include "runtime/game/contract/context.h"

namespace Strokora::Game::Events {

class PersistentIntSetContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::PersistentIntSet;
    PersistentIntSetContext(PersistentIntRef target, int newValue)
        : object(target), value(newValue) {}
    PersistentIntRef object;
    int value = 0;
};

class TryAddPointContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::TryAddPoint;
    TryAddPointContext(
        DrawModuleRef target, Vector2 newPoint, bool isDistanceCheck)
        : drawModule(target),
          point(newPoint),
          isUseDistanceCheck(isDistanceCheck) {}
    DrawModuleRef drawModule;
    Vector2 point;
    bool isUseDistanceCheck = false;
};

class DrawUpdateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawUpdate;
    explicit DrawUpdateContext(DrawModuleRef target) : drawModule(target) {}
    DrawModuleRef drawModule;
    using Cleanup = void (*)(void*, bool) noexcept;
    void onExit(void* owner, Cleanup cleanup) noexcept { _owner = owner; _cleanup = cleanup; }
    void finish(bool completed) noexcept {
        if (auto cleanup = std::exchange(_cleanup, nullptr)) cleanup(_owner, completed);
    }
private:
    void* _owner = nullptr;
    Cleanup _cleanup = nullptr;
};

class FillPointerEnterContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::FillPointerEnter;
    explicit FillPointerEnterContext(SelectiveFillableRef value) : selector(value) {}
    SelectiveFillableRef selector;
};

class FillSelectedColorContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::FillSelectedColor;
    explicit FillSelectedColorContext(SelectiveFillableRef value) : selector(value) {}
    SelectiveFillableRef selector;
};

class CreateNewLineContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::CreateNewLine;
    explicit CreateNewLineContext(DrawModuleRef target) : drawModule(target) {}
    DrawModuleRef drawModule;
};

class CreateNewFillContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::CreateNewFill;
    CreateNewFillContext(DrawModuleRef target, Vector2 origin)
        : drawModule(target), point(origin) {}
    DrawModuleRef drawModule;
    Vector2 point;
};

class FinishLineContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::FinishLine;
    FinishLineContext(DrawModuleRef target, bool isAddPoint)
        : drawModule(target), isAddFinishingPoint(isAddPoint) {}
    DrawModuleRef drawModule;
    bool isAddFinishingPoint = false;
};

class FinishDrawableContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::FinishDrawable;
    FinishDrawableContext(DrawModuleRef module, DrawableRef value)
        : drawModule(module), drawable(value) {}
    DrawModuleRef drawModule;
    DrawableRef drawable;
};

class ExecuteClearContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ExecuteClear;
    ExecuteClearContext(
        DrawModuleRef module,
        int clearTrigger,
        bool isSynchronize)
        : drawModule(module),
          trigger(clearTrigger),
          isSync(isSynchronize) {}
    DrawModuleRef drawModule;
    int trigger = 0;
    bool isSync = true;
};

class UndoAddContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::UndoAdd;
    UndoAddContext(UndoSystemRef system, UndoEventRef value)
        : undoSystem(system), undo(value) {}
    UndoSystemRef undoSystem;
    UndoEventRef undo;
};

class DrawUndoContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawUndo;
    DrawUndoContext(DrawModuleRef module, int drawingToolTrigger)
        : drawModule(module), trigger(drawingToolTrigger) {}
    DrawModuleRef drawModule;
    int trigger = 0;
};

class DrawRedoContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawRedo;
    DrawRedoContext(DrawModuleRef module, int drawingToolTrigger)
        : drawModule(module), trigger(drawingToolTrigger) {}
    DrawModuleRef drawModule;
    int trigger = 0;
};

class ScrollBrushUpdateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ScrollBrushUpdate;
    explicit ScrollBrushUpdateContext(ScrollBrushRef target) : object(target) {}
    ScrollBrushRef object;
};

class MultiEraserActivateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::MultiEraserActivate;
    explicit MultiEraserActivateContext(MultiEraserRef target) : eraser(target) {}
    MultiEraserRef eraser;
};

class MultiEraserUpdateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::MultiEraserUpdate;
    explicit MultiEraserUpdateContext(MultiEraserRef target) : eraser(target) {}
    MultiEraserRef eraser;
};

class PaletteUpdateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::PaletteUpdate;
    explicit PaletteUpdateContext(PaletteManagerRef target) : object(target) {}
    PaletteManagerRef object;
};

class ActivateToolContext : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ActivateTool;
    ActivateToolContext(
        DrawModuleRef module,
        int requestedTool,
        bool shouldForce,
        bool shouldAllowColorReset)
        : drawModule(module),
          tool(requestedTool),
          force(shouldForce),
          allowColorReset(shouldAllowColorReset) {}
    DrawModuleRef drawModule;
    int tool = 0;
    bool force = false;
    bool allowColorReset = true;
};

class ComicActivateToolContext final : public ActivateToolContext {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ComicActivateTool;
    using ActivateToolContext::ActivateToolContext;
};

class ShapeUpdateContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ShapeUpdate;
    explicit ShapeUpdateContext(ShapeCreatorRef target) : shapeCreator(target) {}
    ShapeCreatorRef shapeCreator;
};

class FinishShapeContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::FinishShape;
    explicit FinishShapeContext(ShapeCreatorRef creator) : shapeCreator(creator) {}
    ShapeCreatorRef shapeCreator;
};

class LineIntersectsItselfContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::LineIntersectsItself;
    explicit LineIntersectsItselfContext(PolylinePointsRef value)
        : points(value) {}
    PolylinePointsRef points;
};

class ScissorPointerEnterContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ScissorPointerEnter;
    ScissorPointerEnterContext(
        SelectiveLineEraseRef eraser, PointerEventRef event)
        : lineEraser(eraser), pointerEvent(event) {}
    SelectiveLineEraseRef lineEraser;
    PointerEventRef pointerEvent;
};

class EraseDrawableContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::EraseDrawable;
    EraseDrawableContext(DrawModuleRef module, DrawableRef value)
        : drawModule(module), drawable(value) {}
    DrawModuleRef drawModule;
    DrawableRef drawable;
};

class LoadBlockedLinesContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::LoadBlockedLines;
    LoadBlockedLinesContext(
        CollisionMatrixRef matrix, ExistingLinesRef lines)
        : collisionMatrix(matrix), existingLines(lines) {}
    CollisionMatrixRef collisionMatrix;
    ExistingLinesRef existingLines;
};

class ChainCanDrawContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ChainCanDraw;
    explicit ChainCanDrawContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
};

class DrawCanDrawContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawCanDraw;
    explicit DrawCanDrawContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
};

class SyncCanDrawContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::SyncCanDraw;
    explicit SyncCanDrawContext(DrawModuleRef target) : drawModule(target) {}
    DrawModuleRef drawModule;
};

class LayerPreventDrawContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::LayerPreventDraw;
    explicit LayerPreventDrawContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
};

class GetOwnedDrawablesContext final : public ReturningHookInvocation<DrawableListRef> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::GetOwnedDrawables;
    explicit GetOwnedDrawablesContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
};

class GetLayerOwnedDrawablesContext final : public ReturningHookInvocation<DrawableListRef> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::GetLayerOwnedDrawables;
    explicit GetLayerOwnedDrawablesContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
};



class BuildDrawingContext final : public ReturningHookInvocation<DrawingListRef> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::BuildDrawing;
    BuildDrawingContext(
        DrawModuleRef target,
        bool isFinish,
        bool isNormalize)
        : drawModule(target),
          isFinishActiveLines(isFinish),
          isNormalizeForExport(isNormalize) {}
    DrawModuleRef drawModule;
    bool isFinishActiveLines = false;
    bool isNormalizeForExport = false;
};

class BuildLobbyDrawingContext final : public ReturningHookInvocation<DrawingListRef> {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::BuildLobbyDrawing;
    BuildLobbyDrawingContext(
        DrawModuleRef target,
        bool isFinish,
        bool isNormalize)
        : drawModule(target),
          isFinishActiveLines(isFinish),
          isNormalizeForExport(isNormalize) {}
    DrawModuleRef drawModule;
    bool isFinishActiveLines = false;
    bool isNormalizeForExport = false;
};

class BuildSyncDrawingContext final : public ReturningHookInvocation<DrawingListRef> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::BuildSyncDrawing;
    BuildSyncDrawingContext(DrawModuleRef target, bool isFinish, bool isNormalize)
        : drawModule(target), isFinishActiveLines(isFinish), isNormalizeForExport(isNormalize) {}
    DrawModuleRef drawModule;
    bool isFinishActiveLines = false;
    bool isNormalizeForExport = false;
};

class BuildComicDrawingContext final : public ReturningHookInvocation<DrawingListRef> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::BuildComicDrawing;
    BuildComicDrawingContext(DrawModuleRef target, bool isFinish, bool isNormalize)
        : drawModule(target), isFinishActiveLines(isFinish), isNormalizeForExport(isNormalize) {}
    DrawModuleRef drawModule;
    bool isFinishActiveLines = false;
    bool isNormalizeForExport = false;
};

class ReceiveSyncLineContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::ReceiveSyncLine;
    ReceiveSyncLineContext(DrawModuleRef target, PartyMessageRef value)
        : drawModule(target), message(value) {}
    DrawModuleRef drawModule;
    PartyMessageRef message;
};

class SubmitChainDrawingContext final : public HookInvocation {
public:
    static constexpr HookPoint ConHookPoint =
        HookPoint::SubmitChainDrawing;
    SubmitChainDrawingContext(
        ChainPlayerRef target,
        int drawing,
        DrawingListRef drawingLines,
        bool isResend)
        : player(target),
          drawingId(drawing),
          lines(drawingLines),
          isResend(isResend) {}
    ChainPlayerRef player;
    int drawingId = 0;
    DrawingListRef lines;
    bool isResend = false;
};





class DrawSurfaceHitContext final : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawSurfaceHit;
};

class DrawWorldCoordsContext final
    : public ReturningHookInvocation<bool> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::DrawWorldCoords;
    explicit DrawWorldCoordsContext(DrawModuleRef target)
        : drawModule(target) {}
    DrawModuleRef drawModule;
    Vector2 point;
};

class SendDrawingMessageContext final : public ReturningHookInvocation<int> {
public:
    static constexpr HookPoint ConHookPoint = HookPoint::SendDrawingMessage;
    SendDrawingMessageContext(SyncControllerRef target, PartyMessageRef value, bool hostOnly, bool self)
        : controller(target), message(value), onlyHostCanSend(hostOnly), includingSelf(self) {}
    SyncControllerRef controller;
    PartyMessageRef message;
    bool onlyHostCanSend, includingSelf;
};

}
