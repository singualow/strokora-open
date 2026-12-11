using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Diagnostics;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;
using UnityEngine;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static partial class VirtualBoard
    {
        private sealed class Stroke
        {
            internal DrawableElement Drawable;
            internal DrawingElement Line;
            internal CapturedAction Action;
            internal bool Enhanced, Detached, Deleted = true;
            internal VirtualComposition.LayerInkDisplay Ink;
            internal readonly Dictionary<DrawingPoint[], DrawableElement> Parts = new Dictionary<DrawingPoint[], DrawableElement>();
            internal bool WaitingForPen;
        }
        private sealed class Board
        {
            internal DrawModule Module;
            internal int Drawing, NextLayer = 4, Selected = 2, Background;
            internal long Generation, Revision = 1, Accepted, Attempted;
            internal object Surface, History, Connection, Sketch;
            internal readonly List<CapturedLayer> Layers = Enumerable.Range(1, 3).Select(i => Layer(i, i - 1)).ToList();
            internal readonly List<Stroke> Strokes = new List<Stroke>();
            internal readonly Dictionary<int, int> Counts = new Dictionary<int, int>();
            internal readonly Dictionary<DrawableElement, Stroke> Objects = new Dictionary<DrawableElement, Stroke>();
            internal ObservableCollection<DrawableElement> Elements;
            internal VirtualLayerTools<DrawableElement> Tools;
            internal NotifyCollectionChangedEventHandler ObserveElements;
            internal readonly Dictionary<int, Stroke> ById = new Dictionary<int, Stroke>();
            internal VirtualPaintOrder PaintOrder = new VirtualPaintOrder();
            internal int AppliedPaintOrder;
            internal readonly HashSet<int> Moved = new HashSet<int>();
            internal List<LineInformation> Output;
            internal Dictionary<int, LineInformation> Archive = new Dictionary<int, LineInformation>();
            internal readonly HashSet<int> ImportedComicIds = new HashSet<int>();
            internal List<LineInformation> ComicExport;
            internal readonly Queue<int> Repairs = new Queue<int>();
            internal readonly HashSet<int> Requested = new HashSet<int>();
            internal string Error = "";
            internal readonly HashSet<int> DirtyDisplays = new HashSet<int>();
            internal LayerDisplay PreparingDisplay;
            internal readonly List<Stroke> PublishingPen = new List<Stroke>();
            internal bool Frozen, Invoking, Replacing, Closed, NeedsScan;
            internal bool Incomplete;
            internal GameObject NativeTools;
            internal bool RestoreTools;
            internal int PendingSave;
            internal readonly Dictionary<(int, int), LineInformation> Published =
                new Dictionary<(int, int), LineInformation>();
            internal List<VirtualComposition.Piece> Preparing;
            internal int Offset;
            internal readonly Dictionary<(int, int), LineInformation> Next = new Dictionary<(int, int), LineInformation>();
            internal Queue<Action> Changes;
            internal int ChangeCount;
            internal bool NeedsSyncClear;
            internal bool Sending;
            internal readonly Dictionary<DrawableElement, (int order, int layer)> OriginalOrder =
                new Dictionary<DrawableElement, (int, int)>();
            internal readonly Dictionary<int, List<IUndo>> Undo = new Dictionary<int, List<IUndo>>();
            internal readonly Dictionary<int, int> UndoIndices = new Dictionary<int, int>();
            internal readonly ConditionalWeakTable<IUndo, ComicHistoryOrder> ComicHistory = new ConditionalWeakTable<IUndo, ComicHistoryOrder>();
            internal long LastComicHistoryOrder;
            internal readonly Dictionary<int, long> InkVersions = new Dictionary<int, long>();
            internal readonly Dictionary<int, DrawingPoint[][]> Masks = new Dictionary<int, DrawingPoint[][]>();
            internal readonly
                System.Runtime.CompilerServices.ConditionalWeakTable<DrawableElement, CapturedAction> ActiveStrokes =
                new System.Runtime.CompilerServices.ConditionalWeakTable<DrawableElement, CapturedAction>();
            internal Task<DrawingPoint[][]> MaskWork;
            internal CancellationTokenSource MaskCancellation;
            internal int MaskLayer;
            internal DrawableLine LastStarted;
            internal long MaskVersion;
        }
        private sealed class ComicHistoryOrder { internal long Sequence; }
        private static Board _board;
        private static bool _preferred, _clearing;
        private static long _sequence, _ticket, _observedContent, _observedRevision;
        private static object _observedModule, _observedHistory, _observedSurface, _observedSketch;
        private static object _observedLine, _observedShape;
        private static int _observedPoints;
        private static int _observedDrawing;
        private static Task<List<VirtualComposition.Piece>> _worker;
        private static CancellationTokenSource _cancel;
        private static long _workGeneration, _workRevision;
        private static readonly FieldInfo Sketch =
            ReflectionHelper.FindField(typeof(SketchbookDrawModule), "_currentDrawing", typeof(SavedDrawing));
        private static readonly FieldInfo SketchTools =
            ReflectionHelper.FindField(typeof(SketchbookDrawModule), "LayerToolHolder", typeof(GameObject));
        private static readonly FieldInfo Events =
            ReflectionHelper.FindField(typeof(UndoSystem), "undoEventList", typeof(List<IUndo>));
        private static readonly FieldInfo Index = ReflectionHelper.FindField(typeof(UndoSystem), "undoIndex", typeof(int));
        private static readonly MethodInfo Finish =
            ReflectionHelper.FindMethod(typeof(DrawModule), "FinishLine", typeof(void), new[] { typeof(bool) });
        private static CapturedLayer Layer(int id, int rank) => new CapturedLayer { Id = id, Rank = rank, IsVisible = true,
                                                                                    Opacity = 100, AlphaLocked = false };
        private static CapturedLayer Copy(CapturedLayer l) => new CapturedLayer {
            Id = l.Id, Rank = l.Rank, IsVisible = l.IsVisible, Opacity = l.Opacity, AlphaLocked = l.AlphaLocked
        };
        internal static bool Owns(DrawModule m) => m != null && _board != null && ReferenceEquals(_board.Module, m);
        public static bool BindingsReady()
        {
            if (Sketch == null || Events == null || Index == null || Finish == null)
                return false;
            BindLayerServices();
            return true;
        }
        private static DrawModule Active(out int id, out object sketch)
        {
            DrawingEditCoordinator.CheckThread();
            var m = DrawModule.DrawModuleInstance;
            id = 0;
            sketch = null;
            if (!(m is ChainDrawModule || m is SketchbookDrawModule || m is ComicDrawModule) || !DrawingEditCoordinator.IsActive(m) ||
                m.IsPixelArt || m.GetLineParent() == null || !DrawingEditCoordinator.Observe(m))
                return null;
            if (m is ChainDrawModule &&
                (ChainRoundManager.Instance?.SyncedState?.RoundPhase != ChainModeRoundPhase.Drawing ||
                 ChainDGPlayer.ChainLocalPlayer == null || !ReferenceEquals(ChainDGPlayer.ChainLocalPlayer.DrawModule, m) ||
                 !ChainDGPlayer.ChainLocalPlayer.TryGenDrawingId(out id)))
                return null;
            if (m is SketchbookDrawModule)
                sketch = Sketch.GetValue(m);
            if (m is ComicDrawModule) {
                if (!DrawingEditCoordinator.TryComicDrawing(m, out id)) return null;
                sketch = m.GetLineParent();
            }
            return m;
        }
        public static long Ticket()
        {
            var m = Active(out int id, out object sketch);
            long content = m == null ? 0 : DrawingEditCoordinator.ContentRevision;
            long revision = _board?.Revision ?? 0;
            var line = m == null ? null : DrawingEditCoordinator.Line.GetValue(m) as DrawableElement;
            var shape = m == null ? null : DrawingEditCoordinator.Shape.GetValue(m) as DrawableElement;
            int points = (line == null ? 0 : line.GetNumberOfPoints()) + (shape == null ? 0 : shape.GetNumberOfPoints());
            if (!ReferenceEquals(m, _observedModule) || !ReferenceEquals(sketch, _observedSketch) ||
                id != _observedDrawing || !ReferenceEquals(m?.DrawSurface, _observedSurface) ||
                !ReferenceEquals(m?.UndoSystem, _observedHistory) || content != _observedContent ||
                revision != _observedRevision || !ReferenceEquals(_observedLine, line) ||
                !ReferenceEquals(_observedShape, shape) || points != _observedPoints)
            {
                _observedLine = line;
                _observedShape = shape;
                _observedPoints = points;
                _observedModule = m;
                _observedSurface = m?.DrawSurface;
                _observedHistory = m?.UndoSystem;
                _observedSketch = sketch;
                _observedDrawing = id;
                _observedContent = content;
                _observedRevision = revision;
                ++_ticket;
            }
            return m == null ? 0 : _ticket;
        }
        public static int Configure(bool enabled, long ticket)
        {
            if (ticket < 0)
            {
                _preferred = enabled;
                return 1;
            }
            if (Ticket() != ticket)
                return 0;
            var m = Active(out int drawing, out object sketch);
            if (m == null)
            {
                var active = DrawModule.DrawModuleInstance;
                if ((active is ChainDrawModule || active is SketchbookDrawModule || active is ComicDrawModule) && active != null &&
                    active.isActiveAndEnabled && !active.IsPixelArt && !active.HasSubmitted)
                    return 0;
                _preferred = enabled;
                return 1;
            }
            if (Owns(m) == enabled)
            {
                _preferred = enabled;
                return 1;
            }
            if (_board?.Frozen == true || DrawingEditCoordinator.IsBusy || GamePause.Paused)
                return 0;
            using (var edit = DrawingEditCoordinator.TryEnter(m))
            {
                if (edit == null || Ticket() != ticket)
                    return 0;
                _clearing = true;
                try
                {
                    PressureBridge.ClearForBoardReplacement(m, () => {
                        Retire();
                        LayerCanvas.ClearEntire(m);
                    });
                }
                catch
                {
                    DrawingEditCoordinator.Fault(m);
                    throw;
                }
                finally
                {
                    _clearing = false;
                }
            }
            NativeLayerBridge.RestoreAndReset();
            if (enabled)
                Open(m, drawing, sketch, false);
            else
            {
                NativeLayerBridge.Tick(m, NativeLayerBridge.DefaultLayerId);
                for (int i = 0; i < 3; ++i)
                    NativeLayerBridge.SetVisible(m, i, true);
            }
            _preferred = enabled;
            return 1;
        }
        private static void Open(DrawModule m, int drawing, object sketch, bool import)
        {
            var b = new Board { Module = m,
                                Drawing = drawing,
                                Sketch = sketch,
                                Surface = m.DrawSurface,
                                History = m.UndoSystem,
                                Connection = m is ChainDrawModule ? (SyncController)ChainDGPlayer.ChainLocalPlayer.SyncController :
                                    m is ComicDrawModule ? ComicRoundManager.Instance.SyncController : null,
                                Generation = ++_sequence,
                                Background = DrawingEditCoordinator.ReadBackground(m) };
            _board = b;
            b.Elements = DrawingEditCoordinator.Elements(m);
            b.Tools = new VirtualLayerTools<DrawableElement>(b.Elements,
                                                             d => d != null && !d.IsMarkedAsDeleted && Contains(m, d));
            b.ObserveElements = (_, change) => ObserveCollection(b, change);
            b.Elements.CollectionChanged += b.ObserveElements;
            if (m is SketchbookDrawModule && sketch != null && SketchTools?.GetValue(m) is GameObject tools)
            {
                b.NativeTools = tools;
                b.RestoreTools = tools.activeSelf;
                tools.SetActive(false);
            }
            if (m is LayerDrawModule layered)
            {
                layered.SetLayersVisible(new Dictionary<int, bool> { { 0, true }, { 1, true }, { 2, true } });
            }
            if (import && sketch is SavedDrawing saved && TryRestoreSketch(b, saved))
                return;
            if (import)
                ImportNative(b);
            else
                RefreshToolButtons(b);
        }
        private static void ImportNative(Board b)
        {
            foreach (var d in DrawingEditCoordinator.Elements(b.Module).ToArray())
                if (d != null && !d.IsMarkedAsDeleted && !InProgress(b.Module, d))
                {
                    if (b.Module is ChainDrawModule) b.NeedsSyncClear = true;
                    if (b.Module is ComicDrawModule) b.ImportedComicIds.Add(d.Ident);
                    Register(b, d, new CapturedAction { LayerId = Math.Max(1, Math.Min(3, d.Layer + 1)) });
                }
            UpdateAppearance(b);
            RefreshToolButtons(b);
        }
        private static void ObserveCollection(Board b, NotifyCollectionChangedEventArgs change)
        {
            if (!ReferenceEquals(_board, b) || b.Closed || b.Replacing || _clearing)
                return;
            if (b.Module.HasSubmitted && (b.Module is ChainDrawModule || b.Module is ComicDrawModule))
            {
                CloseEditing(b);
                return;
            }
            bool changed = false;
            void Set(Stroke stroke, bool detached)
            {
                if (stroke.Detached == detached)
                    return;
                stroke.Detached = detached;
                SetDeleted(b, stroke, detached || stroke.Drawable == null || stroke.Drawable.IsMarkedAsDeleted);
                if (!stroke.Deleted) SortStroke(b, stroke);
                TouchInk(b, stroke.Action.LayerId);
                InvalidateDisplay(b, stroke.Action.LayerId);
                ApplyAppearance(b, stroke);
                changed = true;
            }
            if (change.Action == NotifyCollectionChangedAction.Reset)
                foreach (var stroke in b.Strokes)
                    Set(stroke, true);
            if (change.OldItems != null)
                foreach (DrawableElement d in change.OldItems)
                    if (!ReferenceEquals(d, null) && b.Objects.TryGetValue(d, out var s))
                        Set(s, true);
            if (change.NewItems != null)
                foreach (DrawableElement d in change.NewItems)
                {
                    if (d == null)
                        continue;
                    if (b.Objects.TryGetValue(d, out var s))
                        Set(s, false);
                    else if (d is DrawableLine line &&
                             ReferenceEquals(DrawingEditCoordinator.Line.GetValue(b.Module), line))
                        StrokeAction(b, d);
                    else if (d is DrawableDisc && DrawingEditCoordinator.Line.GetValue(b.Module) is DrawableLine source &&
                             b.ActiveStrokes.TryGetValue(source, out var tap))
                        b.ActiveStrokes.GetValue(d,
                                                 _ => tap);
                    else if (d is DrawableShape && ReferenceEquals(DrawingEditCoordinator.Shape.GetValue(b.Module), d))
                        StrokeAction(b, d);
                }
            if (changed)
                Changed(b);
        }
        private static bool InProgress(DrawModule m,
                                       DrawableElement d) => ReferenceEquals(d, DrawingEditCoordinator.Line.GetValue(m)) ||
                                                             ReferenceEquals(d, DrawingEditCoordinator.Shape.GetValue(m));
        public static void Tick()
        {
            var m = Active(out int drawing, out object sketch);
            var b = _board;
            if (b != null && b.Closed && m != null)
            {
                Retire();
                b = null;
            }
            if (b != null &&
                (m == null || !ReferenceEquals(b.Module, m) || b.Drawing != drawing || !ReferenceEquals(b.Sketch, sketch) ||
                 !ReferenceEquals(b.History, m.UndoSystem) || !ReferenceEquals(b.Surface, m.DrawSurface) ||
                 (m is ChainDrawModule && !ReferenceEquals(b.Connection, ChainDGPlayer.ChainLocalPlayer.SyncController)) ||
                 (m is ComicDrawModule && !ReferenceEquals(b.Connection, ComicRoundManager.Instance.SyncController))))
            {
                if (b.Module != null && b.Module.HasSubmitted && ReferenceEquals(b.Module, DrawModule.DrawModuleInstance) &&
                    b.Output != null)
                {
                    CloseEditing(b);
                    SendRepairs(b);
                    return;
                }
                Retire();
                b = null;
            }
            if (m == null || _clearing)
            {
                Harvest(null);
                StorageTick(null);
                return;
            }
            if (b == null && _preferred)
            {
                Open(m, drawing, sketch, true);
                b = _board;
            }
            StorageTick(b);
            if (b == null)
            {
                Harvest(null);
                return;
            }
            if (b.Replacing)
            {
                if (_workGeneration != b.Generation || _workRevision != b.Revision) Harvest(null);
                return;
            }
            int bg = DrawingEditCoordinator.ReadBackground(m);
            if (b.Background != bg)
            {
                b.Background = bg;
                Changed(b);
            }
            RefreshIfNeeded(b);
            if (b.Incomplete) { Harvest(null); return; }
            UpdateMask(b);
            AdvanceDisplays(b);
            AdvanceOutput(b);
            SendRepairs(b);
            if (b.Frozen && b.Accepted == b.Revision && !PressureBridge.HasPendingVirtualStroke)
                Resume(b);
        }
        private static Dictionary<(int, int), (sbyte, bool, short)> PublishedOrder(Board b) =>
            b.Published.ToDictionary(p => p.Key, p => (p.Value.Layer, p.Value.IsFill, p.Value.SortingOrder));

        private static void AdvanceOutput(Board b)
        {
            Harvest(b);
            if (_worker == null && b.Accepted != b.Revision && b.Attempted != b.Revision && b.Preparing == null)
            {
                var snapshot = Freeze(b);
                var ordering = PublishedOrder(b);
                _workGeneration = b.Generation;
                _workRevision = b.Attempted = b.Revision;
                _cancel = new CancellationTokenSource();
                var token = _cancel.Token;
                _worker = Task.Run(
                    () =>
                    {
                        var pieces = VirtualComposition.Build(snapshot, token);
                        VirtualComposition.PreserveOrder(pieces, ordering, token);
                        return pieces;
                    },
                    token);
            }
            if (b.Preparing != null)
                PublishSlice(b);
        }
        private static void Harvest(Board b)
        {
            if (_worker == null || !_worker.IsCompleted)
                return;
            try
            {
                var pieces = _worker.GetAwaiter().GetResult();
                if (b != null && b.Generation == _workGeneration && b.Revision == _workRevision)
                {
                    b.Preparing = pieces;
                    b.Offset = 0;
                    b.Next.Clear();
                }
            }
            catch (OperationCanceledException)
            {
                if (b != null && b.Generation == _workGeneration && b.Revision == _workRevision)
                    b.Error = "本次可见图元合成已取消";
            }
            catch (Exception e)
            {
                if (b != null && b.Generation == _workGeneration && b.Revision == _workRevision)
                {
                    b.Error = e.Message;
                    b.Frozen = false;
                    b.PendingSave = 0;
                }
            }
            finally
            {
                _worker = null;
                _cancel.Dispose();
                _cancel = null;
            }
        }
        private static void Changed(Board b)
        {
            ++b.Revision;
            if (_workGeneration == b.Generation) _cancel?.Cancel();
            if (!b.Incomplete)
                b.Error = "";
            b.Preparing = null;
            b.Changes = null;
            b.Next.Clear();
            DrawingEditCoordinator.Touch(b.Module);
        }
        private static LayerDocument Freeze(Board b, bool forFill = false)
        {
            var doc = new LayerDocument {
                LayerMode = DrawingSnapshotFiles.ConVirtualMode,
                Source = b.Module.GetType().FullName,
                BackgroundColor = b.Background,
                SelectedLayerId = b.Selected,
                LayerSnapshots = b.Layers.Select(Copy).ToList(),
                Elements = new List<DrawingElement>(),
                Actions = new List<CapturedAction>()
            };
            var layers = new HashSet<int>(doc.LayerSnapshots.Select(l => l.Id));
            for (int index = 0; index < b.Strokes.Count; ++index) {
                var stroke = b.Strokes[index];
                if (stroke.Deleted || !layers.Contains(stroke.Action.LayerId)) continue;
                doc.Elements.Add(forFill ? stroke.Line.WithIdent(index) : stroke.Line);
                doc.Actions.Add(stroke.Action);
                if (!forFill && stroke.Enhanced) (doc.EnhancedFillIds ??= new List<int>()).Add(stroke.Line.Ident);
            }
            return doc;
        }
        private static void Register(Board b, DrawableElement d, CapturedAction action)
        {
            if (d == null || b.Objects.ContainsKey(d))
                return;
            var info = DrawingEditCoordinator.CaptureLine(b.Module, d);
            if (info?.Points == null || info.Points.Length == 0 || !info.IsNormalized)
            {
                b.Error = "图元 " + d.Ident + " 尚无可导出的归一化几何，已保留当前画布";
                b.Incomplete = true;
                DrawingEditCoordinator.Fault(b.Module);
                return;
            }
            var line = DrawingGameValues.Freeze(info);
            b.PaintOrder.Register(action, line.DrawElementType == 3, b.Layers);
            b.PaintOrder.Commit(action);
            RefreshPaintOrder(b);
            var renderer = d.GetGenericRenderer();
            b.OriginalOrder[d] = (renderer.SortingOrder, renderer.SortingLayerID);
            SortDrawable(b, d, action);
            var s =
                new Stroke { Drawable = d, Line = line, Action = action, Enhanced = FillOrigins.Contains(d) };
            b.Strokes.Add(s);
            b.Objects.Add(d, s);
            b.ById[line.Ident] = s;
            SetDeleted(b, s, false);
            AddedInk(b, action);
            InvalidateDisplay(b, action.LayerId);
        }
        private static void AddedInk(Board b, CapturedAction action)
        {
            if (action.Eraser || action.Mask == null || !b.Masks.TryGetValue(action.LayerId, out var current) ||
                !ReferenceEquals(action.Mask, current))
                TouchInk(b, action.LayerId);
        }
        private static void SetDeleted(Board b, Stroke stroke, bool deleted)
        {
            if (stroke.Deleted == deleted) return;
            stroke.Deleted = deleted;
            int layer = stroke.Action.LayerId;
            b.Counts.TryGetValue(layer, out int count);
            b.Counts[layer] = count + (deleted ? -1 : 1);
        }
        private static void TouchInk(Board b, int layer)
        {
            b.InkVersions.TryGetValue(layer, out long version);
            b.InkVersions[layer] = checked(version + 1);
            b.Masks.Remove(layer);
        }
        private static List<(DrawingElement Line, CapturedAction Action)> FreezeLayerInk(Board b, int layer) =>
            b.Strokes.Where(s => !s.Deleted && s.Action.LayerId == layer).Select(s => (s.Line, s.Action)).ToList();

        private static void CollectMask(Board b)
        {
            try
            {
                var paths = b.MaskWork.GetAwaiter().GetResult();
                b.InkVersions.TryGetValue(b.MaskLayer, out var revision);
                if (revision == b.MaskVersion) b.Masks[b.MaskLayer] = paths;
            }
            catch (OperationCanceledException) {}
            finally
            {
                b.MaskWork = null;
                b.MaskCancellation.Dispose();
                b.MaskCancellation = null;
            }
        }
        private static void StopMask(Board b)
        {
            if (b.MaskWork == null) return;
            b.MaskCancellation.Cancel();
            CollectMask(b);
        }
        private static void UpdateMask(Board b)
        {
            if (b.MaskWork?.IsCompleted == true) CollectMask(b);
            var layer = b.Layers.Find(l => l.Id == b.Selected);
            if (layer?.AlphaLocked != true || b.Masks.ContainsKey(layer.Id) || b.MaskWork != null)
                return;
            int id = layer.Id;
            var ink = FreezeLayerInk(b, id);
            b.MaskLayer = id;
            b.InkVersions.TryGetValue(id, out b.MaskVersion);
            b.MaskCancellation = new CancellationTokenSource();
            var token = b.MaskCancellation.Token;
            b.MaskWork = Task.Run(() => VirtualComposition.InkMask(ink, token), token);
        }
        private static DrawingPoint[][] CurrentMask(Board b, int id)
        {
            RefreshIfNeeded(b);
            if (b.Masks.TryGetValue(id, out var mask)) return mask;
            b.InkVersions.TryGetValue(id, out long version);
            if (b.MaskWork != null && b.MaskLayer == id && b.MaskVersion == version)
            {
                CollectMask(b);
                if (b.Masks.TryGetValue(id, out mask)) return mask;
            }
            return b.Masks[id] = VirtualComposition.InkMask(FreezeLayerInk(b, id), CancellationToken.None);
        }
        private static CapturedAction ActionAtStart(Board b, bool fill=false)
        {
            var layer = b.Layers.Find(l => l.Id == b.Selected);
            var action =
                new CapturedAction { LayerId = b.Selected, Eraser = !fill && b.Module.ActiveDrawTool == DrawModule.DrawTool.TipEx };
            if (layer.AlphaLocked == true) action.Mask = CurrentMask(b, layer.Id);
            return action;
        }
        private static CapturedAction StrokeAction(Board b, DrawableElement drawable, DrawableElement source = null)
        {
            return b.ActiveStrokes.GetValue(source ?? drawable, key =>
                !ReferenceEquals(key, drawable) && b.ActiveStrokes.TryGetValue(drawable, out var action)
                    ? action : ActionAtStart(b,FillOrigins.Contains(drawable)));
        }
        public static void Started(DrawModule m)
        {
            if (Owns(m) && !_board.Closed && !_clearing && !_board.Replacing && !PressureBridge.IsFinishingFallback &&
                DrawingEditCoordinator.Line.GetValue(m) is DrawableLine line && line != null)
            {
                var b = _board;
                var action = StrokeAction(b, line);
                if (b.LastStarted is DrawableLine previous && previous == null &&
                    b.ActiveStrokes.TryGetValue(previous, out var abandoned))
                    b.PaintOrder.CancelUnpublished(abandoned);
                b.LastStarted = line;
                if (m.ActiveDrawTool != DrawModule.DrawTool.Brush)
                    return;
                var layer = b.Layers.First(l => l.Id == action.LayerId);
                b.PaintOrder.Register(action, false, b.Layers);
                RefreshPaintOrder(b);
                SortDrawable(b, line, action);
                var surface = m.DrawSurface;
                float minX = surface.MinX, maxX = surface.MaxX, minY = surface.MinY, maxY = surface.MaxY;
                Matrix4x4? sourceToPanel=null, panelToSource=null;
                if (m is ComicDrawModule && action.Mask != null) {
                    var panel = m.GetLineParent();
                    var rect = panel.rect;
                    minX=rect.xMin; maxX=rect.xMax; minY=rect.yMin; maxY=rect.yMax;
                    sourceToPanel=panel.worldToLocalMatrix*line.transform.localToWorldMatrix;
                    panelToSource=line.transform.worldToLocalMatrix*panel.localToWorldMatrix;
                }
                PressureBridge.BeginVirtualPreview(
                    m, line, (layer.Opacity ?? 100) / 100f,
                    action.Mask == null ? null : p => VirtualComposition.ClipLive(p, action.Mask, minX, maxX, minY, maxY,sourceToPanel,panelToSource));
            }
        }
        public static void Finished(DrawModule m, DrawableElement d)
        {
            var b = _board;
            if (!Owns(m) || b.Closed || b.Replacing || _clearing || b.Objects.ContainsKey(d))
                return;
            DrawableElement original = PressureBridge.PublishingVirtualSource ?? d;
            var action = StrokeAction(b, d, original);
            if (ReferenceEquals(b.LastStarted, original) || (d is DrawableDisc && !ReferenceEquals(b.LastStarted, null) &&
                b.ActiveStrokes.TryGetValue(b.LastStarted, out var tap) && ReferenceEquals(tap, action)))
                b.LastStarted = null;
            Register(b, d, action);
            Changed(b);
            if (b.Objects.TryGetValue(d, out var stroke))
            {
                stroke.WaitingForPen = PressureBridge.PublishingVirtualSource != null && !PressureBridge.IsFinishingFallback;
                if (stroke.WaitingForPen) b.PublishingPen.Add(stroke);
                ApplyAppearance(b, stroke);
            }
        }
        private static void RefreshIfNeeded(Board b)
        {
            if (!b.NeedsScan) return;
            b.NeedsScan = false;
            Refresh(b);
        }
        private static void Refresh(Board b)
        {
            foreach (var s in b.Strokes)
            {
                bool gone = s.Detached || s.Drawable == null || s.Drawable.IsMarkedAsDeleted;
                if (gone != s.Deleted)
                {
                    SetDeleted(b, s, gone);
                    if (!gone) SortStroke(b, s);
                    TouchInk(b, s.Action.LayerId);
                    InvalidateDisplay(b, s.Action.LayerId);
                    Changed(b);
                }
                if (gone)
                    continue;
                if (b.Moved.Remove(s.Line.Ident))
                {
                    var info = DrawingEditCoordinator.CaptureLine(b.Module, s.Drawable);
                    if (info?.Points != null && info.IsNormalized)
                    {
                        s.Line = DrawingGameValues.Freeze(info);
                        s.Ink = null;
                        TouchInk(b, s.Action.LayerId);
                        InvalidateDisplay(b, s.Action.LayerId);
                        Changed(b);
                    }
                }
                int color = s.Drawable.RGBColor.ToHex();
                if (color != s.Line.Color)
                {
                    s.Line = VirtualComposition.Copy(s.Line);
                    s.Line.Color = color;
                    Changed(b);
                }
            }
            UpdateAppearance(b);
            RefreshToolButtons(b);
        }
        public static void History(DrawModule m)
        {
            if (Owns(m))
                _board.NeedsScan = true;
        }
        public static bool Contains(DrawModule m, DrawableElement d)
        {
            if (!Owns(m))
                return true;
            if (d == null)
                return false;
            if (_board.Objects.TryGetValue(d, out var stroke))
                return stroke.Action.LayerId == _board.Selected;
            if (_board.ActiveStrokes.TryGetValue(d, out var action))
                return action.LayerId == _board.Selected;
            return InProgress(m, d);
        }
        public static List<DrawableElement> Filter(DrawModule m, List<DrawableElement> list)
        {
            var b = _board;
            if (!Owns(m) || _clearing || b.Replacing)
                return list;
            return b.Tools.Owned(list, m is LayerDrawModule);
        }
        private static void RefreshToolButtons(Board b)
        {
            if (!ReferenceEquals(b, _board) || _clearing || b.Replacing || b.Module == null)
                return;
            var hub = DrawingEditCoordinator.ToolHub.GetValue(b.Module) as DrawingToolHub;
            if (hub == null)
                return;
            hub.SetEraseButtons(b.Module is ComicDrawModule ? b.Module.HasOwnLines : b.Tools.HasContent);
        }
        public static bool Blocked()
        {
            var b = _board;
            if (b == null)
                return false;
            var l = b.Layers.Find(layer => layer.Id == b.Selected);
            return b.Incomplete || b.Replacing || b.Frozen || l == null || !l.IsVisible;
        }
        public static bool Clearing() => _clearing || _board?.Replacing == true;
        private static bool NeedsCompositedHitTest(Board b) =>
            b.Layers.Any(l => l.IsVisible && l.Opacity != 100) || b.Strokes.Any(s => !s.Deleted && (s.Action.Eraser ||
                                                                                                    s.Action.Mask != null));
        private static void SortDrawable(Board b, DrawableElement d, CapturedAction action)
        {
            var slot = b.PaintOrder.Position(action);
            int band = DrawHelpers.GetSortingLayer(slot.Layer, false, DrawHelpers.SortLayerType.Normal);
            var renderer = d.GetGenericRenderer();
            if (renderer.SortingLayerID != band)
                renderer.SortingLayerID = band;
            if (renderer.SortingOrder != slot.Order)
                renderer.SortingOrder = slot.Order;
            if (d is DrawableShape shape && d.DrawType == DrawElementT.Fill && shape.OutlinePolyLine != null)
            {
                shape.OutlinePolyLine.SortingLayerID = band;
                shape.OutlinePolyLine.SortingOrder = slot.Order + 1;
            }
        }
        private static void RefreshPaintOrder(Board b)
        {
            if (b.AppliedPaintOrder == b.PaintOrder.Revision)
                return;
            foreach (var s in b.Strokes)
                if (!s.Deleted && s.Drawable != null && b.Layers.Any(l => l.Id == s.Action.LayerId))
                    SortStroke(b, s);
            b.AppliedPaintOrder = b.PaintOrder.Revision;
        }
        private static void SortStroke(Board b, Stroke s)
        {
            SortDrawable(b, s.Drawable, s.Action);
            foreach (var part in s.Parts.Values)
                if (part != null) SortDrawable(b, part, s.Action);
        }
        private static void CloseEditing(Board b)
        {
            if (b.Closed) return;
            b.Closed = true;
            if (b.ObserveElements != null)
            {
                b.Elements.CollectionChanged -= b.ObserveElements;
                b.ObserveElements = null;
            }
            b.PreparingDisplay?.Cancellation.Cancel();
            b.MaskCancellation?.Cancel();
        }
        private static void Retire()
        {
            var b = _board;
            _board = null;
            _cancel?.Cancel();
            if (b != null)
            {
                b.Changes = null;
                CloseEditing(b);
                StopMask(b);
                if (b.NativeTools != null)
                    b.NativeTools.SetActive(b.RestoreTools);
                StopDisplays(b);
                foreach (var stroke in b.Strokes)
                {
                    var d = stroke.Drawable;
                    if (d == null || d.IsMarkedAsDeleted)
                        continue;
                    d.gameObject.SetActive(true);
                    var renderer = d.GetGenericRenderer();
                    renderer.enabled = true;
                    renderer.Color = d.RGBColor;
                    if (b.OriginalOrder.TryGetValue(d, out var original))
                    {
                        renderer.SortingOrder = original.order;
                        renderer.SortingLayerID = original.layer;
                    }
                    if (d is DrawableShape shape && stroke.Line.DrawElementType == 3 && shape.OutlinePolyLine != null)
                    {
                        shape.OutlinePolyLine.enabled = true;
                        shape.OutlinePolyLine.Color = d.RGBColor;
                        shape.OutlinePolyLine.SortingOrder = renderer.SortingOrder;
                        shape.OutlinePolyLine.SortingLayerID = renderer.SortingLayerID;
                    }
                }
            }
        }
        public static void Stop()
        {
            StopStorage();
            Retire();
            try
            {
                _worker?.GetAwaiter().GetResult();
            }
            catch (OperationCanceledException)
            {
            }
            catch (Exception)
            {
            }
            _worker = null;
            _cancel?.Dispose();
            _cancel = null;
            _preferred = false;
        }
    }
}
