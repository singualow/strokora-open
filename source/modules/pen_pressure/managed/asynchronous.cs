using System;
using System.Collections.Generic;
using System.Collections.Specialized;
using System.Diagnostics;
using System.Reflection;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class PressureBridge
    {
        private const double ConPublicationSliceMilliseconds = 2;

        private sealed class PendingStroke
        {
            internal DrawModule Module;
            internal DrawableLine Preview;
            internal DrawableShape Candidate;
            internal bool NativeMutationStarted;
            internal bool EndingSyncFailed;
            internal PressurePreview Contours;
            internal Transform Parent;
            internal DrawableSurface Surface;
            internal UndoSystem History;
            internal System.Collections.ObjectModel.ObservableCollection<DrawableElement> Elements;
            internal PressureGeometryWork Work;
            internal readonly MultiUndo Undo = new MultiUndo();
            internal readonly List<(Renderer Renderer, bool WasHidden)> Visuals = new List<(Renderer, bool)>();
            internal readonly List<(Collider2D Collider, bool WasEnabled)> Collisions = new List<(Collider2D, bool)>();
            internal List<PressurePolygon> Polygons;
            internal int Next, Group, Layer, SortingOrder, SortingLayer, DrawingId;
            internal byte Brush;
            internal Color Color;
            internal string Owner;
            internal Vector3 Position, Scale;
            internal Quaternion Rotation;
            internal object Controller;

            internal bool Current()
            {
                return CurrentCanvas() && Preview != null && !Preview.IsMarkedAsDeleted &&
                    ReferenceEquals(Preview.transform.parent, Parent) && Elements.Contains(Preview);
            }

            internal bool CurrentCanvas()
            {
                if (Module == null ||
                    !ReferenceEquals(Module.UndoSystem, History) || !ReferenceEquals(Module.DrawSurface, Surface) ||
                    !ReferenceEquals(GetCreatedDrawables(Module), Elements)) return false;
                if (Module is ChainDrawModule) {
                    var player = ChainDGPlayer.ChainLocalPlayer;
                    return player != null && ReferenceEquals(player.DrawModule, Module) &&
                        player.TryGenDrawingId(out int drawingId) && drawingId == DrawingId &&
                        ReferenceEquals(player.SyncController, Controller);
                }
                if (Module is ComicDrawModule) {
                    var player = ComicDGPlayer.ComicLocalPlayer;
                    return ReferenceEquals(Module.GetLineParent(), Parent) && player != null &&
                        ReferenceEquals(player.DrawModule, Module) && player.TryGenDrawingId(out int id) &&
                        id == DrawingId && ReferenceEquals(ComicRoundManager.Instance?.SyncController, Controller);
                }
                if (Module is LobbyDrawModule)
                    return ReferenceEquals(LobbyManager.Instance?.SyncController, Controller);
                if (Module is SyncDrawModule) {
                    var player = SyncDGPlayer.SyncLocalPlayer;
                    var round = SyncRoundManager.Instance;
                    return player != null && round?.SyncedState != null &&
                        ReferenceEquals(player.DrawModule, Module) && player.IsActivePlayer &&
                        player.TryGenDrawingId(out int drawingId) && drawingId == DrawingId &&
                        ReferenceEquals(round.SyncController, Controller) &&
                        (round.SyncedState.RoundPhase == SyncModeRoundPhase.Drawing ||
                         round.SyncedState.RoundPhase == SyncModeRoundPhase.RoundEnding);
                }
                return true;
            }
        }

        private static readonly PressureWorkQueue<PendingStroke> Pending = new PressureWorkQueue<PendingStroke>();
        private static readonly MethodInfo NativeFinish = ReflectionHelper.FindMethod(
            typeof(DrawModule), "FinishLine", typeof(void), new[] { typeof(bool) });
        private static readonly FieldInfo ShapeInProgressField = ReflectionHelper.FindField(
            typeof(DrawModule), "ShapeInProgress", typeof(DrawableShape));
        private static readonly MethodInfo SetSelectedLayer = ReflectionHelper.FindProperty(
            typeof(DrawModule), "SelectedLayer", typeof(int))?.GetSetMethod(true);
        private static readonly FieldInfo NativeColor = ReflectionHelper.FindField(
            typeof(DrawModule), "RGBColor", typeof(Color));
        private static readonly FieldInfo NativeBackgroundColor = ReflectionHelper.FindField(
            typeof(DrawModule), "colorBeforeBGColor", typeof(Color?));
        private static readonly FieldInfo NativeLastPosition = ReflectionHelper.FindField(
            typeof(DrawModule), "lastPos", typeof(Vector2));
        private static PendingStroke _enqueued, _publishing;
        private static bool _finishingFallback, _draining;
        private static DrawModule _clearingBoard;
        internal static bool IsFinishingFallback => _finishingFallback;
        internal static bool HasPendingVirtualStroke => Pending.Count != 0 || _draining;
        internal static DrawableLine PublishingVirtualSource => _publishing?.Preview;
        internal static Action<DrawModule, DrawableLine> CompleteVirtualStroke;
        internal static void ClearForBoardReplacement(DrawModule module, Action clear)
        {
            if (_draining || !ReferenceEquals(_clearingBoard, null))
                throw new InvalidOperationException("笔画正在发布");
            if (OwnsPreview(module))
                ResetStrokeState();
            foreach (var stroke in Pending.DiscardWhere(s => ReferenceEquals(s.Module, module)))
            {
                Reveal(stroke);
                stroke.Contours?.Dispose();
            }
            LineInProgressField.SetValue(module, null);
            ShapeInProgressField.SetValue(module, null);
            _clearingBoard = module;
            try { clear(); }
            finally { _clearingBoard = null; }
        }

        private static void EnqueueStroke(DrawModule module, PressureGeometryInput input)
        {
            var preview = _previewLine;
            var renderer = preview.GetGenericRenderer();
            var pending = new PendingStroke {
                Module = module, Preview = preview, Contours = _preview,
                Parent = preview.transform.parent, Surface = module.DrawSurface, History = module.UndoSystem,
                Elements = GetCreatedDrawables(module), Group = _activeGroupId, Layer = preview.Layer,
                Brush = preview.BrushSize, Color = preview.RGBColor, Owner = preview.Owner,
                SortingOrder = renderer.SortingOrder, SortingLayer = renderer.SortingLayerID,
                Position = preview.transform.localPosition, Rotation = preview.transform.localRotation,
                Scale = preview.transform.localScale
            };
            if (module is ChainDrawModule) {
                var player = ChainDGPlayer.ChainLocalPlayer;
                if (player == null || !player.TryGenDrawingId(out pending.DrawingId))
                    throw new InvalidOperationException("Pressure drawing identity is unavailable.");
                pending.Controller = player.SyncController;
            }
            else if (module is ComicDrawModule) {
                var player = ComicDGPlayer.ComicLocalPlayer;
                pending.Controller = ComicRoundManager.Instance?.SyncController;
                if (player == null || !ReferenceEquals(player.DrawModule, module) || pending.Controller == null ||
                    !ReferenceEquals(pending.Parent, module.GetLineParent()) || !player.TryGenDrawingId(out pending.DrawingId))
                    throw new InvalidOperationException("无法确定漫画笔画所属分镜");
            }
            else if (module is LobbyDrawModule) pending.Controller = LobbyManager.Instance?.SyncController;
            else if (module is SyncDrawModule) {
                var player = SyncDGPlayer.SyncLocalPlayer;
                var round = SyncRoundManager.Instance;
                if (player == null || !ReferenceEquals(player.DrawModule, module) || round?.SyncedState == null ||
                    round.SyncController == null || !player.IsActivePlayer || !player.TryGenDrawingId(out pending.DrawingId))
                    throw new InvalidOperationException("Pressure guessing drawing identity is unavailable.");
                pending.Controller = round.SyncController;
            }
            var sortOrder = module.SortOrder;
            int previousCount = sortOrder.StrokeCount(false);
            try {
                sortOrder.IncreaseStrokeCount(false);
                LineInProgressField.SetValue(module, null);
                pending.Work = Pending.Enqueue(pending, input);
            }
            catch {
                LineInProgressField.SetValue(module, preview);
                sortOrder.SetStrokeCount(previousCount, false);
                throw;
            }
            _enqueued = pending;
            _preview?.Hold();
            _preview = null;
            _previewLine = null;
        }

        public static void TickPending()
        {
            if (Pending.Count != 0) DrainPending(Stopwatch.StartNew());
            TickSyncRecord();
        }

        private static bool DrainPending(Stopwatch slice)
        {
            if (_draining) return false;
            _draining = true;
            try {
                while (Pending.Count != 0) {
                    var pending = Pending.Peek();
                    bool isCurrent = pending.Current();
                    if (isCurrent && pending.EndingSyncFailed && !Pending.IsStopping) return false;
                    if (isCurrent && !pending.EndingSyncFailed) {
                        if (slice != null && !pending.Work.Task.IsCompleted) break;
                        if (!Publish(pending, slice)) break;
                    }
                    else {
                        Reveal(pending);
                        if (pending.NativeMutationStarted) CompleteVirtualStroke?.Invoke(pending.Module, pending.Preview);
                        pending.Contours?.Dispose();
                    }
                    Pending.Retire();
                    if (slice != null && slice.Elapsed.TotalMilliseconds >= ConPublicationSliceMilliseconds) break;
                }
                return Pending.Count == 0;
            }
            finally { _draining = false; }
        }

        public static bool Flush(bool finishActive)
        {
            if (!ReferenceEquals(_clearingBoard, null) && ReferenceEquals(_clearingBoard, DrawModule.DrawModuleInstance)) return true;
            if (_draining) return false;
            if (finishActive)
            {
                if (OwnsPreview(_activeModule))
                    NativeFinish.Invoke(_activeModule, new object[] { false });
                else
                {
                    var module = DrawModule.DrawModuleInstance;
                    if (CanOutlineOrdinaryStroke(module, out _))
                        NativeFinish.Invoke(module, new object[] { true });
                }
            }
            return DrainPending(null);
        }

        private static bool Publish(PendingStroke pending, Stopwatch slice)
        {
            DrawModule module = pending.Module;
            if (DrawingEditCoordinator.IsBusy) return false;
            bool endingSync = module is SyncDrawModule &&
                SyncRoundManager.Instance?.SyncedState?.RoundPhase == SyncModeRoundPhase.RoundEnding &&
                pending.Current();
            bool canObserveActiveCanvas = !module.HasSubmitted && !Pending.IsStopping && !endingSync;
            using var edit = canObserveActiveCanvas ? DrawingEditCoordinator.TryEnter(module) : null;
            if (canObserveActiveCanvas && edit == null) return false;
            var activeLine = LineInProgressField.GetValue(module);
            var activeShape = ShapeInProgressField.GetValue(module);
            int selectedLayer = module.SelectedLayer;
            _publishing = pending;
            try {
                if (pending.Polygons == null) pending.Polygons = pending.Work.Task.GetAwaiter().GetResult();
                SetSelectedLayer.Invoke(module, new object[] { pending.Layer });
                while (pending.Next < pending.Polygons.Count) {
                    if (!pending.Current()) {
                        Reveal(pending);
                        if (pending.NativeMutationStarted) CompleteVirtualStroke?.Invoke(module, pending.Preview);
                        DrawingEditCoordinator.Fault(module);
                        return true;
                    }
                    var polygon = pending.Polygons[pending.Next];
                    if (polygon.Points == null || polygon.Points.Count < 3)
                        throw new InvalidOperationException("Pressure publication contains an incomplete contour.");
                    var drawable = CreatePolygon(pending, polygon);
                    pending.Candidate = null;
                    foreach (var renderer in drawable.GetComponentsInChildren<Renderer>(true)) {
                        pending.Visuals.Add((renderer, renderer.forceRenderingOff));
                        renderer.forceRenderingOff = true;
                    }
                    foreach (var collider in drawable.GetComponentsInChildren<Collider2D>(true)) {
                        pending.Collisions.Add((collider, collider.enabled));
                        collider.enabled = false;
                    }
                    if (!GroupPolygons.TryGetValue(pending.Group, out var group))
                        GroupPolygons.Add(pending.Group, group = new List<DrawableElement>());
                    group.Add(drawable); PolygonGroups[drawable] = pending.Group;
                    ++pending.Next;
                    if (slice != null && slice.Elapsed.TotalMilliseconds >= ConPublicationSliceMilliseconds && pending.Next < pending.Polygons.Count)
                        return false;
                }
                Reveal(pending);
                foreach (var drawable in GroupPolygons[pending.Group]) {
                    if (!pending.Current()) throw new InvalidOperationException("Pressure canvas changed before activation.");
                    module.CheckSpecialMode(drawable, true);
                }
                CompleteVirtualStroke?.Invoke(module, pending.Preview);
                pending.Elements.Remove(pending.Preview);
                pending.Contours?.Dispose(false);
                pending.Preview.gameObject.SetActive(false);
                UnityEngine.Object.Destroy(pending.Preview.gameObject);
                DrawingEditCoordinator.Touch(module);
                return true;
            }
            catch (Exception exception) {
                Reveal(pending);
                if (!pending.NativeMutationStarted && pending.Current()) {
                    if (pending.Candidate != null) UnityEngine.Object.Destroy(pending.Candidate.gameObject);
                    try { FinishPreview(pending); }
                    catch (Exception fallback) {
                        DrawingEditCoordinator.Fault(module);
                        UnityEngine.Debug.LogError("[咕咕插件] Pressure native fallback did not complete: " + fallback);
                    }
                }
                else {
                    DrawingEditCoordinator.Fault(module);
                    UnityEngine.Debug.LogError("[咕咕插件] Pressure publication stopped after a partial native change: " + exception);
                    CompleteVirtualStroke?.Invoke(module, pending.Preview);
                }
                return !pending.EndingSyncFailed;
            }
            finally {
                try {
                    LineInProgressField.SetValue(module, activeLine);
                    ShapeInProgressField.SetValue(module, activeShape);
                    SetSelectedLayer.Invoke(module, new object[] { selectedLayer });
                }
                finally { _publishing = null; }
            }
        }

        private static void Reveal(PendingStroke pending)
        {
            foreach (var visual in pending.Visuals)
                if (visual.Renderer != null) visual.Renderer.forceRenderingOff = visual.WasHidden;
            foreach (var collision in pending.Collisions)
                if (collision.Collider != null) collision.Collider.enabled = collision.WasEnabled;
            pending.Visuals.Clear(); pending.Collisions.Clear();
        }

        private static void PublishEndingSync(PendingStroke pending, DrawableElement drawable)
        {
            if (!(pending.Module is SyncDrawModule) ||
                SyncRoundManager.Instance?.SyncedState?.RoundPhase != SyncModeRoundPhase.RoundEnding) return;
            try {
                if (!pending.CurrentCanvas() || !(pending.Controller is MatchSyncController controller) ||
                    drawable == null || !ReferenceEquals(drawable.transform.parent, pending.Parent))
                    throw new InvalidOperationException("Pressure guessing drawing changed before ending publication.");
                var line = drawable.ToLineInformation(pending.Module.SpecialMode == GameSpecialMode.Weight);
                if (line?.Points == null || line.Points.Length == 0)
                    throw new InvalidOperationException("Pressure ending publication contains no geometry.");
                var message = new CommonGameModeMessages.AddSingleLine {
                    DrawId = pending.DrawingId, Line = line, Version = ++DrawingContainer.LastVersion };
                DrawingContainerLookup.Instance.ReceiveSingleLine(message);
                if (!pending.CurrentCanvas() ||
                    SyncRoundManager.Instance.SyncedState.RoundPhase != SyncModeRoundPhase.RoundEnding)
                    throw new InvalidOperationException("Pressure guessing connection changed before ending send.");
                controller.SendSingleLine(message, includingSelf: false);
            }
            catch {
                pending.EndingSyncFailed = true;
                throw;
            }
        }

        private static void FinishPreview(PendingStroke pending)
        {
            pending.Contours?.Dispose();
            DrawModule module = pending.Module;
            var parent = module.GetLineParent();
            object color = NativeColor.GetValue(module);
            object backgroundColor = NativeBackgroundColor.GetValue(module);
            object lastPosition = NativeLastPosition.GetValue(module);
            SetSelectedLayer.Invoke(module, new object[] { pending.Layer });
            var sortOrder = module.SortOrder;
            int strokeCount = sortOrder.StrokeCount(false);
            bool endingSync = module is SyncDrawModule &&
                SyncRoundManager.Instance?.SyncedState?.RoundPhase == SyncModeRoundPhase.RoundEnding;
            DrawableElement replacement = null;
            NotifyCollectionChangedEventHandler added = (sender, args) => {
                if (args.Action == NotifyCollectionChangedAction.Add && args.NewItems != null)
                    foreach (DrawableElement value in args.NewItems) replacement = value;
            };
            if (endingSync) pending.Elements.CollectionChanged += added;
            _finishingFallback = true;
            try {
                LineInProgressField.SetValue(module, pending.Preview);
                DrawingEditCoordinator.SetLineParent(module, (RectTransform)pending.Parent);
                NativeColor.SetValue(module, pending.Color);
                NativeBackgroundColor.SetValue(module, (Color?)pending.Color);
                sortOrder.SetStrokeCount(pending.SortingOrder, false);
                pending.NativeMutationStarted = true;
                NativeFinish.Invoke(module, new object[] { false });
                if (endingSync) {
                    var finished = pending.Elements.Contains(pending.Preview) ? pending.Preview : replacement;
                    if (finished != null) PublishEndingSync(pending, finished);
                }
            }
            finally {
                if (endingSync) pending.Elements.CollectionChanged -= added;
                sortOrder.SetStrokeCount(strokeCount, false);
                DrawingEditCoordinator.SetLineParent(module, parent);
                NativeColor.SetValue(module, color);
                NativeBackgroundColor.SetValue(module, backgroundColor);
                NativeLastPosition.SetValue(module, lastPosition);
                _finishingFallback = false;
            }
        }

        public static void StopWork()
        {
            Pending.Stop();
        }

        public static void StopPending()
        {
            StopWork();
            try {
                DrainPending(null);
            }
            finally { StopSyncRecords(); }
        }

    }
}
