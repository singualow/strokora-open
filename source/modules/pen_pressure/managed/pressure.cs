using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Reflection;
using System.Threading;
using Clipper2Lib;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class PressureBridge
    {
        internal enum FinishResult { Native = 0, NativeWithoutPoint = 1, Completed = 2 }
        internal enum EraseResult { NotGrouped = 0, Completed = 1, Failed = 2 }

        internal sealed class MultiUndo : IUndo
        {
            internal readonly List<IUndo> Events;

            public MultiUndo(List<IUndo> source = null)
            {
                Events = source == null ? new List<IUndo>() : new List<IUndo>(source);
            }

            public void Undo()
            {
                for (int index = Events.Count - 1; index >= 0; --index)
                    Events[index].Undo();
            }

            public void Redo()
            {
                for (int index = 0; index < Events.Count; ++index)
                    Events[index].Redo();
            }
        }


        private static readonly FieldInfo LineInProgressField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "LineInProgress", typeof(global::DrawableLine));
        private static readonly FieldInfo CreatedDrawablesField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "CreatedDrawablesByMe", typeof(global::System.Collections.ObjectModel.ObservableCollection<DrawableElement>));
        private static readonly FieldInfo ShapeFinishedField =
            ReflectionHelper.FindField(
                typeof(ShapeCreator), "<Finished>k__BackingField", typeof(global::System.Boolean));
        private static readonly FieldInfo DrawingToolHubField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "DrawingToolHub", typeof(global::DrawingToolHub));
        private static readonly FieldInfo LastInputModeField =
            ReflectionHelper.FindField(typeof(DrawInput), "LastInputMode",
                typeof(DrawInput).Assembly.GetType("DrawInput+InputMode", false), true);
        private static readonly MethodInfo NativeAppendFinishingPoint = ReflectionHelper.FindMethod(
            typeof(DrawModule), "TryAcquirePointAndAddToLine", typeof(void), Type.EmptyTypes);
        private static readonly List<IUndo> CapturedUndo = new List<IUndo>();
        private static UndoSystem _capturedUndoHistory;
        private static readonly List<(UndoSystem History, MultiUndo Undo)> RetainedCapturedUndo =
            new List<(UndoSystem, MultiUndo)>();
        private static IUndo _committingCapturedUndo;
        private static readonly Queue<float> PressureWindow = new Queue<float>();
        private static readonly Queue<float> RawPressureTail =
            new Queue<float>();
        private static readonly Dictionary<DrawableElement, int> PolygonGroups =
            new Dictionary<DrawableElement, int>();
        private static readonly Dictionary<int, List<DrawableElement>>
            GroupPolygons =
                new Dictionary<int, List<DrawableElement>>();

        private static DrawModule _activeModule;
        private static DrawableSurface _activeSurface;
        private static DrawModule _sessionModule;
        private static DrawableLine _previewLine;
        private static PressurePreview _preview;
        private static LinePressure _suspendedNativePressure;
        private static int _activeBrush;
        private static int _activeGroupId;
        private static int _nextGroupId;
        private static float _lastPreviewFactor = 1f;
        private static Vector2 _lastPressurePoint;
        private static bool _hasLastPressurePoint;
        private static bool _startPreviewStabilized;
        private static bool _isNativePenStroke;
        private static bool _optimizeStart = true;
        private static bool _optimizeEnd = true;
        private static bool _ignoreSingleClick;

        public static bool BindingsReady() => LineInProgressField != null && CreatedDrawablesField != null &&
            ShapeFinishedField != null && DrawingToolHubField != null && LastInputModeField != null &&
            NativeFinish != null && NativeAppendFinishingPoint != null &&
            ShapeInProgressField != null && SetSelectedLayer != null &&
            NativeColor != null && NativeBackgroundColor != null && NativeLastPosition != null &&
            SyncCurrentLines != null && SyncSavedMatch != null;

        public static bool BeginStroke(
            DrawModule drawModule,
            int brush,
            bool optimizeStart,
            bool optimizeEnd,
            bool fillEndGap,
            bool ignoreSingleClick)
        {
            if (drawModule == null || _finishingFallback)
                return false;
            if (_sessionModule != null &&
                !ReferenceEquals(_sessionModule, drawModule))
            {
                ResetSession();
            }
            else
            {
                ResetStrokeState();
            }

            var line = LineInProgressField.GetValue(drawModule) as DrawableLine;
            var surface = drawModule.DrawSurface;
            var tool = drawModule.ActiveDrawTool;
            bool freehand = tool == DrawModule.DrawTool.Brush;
            if (line == null || line.PolylineRenderer == null || surface == null ||
                drawModule.IsPixelArt || StraightLineBridge.OwnsStroke(line) ||
                !(freehand || tool == DrawModule.DrawTool.TipEx))
                return false;

            var preview = new PressurePreview(line,
                ResolveJoinStyle(line.PolylineRenderer.Joins),
                optimizeStart, optimizeEnd, fillEndGap);
            Pending.Resume();
            _sessionModule = drawModule;
            _activeModule = drawModule;
            _activeSurface = surface;
            _activeBrush = Mathf.Clamp(brush, 1, 99);
            _optimizeStart = optimizeStart;
            _optimizeEnd = optimizeEnd;
            _ignoreSingleClick = ignoreSingleClick;
            _activeGroupId = ++_nextGroupId;
            _previewLine = line;
            _preview = preview;
            _isNativePenStroke = PressureGeometry.IsPenInputMode(LastInputModeField.GetValue(null));
            var nativePressure = line.GetComponent<LinePressure>();
            if (nativePressure != null && nativePressure.enabled)
            {
                _suspendedNativePressure = nativePressure;
                nativePressure.enabled = false;
            }
            return true;
        }

        public static bool IsActive(DrawModule module) => OwnsPreview(module) && !_preview.UsesNativeSamples;

        private static bool OwnsPreview(DrawModule module) => !_finishingFallback && _preview != null && module != null &&
                                                              ReferenceEquals(_activeModule, module) && _previewLine != null
                                                              && ReferenceEquals(_activeSurface, module.DrawSurface) &&
                                                              ReferenceEquals(_previewLine,
                                                                              LineInProgressField.GetValue(module));

        internal static void BeginVirtualPreview(DrawModule module, DrawableLine line, float opacity,
                                                 Func<PressurePolygon, List<PressurePolygon>> clip)
        {
            if (module == null || line == null || line.PolylineRenderer == null)
                return;
            if ((clip == null || StraightLineBridge.OwnsStroke(line)) &&
                (line.PolylineRenderer.Closed || line.PolylineRenderer.Geometry != PolylineGeometry.Flat2D ||
                 line.PolylineRenderer.ThicknessSpace != ThicknessSpace.Meters || line.PolylineRenderer.ScaleMode != ScaleMode.Uniform))
                return;
            if (!OwnsPreview(module) || !ReferenceEquals(_previewLine, line))
            {
                if (_sessionModule != null && !ReferenceEquals(_sessionModule, module))
                    ResetSession();
                else
                    ResetStrokeState();
                Pending.Resume();
                _sessionModule = _activeModule = module;
                _activeSurface = module.DrawSurface;
                _activeBrush = line.BrushSize;
                _activeGroupId = ++_nextGroupId;
                _optimizeStart = _optimizeEnd = _ignoreSingleClick = false;
                _previewLine = line;
                _preview = new PressurePreview(line, ResolveJoinStyle(line.PolylineRenderer.Joins), false, false, false,
                                               nativeStroke: true);
            }
            _preview.ConfigureLive(opacity, clip);
        }

        internal static void InvalidatePreview(DrawableLine line, int first)
        {
            if (ReferenceEquals(line, _previewLine)) _preview?.Invalidate(first);
        }

        public static float AddSample(
            DrawModule drawModule, Vector2 point, float pressure, int brush)
        {
            if (!IsActive(drawModule))
                return -1f;

            _activeBrush = Mathf.Clamp(brush, 1, 99);
            float distance = Mathf.Lerp(
                0.01f, 0.07f,
                Mathf.Clamp01((_activeBrush - 2f) / 97f));
            bool isSpatiallyClose = _hasLastPressurePoint &&
                Vector2.Distance(_lastPressurePoint, point) < distance;
            if (!_optimizeEnd && isSpatiallyClose)
                return _lastPreviewFactor;

            pressure = PressureGeometry.NormalizeInputPressure(
                pressure, _isNativePenStroke);
            if (_optimizeEnd)
            {
                RawPressureTail.Enqueue(pressure);
                while (RawPressureTail.Count >
                       PressureGeometry.ConEndPressureHistoryLimit)
                {
                    RawPressureTail.Dequeue();
                }
            }
            float smoothed = PressureGeometry.SmoothPressure(PressureWindow, pressure);

            float resolvedFactor = PressureGeometry.ResolvePressureFactor(
                _activeBrush,
                smoothed);
            if (isSpatiallyClose)
            {
                _lastPreviewFactor = UpdatePreviewWidths(
                    resolvedFactor);
                return _lastPreviewFactor;
            }

            _lastPressurePoint = point;
            _hasLastPressurePoint = true;
            _lastPreviewFactor = resolvedFactor;
            _lastPreviewFactor = UpdatePreviewWidths(
                _lastPreviewFactor);
            return _lastPreviewFactor;
        }

        public static bool CaptureUndo(UndoSystem history, IUndo undo, bool scoped)
        {
            if (ReferenceEquals(undo, _committingCapturedUndo)) return false;
            if (undo == null || !scoped && _publishing == null) return false;
            if (_publishing != null) {
                if (!ReferenceEquals(history, _publishing.History)) return false;
                _publishing.Undo.Events.Add(undo);
            }
            else
            {
                if (history == null) return false;
                if (CapturedUndo.Count == 0) _capturedUndoHistory = history;
                if (!ReferenceEquals(history, _capturedUndoHistory)) return false;
                CapturedUndo.Add(undo);
            }
            return true;
        }

        public static int BuildStroke(DrawModule drawModule, bool addFinishingPoint)
        {
            if (_finishingFallback || (!OwnsPreview(drawModule) && _preview != null && OwnsPreview(_activeModule)))
                return (int)FinishResult.Native;
            var preview = _preview;
            var fallback = FinishResult.Native;
            bool completed = false;
            try
            {
                if (!OwnsPreview(drawModule))
                {
                    if (!CanOutlineOrdinaryStroke(drawModule, out var line))
                        return (int)fallback;
                    line.GetComponent<LinePressure>()?.Finish();
                    if (addFinishingPoint)
                    {
                        fallback = FinishResult.NativeWithoutPoint;
                        NativeAppendFinishingPoint.Invoke(drawModule, null);
                        addFinishingPoint = false;
                    }
                    if (!CanOutlineOrdinaryStroke(drawModule, out var current) ||
                        !ReferenceEquals(current, line) || IsNativeDot(line))
                        return (int)fallback;
                    if (_sessionModule != null && !ReferenceEquals(_sessionModule, drawModule))
                        ResetSession();
                    else
                        ResetStrokeState();
                    Pending.Resume();
                    _sessionModule = drawModule;
                    _activeModule = drawModule;
                    _activeSurface = drawModule.DrawSurface;
                    _activeBrush = line.BrushSize;
                    _optimizeStart = _optimizeEnd = _ignoreSingleClick = false;
                    _activeGroupId = ++_nextGroupId;
                    _previewLine = line;
                    _preview = preview = new PressurePreview(line, ResolveJoinStyle(line.PolylineRenderer.Joins),
                        false, false, false, nativeStroke: true);
                }
                if (preview.Failed)
                    return (int)fallback;

                bool nativeLive = preview.UsesNativeSamples;
                if (nativeLive)
                {
                    _previewLine.GetComponent<LinePressure>()?.Finish();
                    _activeBrush = _previewLine.BrushSize;
                    preview.Invalidate(Math.Max(0, _previewLine.PolylineRenderer.Count - 1));
                }
                if (addFinishingPoint)
                {
                    fallback = FinishResult.NativeWithoutPoint;
                    NativeAppendFinishingPoint.Invoke(drawModule, null);
                }
                if (!ReferenceEquals(preview, _preview) || !OwnsPreview(drawModule))
                    return (int)fallback;

                if (nativeLive && IsNativeDot(_previewLine))
                    return (int)fallback;
                if (_ignoreSingleClick && IsSingleClickPreview())
                {
                    RemovePreview(drawModule);
                    completed = true;
                    return (int)FinishResult.Completed;
                }
                var input = preview.Freeze(RawPressureTail, _activeBrush, ResolveCurveChordError());
                if (input == null || input.Samples.Length < 2)
                    return (int)fallback;

                EnqueueStroke(drawModule, input);
                completed = true;
                return (int)FinishResult.Completed;
            }
            catch (Exception exception)
            {
                Debug.LogError("[咕咕插件] Stroke outline conversion failed: " + exception);
                return (int)fallback;
            }
            finally
            {
                if (!completed && ReferenceEquals(preview, _preview))
                    ResetStrokeState();
            }
        }

        private static bool CanOutlineOrdinaryStroke(DrawModule module, out DrawableLine line)
        {
            line = null;
            if (module == null || _finishingFallback)
                return false;
            if (_preview != null)
            {
                if (OwnsPreview(_activeModule))
                    return false;
                ResetStrokeState();
            }
            if (module.IsPixelArt || module.ActiveDrawTool != DrawModule.DrawTool.Brush || module.DrawSurface == null)
                return false;
            line = LineInProgressField.GetValue(module) as DrawableLine;
            var renderer = line?.PolylineRenderer;
            return line != null && !line.IsMarkedAsDeleted && line.gameObject.activeInHierarchy &&
                GetCreatedDrawables(module)?.Contains(line) == true &&
                renderer != null && !renderer.Closed && renderer.Geometry == PolylineGeometry.Flat2D &&
                renderer.ThicknessSpace == ThicknessSpace.Meters &&
                renderer.ScaleMode == ScaleMode.Uniform;
        }

        private static bool IsNativeDot(DrawableLine line)
        {
            var points = line.PolylineRenderer.points;
            if (points == null || points.Count < 2) return true;
            float threshold = line.HullSizeThreshold;
            var first = points[0].point;
            var last = points[points.Count - 1].point;
            if (Mathf.Abs(last.x - first.x) + Mathf.Abs(last.y - first.y) >= threshold)
                return false;
            var centers = new List<Vector2>(points.Count);
            foreach (var point in points)
                centers.Add(new Vector2(point.point.x, point.point.y));
            var simplified = new List<Vector2>();
            LineUtility.Simplify(centers, DrawModule.LineRenderSimplify, simplified);
            if (simplified.Count == 0) return true;
            float minX = float.PositiveInfinity, minY = minX;
            float maxX = float.NegativeInfinity, maxY = maxX;
            foreach (var point in simplified)
            {
                minX = Mathf.Min(minX, point.x); minY = Mathf.Min(minY, point.y);
                maxX = Mathf.Max(maxX, point.x); maxY = Mathf.Max(maxY, point.y);
            }
            return maxX - minX + maxY - minY < threshold;
        }

        public static void CommitUndo(DrawModule drawModule)
        {
            try
            {
                NativeLastPosition.SetValue(drawModule, Vector2.zero);
                if (_enqueued != null) {
                    var pending = _enqueued;
                    _enqueued = null;
                    drawModule.UndoSystem.AddEvent(pending.Undo);
                    (DrawingToolHubField.GetValue(drawModule) as DrawingToolHub)?.SetUndoButtons();
                }
                else if (!CommitCapturedUndo(drawModule))
                    throw new InvalidOperationException("Captured stroke undo remains pending.");
            }
            finally
            {
                ResetStrokeState();
            }
        }

        public static void CancelStroke()
        {
            ResetStrokeState();
        }

        public static void FinishEnhancedStroke()
        {
            if (!Pending.IsStopping && IsActive(_activeModule))
                NativeFinish.Invoke(_activeModule, new object[] { false });
        }

        public static void ResetSession()
        {
            StopPending();
            ResetStrokeState();
            PolygonGroups.Clear();
            GroupPolygons.Clear();
            _nextGroupId = 0;
            _sessionModule = null;
        }

        public static int DeletePressureGroup(
            DrawModule drawModule, DrawableElement drawable)
        {
            if (drawModule == null || drawable == null)
                return (int)EraseResult.NotGrouped;
            if (_sessionModule != null &&
                !ReferenceEquals(_sessionModule, drawModule))
            {
                return (int)EraseResult.NotGrouped;
            }

            int groupId;
            List<DrawableElement> polygons;
            if (!PolygonGroups.TryGetValue(drawable, out groupId) ||
                !GroupPolygons.TryGetValue(groupId, out polygons))
            {
                return (int)EraseResult.NotGrouped;
            }

            try
            {
                var snapshot = new List<DrawableElement>(polygons);
                foreach (DrawableElement polygon in snapshot)
                {
                    if (polygon == null || polygon.IsMarkedAsDeleted)
                        continue;
                    drawModule.TrackLineDeleteAndForward(polygon);
                }
                return (int)EraseResult.Completed;
            }
            catch (Exception exception)
            {
                Debug.LogError("[咕咕插件] Group erasure stopped after native deletion: " + exception);
                return (int)EraseResult.Failed;
            }
        }

        internal static void StoreGroupedUndo(UndoSystem history, MultiUndo undo)
        {
            var previous = _committingCapturedUndo;
            _committingCapturedUndo = undo;
            try { history.AddEvent(undo); }
            finally { _committingCapturedUndo = previous; }
        }

        public static bool CommitCapturedUndo(DrawModule drawModule)
        {
            if (CapturedUndo.Count == 0) return drawModule != null;
            var history = _capturedUndoHistory;
            var item = (History: history, Undo: new MultiUndo(CapturedUndo));
            RetainedCapturedUndo.Add(item);
            CapturedUndo.Clear();
            _capturedUndoHistory = null;
            try
            {
                if (drawModule == null || !ReferenceEquals(drawModule.UndoSystem, history))
                    throw new InvalidOperationException("Captured undo history owner changed before commit.");
                StoreGroupedUndo(history, item.Undo);
                RetainedCapturedUndo.Remove(item);
                (DrawingToolHubField?.GetValue(drawModule) as DrawingToolHub)?.SetUndoButtons();
                return true;
            }
            catch (Exception exception)
            {
                Debug.LogError("[咕咕插件] Captured undo commit failed; native history owner retained: " + exception);
                return false;
            }
        }

        private static DrawableElement CreatePolygon(
            PendingStroke pending, PressurePolygon polygon)
        {
            DrawModule drawModule = pending.Module;
            DrawableShape shape =
                UnityEngine.Object.Instantiate(
                    DrawHelpers.Instance.FilledShape);
            pending.Candidate = shape;
            shape.Init(
                pending.Brush, pending.Color, pending.SortingOrder,
                pending.SortingLayer, pending.Owner,
                drawModule);
            shape.Layer = pending.Layer;
            shape.transform.SetParent(pending.Parent, false);
            shape.transform.localPosition = pending.Position;
            shape.transform.localRotation = pending.Rotation;
            shape.transform.localScale = pending.Scale;

            pending.Contours?.CopyAppearance(shape.Polygon);
            PressurePolygonMesh.Prepare(shape.Polygon, polygon);
            shape.SetColliderPoints(polygon.Points.ToArray());
            if (ShapeFinishedField != null)
                ShapeFinishedField.SetValue(shape.ShapeCreator, true);
            shape.ShapeCreator.enabled = false;

            ObservableCollection<DrawableElement> collection =
                GetCreatedDrawables(drawModule);
            pending.NativeMutationStarted = true;
            collection?.Add(shape);
            drawModule.OnFinishDrawingCurrent(shape);
            PublishEndingSync(pending, shape);
            return shape;
        }

        private static bool IsSingleClickPreview()
        {
            Polyline polyline = _previewLine == null
                ? null
                : _previewLine.PolylineRenderer;
            if (polyline == null || polyline.points == null)
                return false;

            List<Vector2> centers = new List<Vector2>(polyline.points.Count);
            foreach (PolylinePoint point in polyline.points)
                centers.Add(new Vector2(point.point.x, point.point.y));
            return !PressureGeometry.HasStrokeMovement(centers);
        }

        internal static PressureJoinStyle ResolveJoinStyle(
            PolylineJoins joins)
        {
            switch (joins)
            {
                case PolylineJoins.Miter:
                    return PressureJoinStyle.Miter;
                case PolylineJoins.Round:
                    return PressureJoinStyle.Round;
                case PolylineJoins.Bevel:
                    return PressureJoinStyle.Bevel;
                case PolylineJoins.Simple:
                    return PressureJoinStyle.Simple;
                default:
                    return PressureJoinStyle.Simple;
            }
        }

        private static float ResolveCurveChordError()
        {
            Polyline polyline = _previewLine == null
                ? null
                : _previewLine.PolylineRenderer;
            Camera camera = Camera.main;
            if (polyline == null || camera == null ||
                polyline.points == null || polyline.points.Count == 0)
            {
                return PressureGeometry.ConDefaultCurveChordError;
            }

            try
            {
                Vector3 local = polyline.points[0].point;
                const float ConProbe = 0.01f;
                Transform transform = polyline.transform;
                Vector3 origin = camera.WorldToScreenPoint(
                    transform.TransformPoint(local));
                Vector3 x = camera.WorldToScreenPoint(
                    transform.TransformPoint(local + Vector3.right * ConProbe));
                Vector3 y = camera.WorldToScreenPoint(
                    transform.TransformPoint(local + Vector3.up * ConProbe));
                float pixelsPerLocal = Mathf.Max(
                    new Vector2(x.x - origin.x, x.y - origin.y).magnitude,
                    new Vector2(y.x - origin.x, y.y - origin.y).magnitude) /
                    ConProbe;
                if (float.IsNaN(pixelsPerLocal) ||
                    float.IsInfinity(pixelsPerLocal) ||
                    pixelsPerLocal <= 0.001f)
                {
                    return PressureGeometry.ConDefaultCurveChordError;
                }

                return Mathf.Clamp(
                    0.25f / pixelsPerLocal,
                    0.0001f,
                    PressureGeometry.ConDefaultCurveChordError);
            }
            catch
            {
                return PressureGeometry.ConDefaultCurveChordError;
            }
        }

        private static void RemovePreview(DrawModule drawModule)
        {
            DrawableLine current = _previewLine;
            _preview?.Dispose();
            _preview = null;
            GetCreatedDrawables(drawModule)?.Remove(current);
            LineInProgressField.SetValue(drawModule, null);
            DrawingToolHub hub = DrawingToolHubField?.GetValue(drawModule)
                as DrawingToolHub;
            hub?.SetEraseButtons(drawModule.HasOwnLines);
            current.gameObject.SetActive(false);
            UnityEngine.Object.Destroy(current.gameObject);
            _previewLine = null;
        }

        private static ObservableCollection<DrawableElement>
            GetCreatedDrawables(DrawModule drawModule)
        {
            return CreatedDrawablesField?.GetValue(drawModule)
                as ObservableCollection<DrawableElement>;
        }

        private static float UpdatePreviewWidths(
            float currentFactor)
        {
            if (_previewLine == null)
                return currentFactor;

            Polyline polyline = _previewLine.PolylineRenderer;
            if (polyline == null || polyline.points == null ||
                polyline.points.Count == 0)
            {
                return currentFactor;
            }

            float baseThickness = polyline.Thickness;
            if (float.IsNaN(baseThickness) ||
                float.IsInfinity(baseThickness) || baseThickness <= 0f)
            {
                return currentFactor;
            }

            int pointCount = polyline.points.Count;
            if (_optimizeStart && !_startPreviewStabilized)
            {
                int sampleCount = Math.Min(
                    pointCount,
                    PressureGeometry.ConStartStabilizationSampleLimit);
                int currentIndex = pointCount - 1;
                List<PressureSample> samples =
                    new List<PressureSample>(sampleCount);
                for (int index = 0; index < sampleCount; ++index)
                {
                    PolylinePoint point = polyline.points[index];
                    float factor = index == currentIndex
                        ? currentFactor
                        : point.thickness;
                    samples.Add(PressureSample.FromPreview(
                        new Vector2(point.point.x, point.point.y),
                        baseThickness,
                        factor));
                }

                List<PressureSample> stabilized =
                    PressureGeometry.StabilizeStartWidths(samples);
                float halfBaseThickness = baseThickness * 0.5f;
                for (int index = 0; index < stabilized.Count; ++index)
                {
                    float factor = Mathf.Clamp01(
                        stabilized[index].HalfWidth / halfBaseThickness);
                    if (Mathf.Abs(polyline.points[index].thickness - factor) >
                        0.000001f)
                    {
                        polyline.SetPointThickness(index, factor);
                    }
                    if (index == currentIndex)
                        currentFactor = factor;
                }
                InvalidatePreview(_previewLine, 0);

                if (pointCount >=
                    PressureGeometry.ConStartStabilizationSampleLimit)
                {
                    _startPreviewStabilized = true;
                }
            }
            InvalidatePreview(_previewLine, pointCount - 1);
            return currentFactor;
        }

        internal static void RenderPreview(PressurePreview preview)
        {
            if (_finishingFallback || !ReferenceEquals(preview, _preview))
                return;
            if (!OwnsPreview(_activeModule))
            {
                ResetStrokeState();
                return;
            }
            preview.Render(RawPressureTail, _activeBrush, ResolveCurveChordError());
        }

        private static void ResetStrokeState()
        {
            if (_suspendedNativePressure != null && _activeModule != null && _previewLine != null &&
                !StraightLineBridge.OwnsStroke(_previewLine) &&
                ReferenceEquals(_previewLine, LineInProgressField.GetValue(_activeModule)))
                _suspendedNativePressure.enabled = true;
            _suspendedNativePressure = null;
            _preview?.Dispose();
            _preview = null;
            _activeModule = null;
            _activeSurface = null;
            _previewLine = null;
            _activeBrush = 10;
            _activeGroupId = 0;
            _lastPreviewFactor = 1f;
            _lastPressurePoint = Vector2.zero;
            _hasLastPressurePoint = false;
            _startPreviewStabilized = false;
            _isNativePenStroke = false;
            if (CapturedUndo.Count > 0)
                RetainedCapturedUndo.Add((_capturedUndoHistory, new MultiUndo(CapturedUndo)));
            CapturedUndo.Clear();
            _capturedUndoHistory = null;
            PressureWindow.Clear();
            RawPressureTail.Clear();
        }

    }

    internal enum PressureJoinStyle
    {
        Miter,
        Bevel,
        Round,
        Simple
    }

    internal readonly struct PressureSample
    {
        public PressureSample(Vector2 point, float halfWidth)
        {
            Point = point;
            HalfWidth = halfWidth;
        }

        public static PressureSample FromPreview(
            Vector2 point,
            float globalThickness,
            float pointThickness)
        {
            return new PressureSample(
                point,
                Mathf.Max(0f, globalThickness) *
                Mathf.Max(0f, pointThickness) * 0.5f);
        }

        public Vector2 Point { get; }
        public float HalfWidth { get; }
    }


    internal sealed class PressurePolygon
    {
        public int StartSampleIndex;
        public int EndSampleIndex;
        public List<Vector2> Points;
        public Vector3[] Vertices;
        public int[] Triangles;
    }

    internal static class PressureGeometry
    {
        private const float ConEpsilon = 0.000001f;
        private const float ConShapesConvexMargin = 0.001f;
        private const float ConShapesContainmentMargin = 0.0001f;
        private const float ConShapesCleanupTolerance = 0.0001f;
        private const float ConMiterLimit = 4f;
        private const float ConSeamHalfWidth = 0.0015f;
        internal const float ConDefaultCurveChordError = 0.000625f;
        private const int ConMinimumCircleSegments = 12;
        private const int ConMaximumCircleSegments = 64;
        internal const int ConStartStabilizationSampleLimit = 12;
        private const int ConStartStabilizationMinimumSamples = 4;
        private const float ConStartStabilizationActivationRatio = 0.35f;
        private const float ConStartStabilizationTargetRatio = 0.45f;
        private const float ConPenContactPressure = 0.05f;
        private const float ConEndPredictionPressureFloor = 0.20f;
        internal const int ConEndTaperMinimumSamples = 6;
        private const int ConEndTaperSampleLimit = 5;
        internal const int ConEndPressureHistoryLimit = 8;
        internal const int ConWindowStep = 63;
        private const int ConMaximumDecompositionDepth = 12;
        internal const int ConMaximumPolygonPoints = 256;
        private const double ConCoordinateScale = 1000000.0;

        internal static bool HasStrokeMovement(
            IReadOnlyList<Vector2> points)
        {
            if (points == null || points.Count < 2)
                return false;

            Vector2 start = points[0];
            for (int index = 1; index < points.Count; index++)
            {
                if ((points[index] - start).sqrMagnitude >
                    0.0000000001f)
                {
                    return true;
                }
            }
            return false;
        }

        private readonly struct EdgeFrame
        {
            public EdgeFrame(
                Vector2 startLeft,
                Vector2 endLeft,
                Vector2 startRight,
                Vector2 endRight,
                Vector2 normal)
            {
                StartLeft = startLeft;
                EndLeft = endLeft;
                StartRight = startRight;
                EndRight = endRight;
                Normal = normal;
            }

            public Vector2 StartLeft { get; }
            public Vector2 EndLeft { get; }
            public Vector2 StartRight { get; }
            public Vector2 EndRight { get; }
            public Vector2 Normal { get; }
            public bool Valid => Normal.x != 0f || Normal.y != 0f;
        }

        private enum ShapesEarState
        {
            Unknown,
            Reflex,
            Convex
        }

        private sealed class ShapesEarPoint
        {
            public int Index;
            public Vector2 Point;
            public ShapesEarPoint Previous;
            public ShapesEarPoint Next;
            public ShapesEarState State;
        }

        public static List<PressureSample> StabilizeStartWidths(
            IReadOnlyList<PressureSample> source)
        {
            List<PressureSample> result = source == null
                ? new List<PressureSample>()
                : new List<PressureSample>(source);
            if (source == null ||
                source.Count < ConStartStabilizationMinimumSamples)
            {
                return result;
            }

            int sampleCount = Math.Min(
                source.Count,
                ConStartStabilizationSampleLimit);
            List<float> sortedWidths = new List<float>(sampleCount);
            for (int index = 0; index < sampleCount; ++index)
                sortedWidths.Add(Mathf.Max(0f, source[index].HalfWidth));
            sortedWidths.Sort();

            int referenceIndex = Mathf.Clamp(
                Mathf.CeilToInt(sampleCount * 0.75f) - 1,
                0,
                sortedWidths.Count - 1);
            float referenceWidth = sortedWidths[referenceIndex];
            float initialWidth = Mathf.Max(0f, source[0].HalfWidth);
            if (referenceWidth <= ConEpsilon ||
                initialWidth >=
                    referenceWidth * ConStartStabilizationActivationRatio)
            {
                return result;
            }

            float targetWidth =
                referenceWidth * ConStartStabilizationTargetRatio;
            int anchorIndex = sampleCount - 1;
            for (int index = 1; index < sampleCount; ++index)
            {
                if (source[index].HalfWidth >= referenceWidth)
                {
                    anchorIndex = index;
                    break;
                }
            }

            float totalDistance = 0f;
            for (int index = 1; index <= anchorIndex; ++index)
            {
                totalDistance += Vector2.Distance(
                    source[index - 1].Point,
                    source[index].Point);
            }

            float traversed = 0f;
            for (int index = 0; index <= anchorIndex; ++index)
            {
                if (index > 0)
                {
                    traversed += Vector2.Distance(
                        source[index - 1].Point,
                        source[index].Point);
                }
                float progress = totalDistance > ConEpsilon
                    ? Mathf.Clamp01(traversed / totalDistance)
                    : index / (float)Math.Max(1, anchorIndex);
                progress = progress * progress * (3f - 2f * progress);
                float widthFloor = Mathf.Lerp(
                    targetWidth,
                    referenceWidth,
                    progress);
                result[index] = new PressureSample(
                    source[index].Point,
                    Mathf.Max(source[index].HalfWidth, widthFloor));
            }
            return result;
        }

        internal static bool IsPenInputMode(object inputMode)
        {
            return inputMode != null && string.Equals(
                inputMode.ToString(), "Pen", StringComparison.Ordinal);
        }

        internal static float NormalizeInputPressure(float pressure, bool isPenInput)
        {
            if (float.IsNaN(pressure) || float.IsInfinity(pressure))
                return isPenInput ? 0f : 1f;
            if (!isPenInput && pressure <= 0f)
                return 1f;
            return Mathf.Clamp(pressure, isPenInput ? 0f : 0.001f, 1f);
        }

        internal static float SmoothPressure(Queue<float> window, float pressure)
        {
            window.Enqueue(pressure);
            while (window.Count > 5)
                window.Dequeue();
            float smoothed = 0f;
            foreach (float value in window)
                smoothed += value;
            return smoothed / window.Count;
        }

        public static float ResolvePressureFactor(
            int brush,
            float pressure)
        {
            int clampedBrush = Mathf.Clamp(brush, 1, 99);
            float normalized = pressure < 0.15f
                ? 0f
                : Mathf.Clamp01((pressure - 0.15f) / 0.85f);
            float minimum = 1f;
            if (clampedBrush > 50)
                minimum = 10f;
            else if (clampedBrush > 41)
                minimum = clampedBrush - 40f;
            return Mathf.Lerp(minimum, clampedBrush, normalized) /
                   clampedBrush;
        }

        public static List<PressureSample> PredictEndWidths(
            IReadOnlyList<PressureSample> source,
            IReadOnlyList<float> rawPressureTail,
            float releasePressure,
            float baseThickness,
            int brush)
        {
            List<PressureSample> result = source == null
                ? new List<PressureSample>()
                : new List<PressureSample>(source);
            if (source == null ||
                source.Count < ConEndTaperMinimumSamples ||
                !TryPredictEndPressure(
                    rawPressureTail,
                    releasePressure,
                    out float predictedPressure) ||
                float.IsNaN(baseThickness) ||
                float.IsInfinity(baseThickness) ||
                baseThickness <= ConEpsilon)
            {
                return result;
            }

            float targetWidth = baseThickness * 0.5f *
                ResolvePressureFactor(brush, predictedPressure);
            float currentWidth = Mathf.Max(
                0f,
                source[source.Count - 1].HalfWidth);
            if (targetWidth >= currentWidth - ConEpsilon)
                return result;

            int startIndex = Math.Max(
                0,
                source.Count - ConEndTaperSampleLimit);
            float totalDistance = 0f;
            for (int index = startIndex + 1;
                 index < source.Count;
                 ++index)
            {
                totalDistance += Vector2.Distance(
                    source[index - 1].Point,
                    source[index].Point);
            }

            float anchorWidth = Mathf.Max(
                0f,
                source[startIndex].HalfWidth);
            float traversed = 0f;
            for (int index = startIndex + 1;
                 index < source.Count;
                 ++index)
            {
                traversed += Vector2.Distance(
                    source[index - 1].Point,
                    source[index].Point);
                float progress = totalDistance > ConEpsilon
                    ? Mathf.Clamp01(traversed / totalDistance)
                    : (index - startIndex) /
                      (float)(source.Count - 1 - startIndex);
                progress = progress * progress * (3f - 2f * progress);
                float predictedWidth = Mathf.Lerp(
                    anchorWidth,
                    targetWidth,
                    progress);
                float width = Mathf.Min(
                    Mathf.Max(0f, source[index].HalfWidth),
                    predictedWidth);
                width = Mathf.Min(
                    width,
                    result[index - 1].HalfWidth);
                result[index] = new PressureSample(
                    source[index].Point,
                    width);
            }
            return result;
        }

        internal static bool TryPredictEndPressure(
            IReadOnlyList<float> rawPressureTail,
            float releasePressure,
            out float predictedPressure)
        {
            predictedPressure = 0f;
            if (float.IsNaN(releasePressure) ||
                float.IsInfinity(releasePressure) ||
                releasePressure > ConPenContactPressure ||
                rawPressureTail == null || rawPressureTail.Count < 3)
            {
                return false;
            }

            int startIndex = Math.Max(
                0,
                rawPressureTail.Count - ConEndPressureHistoryLimit);
            List<float> pressures = new List<float>(
                rawPressureTail.Count - startIndex);
            for (int index = startIndex;
                 index < rawPressureTail.Count;
                 ++index)
            {
                float value = rawPressureTail[index];
                if (float.IsNaN(value) || float.IsInfinity(value))
                    return false;
                pressures.Add(Mathf.Clamp01(value));
            }

            int referenceIndex = 0;
            float reference = pressures[0];
            for (int index = 1; index < pressures.Count; ++index)
            {
                if (pressures[index] > reference)
                {
                    reference = pressures[index];
                    referenceIndex = index;
                }
            }
            if (referenceIndex >= pressures.Count - 1)
                return false;

            float latest = pressures[pressures.Count - 1];
            float netDrop = reference - latest;
            float requiredDrop = Mathf.Max(0.04f, reference * 0.08f);
            if (netDrop < requiredDrop)
                return false;

            float falling = 0f;
            float rising = 0f;
            int fallingSteps = 0;
            for (int index = referenceIndex + 1;
                 index < pressures.Count;
                 ++index)
            {
                float delta = pressures[index - 1] - pressures[index];
                if (delta > 0.005f)
                {
                    falling += delta;
                    ++fallingSteps;
                }
                else if (delta < -0.005f)
                {
                    rising -= delta;
                }
            }

            int trendSteps = pressures.Count - 1 - referenceIndex;
            bool isConsistentDecline =
                fallingSteps >= 2 && falling > rising * 1.35f;
            bool isDecisiveDecline =
                fallingSteps >= 1 &&
                netDrop >= Mathf.Max(0.12f, reference * 0.25f);
            if (!isConsistentDecline && !isDecisiveDecline)
                return false;

            float averageFalling = falling / Math.Max(1, fallingSteps);
            float netSlope = netDrop / Math.Max(1, trendSteps);
            float forecastDrop = Mathf.Clamp(
                Mathf.Max(netSlope, averageFalling * 0.75f) * 1.25f,
                0.025f,
                0.18f);
            predictedPressure = Mathf.Max(
                ConEndPredictionPressureFloor,
                latest - forecastDrop);
            return true;
        }

        public static List<PressurePolygon> CreatePolygons(
            IReadOnlyList<PressureSample> samples,
            PressureJoinStyle joinStyle,
            float curveChordError = ConDefaultCurveChordError,
            bool optimizeStart = true,
            bool optimizeEnd = true,
            bool fillEndGap = true,
            CancellationToken cancellation = default)
        {
            List<PressurePolygon> result = new List<PressurePolygon>();
            if (samples == null || samples.Count < 2)
                return result;
            if (float.IsNaN(curveChordError) ||
                float.IsInfinity(curveChordError) || curveChordError <= 0f)
            {
                curveChordError = ConDefaultCurveChordError;
            }

            for (int start = 0; start < samples.Count - 1; start += ConWindowStep)
            {
                cancellation.ThrowIfCancellationRequested();
                var window = CreateWindow(samples, start, joinStyle, curveChordError,
                    optimizeStart, optimizeEnd, fillEndGap);
                if (window.Count == 0)
                    return new List<PressurePolygon>();
                result.AddRange(window);
            }
            cancellation.ThrowIfCancellationRequested();
            return result;
        }

        internal static List<PressurePolygon> CreateWindow(
            IReadOnlyList<PressureSample> samples, int start, PressureJoinStyle joinStyle,
            float curveChordError, bool optimizeStart, bool optimizeEnd, bool fillEndGap,
            bool nativeStroke = false)
        {
            return BuildWindow(samples, Math.Max(0, start - 1),
                Math.Min(samples.Count - 1, start + ConWindowStep), start,
                joinStyle, curveChordError, optimizeStart, optimizeEnd, fillEndGap, nativeStroke);
        }

        private static List<PressurePolygon> BuildWindow(
            IReadOnlyList<PressureSample> samples,
            int geometryStart,
            int end,
            int logicalStart,
            PressureJoinStyle joinStyle,
            float curveChordError,
            bool optimizeStart,
            bool optimizeEnd,
            bool fillEndGap,
            bool nativeStroke)
        {
            Paths64 primitives = new Paths64();
            EdgeFrame[] frames = new EdgeFrame[end - geometryStart];
            if (joinStyle == PressureJoinStyle.Simple)
            {
                AddSimpleBodies(primitives, samples, geometryStart, end, nativeStroke);
            }
            if (!nativeStroke && optimizeStart && logicalStart == 0 && geometryStart == 0)
            {
                AddRoundStartCap(
                    primitives,
                    samples,
                    geometryStart,
                    end,
                    curveChordError);
            }
            if (!nativeStroke && optimizeEnd && end == samples.Count - 1)
            {
                AddRoundEndCap(
                    primitives,
                    samples,
                    geometryStart,
                    end,
                    curveChordError,
                    fillEndGap);
            }
            for (int index = geometryStart; index < end; ++index)
            {
                EdgeFrame frame = BuildEdgeFrame(
                    samples[index], samples[index + 1], nativeStroke);
                frames[index - geometryStart] = frame;
                if (joinStyle == PressureJoinStyle.Simple)
                {
                    continue;
                }
                if (frame.Valid)
                {
                    AddPrimitive(primitives, new List<Vector2>
                    {
                        frame.StartLeft,
                        frame.EndLeft,
                        frame.EndRight,
                        frame.StartRight
                    });
                }
                else if (!nativeStroke)
                {
                    int larger = HalfWidth(samples[index]) >=
                        HalfWidth(samples[index + 1]) ? index : index + 1;
                    AddDisk(primitives, samples[larger], curveChordError);
                }
            }

            if (!nativeStroke && joinStyle == PressureJoinStyle.Round)
            {
                for (int index = geometryStart + 1; index < end; ++index)
                {
                    EdgeFrame incoming = frames[index - geometryStart - 1];
                    EdgeFrame outgoing = frames[index - geometryStart];
                    if (IsWithinOpenCapReach(samples, index))
                    {
                        AddJoin(
                            primitives,
                            samples[index - 1],
                            samples[index],
                            samples[index + 1],
                            incoming,
                            outgoing,
                            joinStyle,
                            curveChordError);
                    }
                    else
                    {
                        AddDisk(
                            primitives,
                            samples[index],
                            curveChordError);
                    }
                }
            }
            else if (joinStyle != PressureJoinStyle.Simple)
            {
                for (int index = geometryStart + 1; index < end; ++index)
                {
                    EdgeFrame incoming = frames[index - geometryStart - 1];
                    EdgeFrame outgoing = frames[index - geometryStart];
                    AddJoin(
                        primitives,
                        samples[index - 1],
                        samples[index],
                        samples[index + 1],
                        incoming,
                        outgoing,
                        joinStyle,
                        curveChordError,
                        nativeStroke);
                }
            }

            if (primitives.Count == 0)
                return new List<PressurePolygon>();

            Clipper64 clipper = new Clipper64();
            clipper.AddSubject(primitives);
            PolyTree64 union = new PolyTree64();
            if (!clipper.Execute(ClipType.Union, FillRule.NonZero, union))
                return new List<PressurePolygon>();

            List<PressurePolygon> result = new List<PressurePolygon>();
            for (int index = 0; index < union.Count; ++index)
            {
                if (!AppendOuter(
                    union[index], logicalStart, end, result, nativeStroke))
                {
                    return new List<PressurePolygon>();
                }
            }
            return result;
        }

        private static bool IsWithinOpenCapReach(
            IReadOnlyList<PressureSample> samples,
            int index)
        {
            float radius = HalfWidth(samples[index]);
            float fromStart = 0f;
            for (int current = 1; current <= index && fromStart < radius;
                 ++current)
            {
                fromStart += Vector2.Distance(
                    samples[current - 1].Point,
                    samples[current].Point);
            }
            if (fromStart < radius)
                return true;

            float fromEnd = 0f;
            for (int current = samples.Count - 1;
                 current > index && fromEnd < radius;
                 --current)
            {
                fromEnd += Vector2.Distance(
                    samples[current].Point,
                    samples[current - 1].Point);
            }
            return fromEnd < radius;
        }

        private static EdgeFrame BuildEdgeFrame(
            PressureSample start,
            PressureSample end,
            bool nativeStroke = false)
        {
            Vector2 delta = end.Point - start.Point;
            float distance = delta.magnitude;
            float startRadius = HalfWidth(start, nativeStroke);
            float endRadius = HalfWidth(end, nativeStroke);
            if (nativeStroke ? distance == 0 : distance <= ConEpsilon)
            {
                return default;
            }

            Vector2 direction = delta / distance;
            Vector2 perpendicular = new Vector2(-direction.y, direction.x);
            return new EdgeFrame(
                start.Point + perpendicular * startRadius,
                end.Point + perpendicular * endRadius,
                start.Point - perpendicular * startRadius,
                end.Point - perpendicular * endRadius,
                perpendicular);
        }

        private static void AddSimpleBodies(
            Paths64 primitives,
            IReadOnlyList<PressureSample> samples,
            int start,
            int end,
            bool nativeStroke = false)
        {
            Vector2[] offsets = new Vector2[end - start + 1];
            for (int index = start; index <= end; ++index)
            {
                offsets[index - start] = ResolveSimpleOffset(samples, index, nativeStroke);
            }

            for (int index = start; index < end; ++index)
            {
                Vector2 startOffset = offsets[index - start];
                Vector2 endOffset = offsets[index - start + 1];
                AddPrimitive(primitives, new List<Vector2>
                {
                    samples[index].Point + startOffset,
                    samples[index + 1].Point + endOffset,
                    samples[index + 1].Point - endOffset,
                    samples[index].Point - startOffset
                });
            }
        }

        private static Vector2 ResolveSimpleOffset(
            IReadOnlyList<PressureSample> samples,
            int index,
            bool nativeStroke = false)
        {
            Vector2 current = samples[index].Point;
            Vector2 incoming = Vector2.zero;
            Vector2 outgoing = Vector2.zero;
            if (index > 0)
                incoming = current - samples[index - 1].Point;
            if (index + 1 < samples.Count)
                outgoing = samples[index + 1].Point - current;

            float threshold = nativeStroke ? 0 : ConEpsilon * ConEpsilon;
            bool hasIncoming = incoming.sqrMagnitude > threshold;
            bool hasOutgoing = outgoing.sqrMagnitude > threshold;
            Vector2 normal;
            if (hasIncoming && hasOutgoing)
            {
                Vector2 incomingNormal =
                    Perpendicular(incoming.normalized);
                Vector2 outgoingNormal =
                    Perpendicular(outgoing.normalized);
                normal = incomingNormal + outgoingNormal;
                if (normal.sqrMagnitude <= threshold)
                    normal = outgoingNormal;
                else
                    normal.Normalize();
            }
            else if (hasOutgoing)
            {
                normal = Perpendicular(outgoing.normalized);
            }
            else if (hasIncoming)
            {
                normal = Perpendicular(incoming.normalized);
            }
            else
            {
                normal = Vector2.up;
            }

            return normal * HalfWidth(samples[index], nativeStroke);
        }

        private static void AddJoin(
            Paths64 primitives,
            PressureSample previous,
            PressureSample sample,
            PressureSample next,
            EdgeFrame incoming,
            EdgeFrame outgoing,
            PressureJoinStyle joinStyle,
            float curveChordError,
            bool nativeStroke = false)
        {
            if (!incoming.Valid || !outgoing.Valid)
                return;

            Vector2 incomingDirection = sample.Point - previous.Point;
            Vector2 outgoingDirection = next.Point - sample.Point;
            float turn = Cross(incomingDirection, outgoingDirection);
            if (nativeStroke ? turn == 0 : Math.Abs(turn) <= ConEpsilon)
            {
                if (joinStyle == PressureJoinStyle.Round &&
                    Vector2.Dot(incomingDirection, outgoingDirection) < 0f)
                {
                    AddDisk(primitives, sample, curveChordError, nativeStroke);
                }
                return;
            }

            Vector2 first = turn > 0f
                ? incoming.EndRight
                : incoming.EndLeft;
            Vector2 second = turn > 0f
                ? outgoing.StartRight
                : outgoing.StartLeft;
            AddJoinSide(
                primitives,
                sample.Point,
                HalfWidth(sample, nativeStroke),
                first,
                second,
                joinStyle,
                curveChordError,
                nativeStroke);
        }


        private static void AddJoinSide(
            Paths64 primitives,
            Vector2 center,
            float radius,
            Vector2 incoming,
            Vector2 outgoing,
            PressureJoinStyle joinStyle,
            float curveChordError,
            bool nativeStroke = false)
        {
            if ((incoming - outgoing).sqrMagnitude <= (nativeStroke ? 0 : ConEpsilon * ConEpsilon))
                return;

            if (joinStyle == PressureJoinStyle.Round)
            {
                AddRoundJoin(
                    primitives,
                    center,
                    radius,
                    incoming,
                    outgoing,
                    curveChordError);
                return;
            }

            if (joinStyle == PressureJoinStyle.Miter &&
                TryLineIntersection(
                    incoming,
                    Perpendicular(incoming - center),
                    outgoing,
                    Perpendicular(outgoing - center),
                    out Vector2 miter,
                    nativeStroke) &&
                (miter - center).magnitude <= radius * ConMiterLimit)
            {
                AddPrimitive(primitives, new List<Vector2>
                {
                    center,
                    incoming,
                    miter,
                    outgoing
                });
                return;
            }

            AddPrimitive(primitives, new List<Vector2>
            {
                center,
                incoming,
                outgoing
            });
        }

        private static void AddRoundJoin(
            Paths64 primitives,
            Vector2 center,
            float radius,
            Vector2 incoming,
            Vector2 outgoing,
            float curveChordError)
        {
            Vector2 first = incoming - center;
            Vector2 second = outgoing - center;
            if (first.sqrMagnitude <= ConEpsilon * ConEpsilon ||
                second.sqrMagnitude <= ConEpsilon * ConEpsilon)
            {
                return;
            }

            float angle = Mathf.Atan2(
                Cross(first, second),
                Vector2.Dot(first, second));
            if (Math.Abs(angle) <= ConEpsilon)
                return;

            int segments = ResolveArcSegments(
                radius,
                Math.Abs(angle),
                curveChordError);
            float startAngle = Mathf.Atan2(first.y, first.x);
            List<Vector2> points = new List<Vector2>(segments + 2)
            {
                center,
                incoming
            };
            for (int index = 1; index < segments; ++index)
            {
                float current = startAngle + angle * index / segments;
                points.Add(center + new Vector2(
                    Mathf.Cos(current),
                    Mathf.Sin(current)) * radius);
            }
            points.Add(outgoing);
            AddPrimitive(primitives, points);
        }

        private static bool TryLineIntersection(
            Vector2 firstPoint,
            Vector2 firstDirection,
            Vector2 secondPoint,
            Vector2 secondDirection,
            out Vector2 intersection,
            bool nativeStroke = false)
        {
            float determinant = Cross(firstDirection, secondDirection);
            if (nativeStroke ? determinant == 0 : Math.Abs(determinant) <= ConEpsilon)
            {
                intersection = default;
                return false;
            }

            float distance = Cross(
                secondPoint - firstPoint, secondDirection) / determinant;
            intersection = firstPoint + firstDirection * distance;
            return IsFinite(intersection);
        }

        private static void AddDisk(
            Paths64 primitives,
            PressureSample sample,
            float chordError,
            bool nativeStroke = false)
        {
            float radius = HalfWidth(sample, nativeStroke);
            int segments = ResolveArcSegments(
                radius,
                Mathf.PI * 2f,
                chordError);
            List<Vector2> points = new List<Vector2>(segments);
            for (int index = 0; index < segments; ++index)
            {
                float angle = Mathf.PI * 2f * index / segments;
                points.Add(sample.Point + new Vector2(
                    Mathf.Cos(angle), Mathf.Sin(angle)) * radius);
            }
            AddPrimitive(primitives, points);
        }

        private static void AddRoundStartCap(
            Paths64 primitives,
            IReadOnlyList<PressureSample> samples,
            int start,
            int end,
            float chordError)
        {
            if (!TryResolveStartCapFrame(
                    samples,
                    start,
                    end,
                    out Vector2 direction,
                    out float radius))
            {
                return;
            }

            Vector2 perpendicular = Perpendicular(direction);
            float overlap = ResolveCapSeamOverlap(radius);
            Vector2 center = samples[start].Point + direction * overlap;
            float capRadius = radius + overlap;
            int segments = ResolveArcSegments(
                capRadius,
                Mathf.PI,
                chordError);
            List<Vector2> points = new List<Vector2>(segments + 1);
            for (int index = 0; index <= segments; ++index)
            {
                float angle = Mathf.PI * 0.5f +
                    Mathf.PI * index / segments;
                points.Add(center +
                    direction * (Mathf.Cos(angle) * capRadius) +
                    perpendicular * (Mathf.Sin(angle) * capRadius));
            }
            AddPrimitive(primitives, points);
        }

        internal static bool TryResolveStartCapFrame(
            IReadOnlyList<PressureSample> samples,
            int start,
            int end,
            out Vector2 direction,
            out float radius)
        {
            direction = Vector2.zero;
            radius = 0f;
            if (samples == null || start < 0 || end >= samples.Count ||
                start >= end)
            {
                return false;
            }

            int next = start + 1;
            while (next <= end &&
                   (samples[next].Point - samples[start].Point).sqrMagnitude <=
                       ConEpsilon * ConEpsilon)
            {
                ++next;
            }
            if (next > end)
                return false;

            return TryResolveDirectedCapFrame(
                samples[start].Point,
                samples[next].Point,
                samples[start].HalfWidth,
                out direction,
                out radius);
        }

        private static void AddRoundEndCap(
            Paths64 primitives,
            IReadOnlyList<PressureSample> samples,
            int start,
            int end,
            float chordError,
            bool fillEndGap)
        {
            if (!TryResolveEndCapFrame(
                    samples,
                    start,
                    end,
                    out Vector2 direction,
                    out float radius))
            {
                return;
            }

            Vector2 perpendicular = Perpendicular(direction);
            float overlap = fillEndGap
                ? ResolveCapSeamOverlap(radius)
                : 0f;
            Vector2 center = samples[end].Point - direction * overlap;
            float capRadius = radius + overlap;
            int segments = ResolveArcSegments(
                capRadius,
                Mathf.PI,
                chordError);
            List<Vector2> points = new List<Vector2>(segments + 1);
            for (int index = 0; index <= segments; ++index)
            {
                float angle = -Mathf.PI * 0.5f +
                    Mathf.PI * index / segments;
                points.Add(center +
                    direction * (Mathf.Cos(angle) * capRadius) +
                    perpendicular * (Mathf.Sin(angle) * capRadius));
            }
            AddPrimitive(primitives, points);
        }

        private static float ResolveCapSeamOverlap(float radius)
        {
            return Mathf.Min(
                ConSeamHalfWidth,
                Mathf.Max(0f, radius) * 0.25f);
        }

        internal static bool TryResolveEndCapFrame(
            IReadOnlyList<PressureSample> samples,
            int start,
            int end,
            out Vector2 direction,
            out float radius)
        {
            direction = Vector2.zero;
            radius = 0f;
            if (samples == null || start < 0 || end >= samples.Count ||
                start >= end)
            {
                return false;
            }

            int previous = end - 1;
            while (previous >= start &&
                   (samples[end].Point - samples[previous].Point)
                       .sqrMagnitude <= ConEpsilon * ConEpsilon)
            {
                --previous;
            }
            if (previous < start)
                return false;

            return TryResolveDirectedCapFrame(
                samples[previous].Point,
                samples[end].Point,
                samples[end].HalfWidth,
                out direction,
                out radius);
        }

        internal static bool TryResolveDirectedCapFrame(
            Vector2 previous,
            Vector2 current,
            float halfWidth,
            out Vector2 direction,
            out float radius)
        {
            direction = Vector2.zero;
            radius = 0f;
            Vector2 delta = current - previous;
            if (delta.sqrMagnitude <= ConEpsilon * ConEpsilon ||
                float.IsNaN(halfWidth) || float.IsInfinity(halfWidth))
            {
                return false;
            }

            direction = delta.normalized;
            radius = Mathf.Max(0.0005f, halfWidth);
            return true;
        }

        private static int ResolveArcSegments(
            float radius,
            float angle,
            float chordError)
        {
            float fraction = Mathf.Clamp01(angle / (Mathf.PI * 2f));
            int minimum = Math.Max(
                1,
                Mathf.CeilToInt(ConMinimumCircleSegments * fraction));
            int maximum = Math.Max(
                minimum,
                Mathf.CeilToInt(ConMaximumCircleSegments * fraction));
            if (radius <= chordError)
                return minimum;

            float cosine = Mathf.Clamp(
                1f - chordError / radius, -1f, 1f);
            float step = 2f * Mathf.Acos(cosine);
            int segments = step <= ConEpsilon ? ConMaximumCircleSegments :
                Mathf.CeilToInt(angle / step);
            return Mathf.Clamp(segments, minimum, maximum);
        }

        private static void AddPrimitive(
            Paths64 primitives,
            IReadOnlyList<Vector2> points)
        {
            Path64 path = ToPath64(points);
            path = Clipper.TrimCollinear(path);
            if (path.Count < 3 || Math.Abs(Clipper.Area(path)) < 1.0)
                return;
            if (!Clipper.IsPositive(path))
                path.Reverse();
            primitives.Add(path);
        }

        private static bool AppendOuter(
            PolyPath64 outer,
            int startSampleIndex,
            int endSampleIndex,
            List<PressurePolygon> output,
            bool nativeStroke = false)
        {
            if (outer.Polygon == null || outer.IsHole)
                return false;

            Path64 contour = NormalizePath(outer.Polygon);
            Paths64 region = new Paths64 { contour };
            for (int index = 0; index < outer.Count; ++index)
            {
                PolyPath64 hole = outer[index];
                if (hole.Polygon != null && hole.IsHole)
                    region.Add(NormalizePath(hole.Polygon, false));
            }
            if (!AppendRegion(
                region,
                startSampleIndex,
                endSampleIndex,
                0,
                output,
                nativeStroke))
            {
                return false;
            }

            for (int holeIndex = 0; holeIndex < outer.Count; ++holeIndex)
            {
                PolyPath64 hole = outer[holeIndex];
                for (int islandIndex = 0;
                    islandIndex < hole.Count;
                    ++islandIndex)
                {
                    if (!AppendOuter(
                        hole[islandIndex],
                        startSampleIndex,
                        endSampleIndex,
                        output,
                        nativeStroke))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        private static bool AppendRegion(
            Paths64 region,
            int startSampleIndex,
            int endSampleIndex,
            int depth,
            List<PressurePolygon> output,
            bool nativeStroke = false)
        {
            PolyTree64 tree = new PolyTree64();
            Clipper64 clipper = new Clipper64();
            clipper.AddSubject(region);
            if (!clipper.Execute(ClipType.Union, FillRule.NonZero, tree))
            {
                return false;
            }
            if (tree.Count == 0)
                return true;

            for (int outerIndex = 0; outerIndex < tree.Count; ++outerIndex)
            {
                PolyPath64 outer = tree[outerIndex];
                if (outer.Polygon == null || outer.IsHole)
                    return false;
                Path64 contour = NormalizePath(outer.Polygon);
                if (outer.Count == 0 &&
                    contour.Count <= ConMaximumPolygonPoints)
                {
                    if (AddOutput(
                        output,
                        contour,
                        startSampleIndex,
                        endSampleIndex,
                        nativeStroke))
                    {
                        continue;
                    }
                }

                Paths64 localRegion = new Paths64 { contour };
                for (int holeIndex = 0;
                    holeIndex < outer.Count;
                    ++holeIndex)
                {
                    PolyPath64 hole = outer[holeIndex];
                    if (hole.Polygon != null && hole.IsHole)
                        localRegion.Add(NormalizePath(hole.Polygon, false));
                }

                if (depth >= ConMaximumDecompositionDepth)
                {
                    if (!AppendTriangulated(
                        localRegion,
                        startSampleIndex,
                        endSampleIndex,
                        output,
                        nativeStroke))
                    {
                        return false;
                    }
                    continue;
                }

                if (!SplitRegion(
                    localRegion,
                    out Paths64 first,
                    out Paths64 second) ||
                    !AppendRegion(
                        first,
                        startSampleIndex,
                        endSampleIndex,
                        depth + 1,
                        output,
                        nativeStroke) ||
                    !AppendRegion(
                        second,
                        startSampleIndex,
                        endSampleIndex,
                        depth + 1,
                        output,
                        nativeStroke))
                {
                    return false;
                }
            }
            return true;
        }

        private static bool SplitRegion(
            Paths64 region,
            out Paths64 first,
            out Paths64 second)
        {
            Rect64 bounds = Clipper.GetBounds(region);
            if (!bounds.IsValid() || bounds.IsEmpty())
            {
                first = new Paths64();
                second = new Paths64();
                return false;
            }

            long overlap = Math.Max(
                1L,
                (long)Math.Round(ConSeamHalfWidth * ConCoordinateScale));
            Rect64 firstBounds;
            Rect64 secondBounds;
            if (bounds.Width >= bounds.Height)
            {
                long middle = bounds.left + bounds.Width / 2;
                firstBounds = new Rect64(
                    bounds.left - 1,
                    bounds.top - 1,
                    middle + overlap,
                    bounds.bottom + 1);
                secondBounds = new Rect64(
                    middle - overlap,
                    bounds.top - 1,
                    bounds.right + 1,
                    bounds.bottom + 1);
            }
            else
            {
                long middle = bounds.top + bounds.Height / 2;
                firstBounds = new Rect64(
                    bounds.left - 1,
                    bounds.top - 1,
                    bounds.right + 1,
                    middle + overlap);
                secondBounds = new Rect64(
                    bounds.left - 1,
                    middle - overlap,
                    bounds.right + 1,
                    bounds.bottom + 1);
            }

            Path64 firstClip = NormalizePath(firstBounds.AsPath());
            Path64 secondClip = NormalizePath(secondBounds.AsPath());
            first = Clipper.Intersect(
                region, new Paths64 { firstClip }, FillRule.NonZero);
            second = Clipper.Intersect(
                region, new Paths64 { secondClip }, FillRule.NonZero);
            return first.Count > 0 && second.Count > 0;
        }

        private static bool AppendTriangulated(
            Paths64 region,
            int startSampleIndex,
            int endSampleIndex,
            List<PressurePolygon> output,
            bool nativeStroke = false)
        {
            if (Clipper.Triangulate(region, out Paths64 triangles) !=
                TriangulateResult.success || triangles.Count == 0)
            {
                return false;
            }

            List<Path64> pieces = new List<Path64>(triangles.Count);
            foreach (Path64 triangle in triangles)
                pieces.Add(NormalizePath(triangle));
            MergeConvexPieces(pieces, nativeStroke);

            foreach (Path64 piece in pieces)
            {
                if (nativeStroke)
                {
                    if (!AddOutput(output, piece, startSampleIndex, endSampleIndex, true))
                        return false;
                    continue;
                }
                Paths64 expanded = Clipper.InflatePaths(
                    new Paths64 { piece },
                    ConSeamHalfWidth * ConCoordinateScale,
                    JoinType.Miter,
                    EndType.Polygon,
                    2.0);
                if (expanded.Count != 1)
                    return false;
                if (!AddOutput(
                    output,
                    expanded[0],
                    startSampleIndex,
                    endSampleIndex))
                {
                    return false;
                }
            }
            return true;
        }

        private static void MergeConvexPieces(List<Path64> pieces, bool nativeStroke = false)
        {
            bool changed = true;
            while (changed)
            {
                changed = false;
                for (int first = 0; first < pieces.Count && !changed; ++first)
                {
                    for (int second = first + 1;
                        second < pieces.Count;
                        ++second)
                    {
                        if (!TryMerge(pieces[first], pieces[second], out Path64 merged) ||
                            merged.Count > ConMaximumPolygonPoints ||
                            !IsConvex(merged) ||
                            nativeStroke && !CanShapesTriangulate(ToVectors(merged)))
                        {
                            continue;
                        }

                        pieces[first] = merged;
                        pieces.RemoveAt(second);
                        changed = true;
                        break;
                    }
                }
            }
        }

        private static bool TryMerge(
            Path64 first,
            Path64 second,
            out Path64 merged)
        {
            int sharedVertices = 0;
            for (int firstIndex = 0; firstIndex < first.Count; ++firstIndex)
            {
                for (int secondIndex = 0;
                    secondIndex < second.Count;
                    ++secondIndex)
                {
                    if (first[firstIndex] == second[secondIndex])
                    {
                        ++sharedVertices;
                        break;
                    }
                }
            }
            if (sharedVertices < 2)
            {
                merged = new Path64();
                return false;
            }

            Paths64 union = Clipper.Union(
                new Paths64 { first, second }, FillRule.NonZero);
            if (union.Count != 1)
            {
                merged = new Path64();
                return false;
            }

            merged = NormalizePath(union[0], true, false);
            return merged.Count >= 3;
        }

        private static bool IsConvex(Path64 path)
        {
            if (path.Count < 3)
                return false;
            long sign = 0;
            for (int index = 0; index < path.Count; ++index)
            {
                Point64 a = path[index];
                Point64 b = path[(index + 1) % path.Count];
                Point64 c = path[(index + 2) % path.Count];
                long cross = (b.X - a.X) * (c.Y - b.Y) -
                    (b.Y - a.Y) * (c.X - b.X);
                if (cross == 0)
                    continue;
                long current = cross > 0 ? 1 : -1;
                if (sign != 0 && current != sign)
                    return false;
                sign = current;
            }
            return sign != 0;
        }

        private static bool AddOutput(
            List<PressurePolygon> output,
            Path64 path,
            int startSampleIndex,
            int endSampleIndex,
            bool nativeStroke = false)
        {
            Path64 normalized = NormalizePath(path);
            List<Vector2> points = nativeStroke ? ToVectors(normalized) : null;
            int[] triangles = null;
            if (!nativeStroke || !TryShapesTriangulate(points, out triangles))
            {
                normalized = NormalizePath(Clipper.SimplifyPath(
                    normalized,
                    ConShapesCleanupTolerance * ConCoordinateScale,
                    true));
                var simplified = ToVectors(normalized);
                if (nativeStroke)
                {
                    bool changed = points.Count != simplified.Count;
                    for (int index = 0; !changed && index < points.Count; ++index)
                        changed = points[index].x != simplified[index].x || points[index].y != simplified[index].y;
                    if (!changed) return false;
                }
                points = simplified;
            }
            if (normalized.Count < 3 ||
                normalized.Count > ConMaximumPolygonPoints)
            {
                return false;
            }
            if (IsPolygonSelfIntersecting(points) ||
                triangles == null && !TryShapesTriangulate(points, out triangles))
                return false;
            var vertices = new Vector3[points.Count];
            for (int index = 0; index < points.Count; ++index) vertices[index] = points[index];
            output.Add(new PressurePolygon
            {
                StartSampleIndex = startSampleIndex,
                EndSampleIndex = endSampleIndex,
                Points = points,
                Vertices = vertices,
                Triangles = triangles
            });
            return true;
        }

        private static Path64 NormalizePath(
            Path64 path,
            bool positive = true,
            bool trimCollinear = true)
        {
            Path64 normalized = Clipper.StripDuplicates(path, true);
            if (trimCollinear)
                normalized = Clipper.TrimCollinear(normalized);
            if (normalized.Count >= 3 &&
                Clipper.IsPositive(normalized) != positive)
            {
                normalized.Reverse();
            }
            return normalized;
        }

        internal static bool IsPolygonSelfIntersecting(
            IReadOnlyList<Vector2> polygon)
        {
            if (polygon == null || polygon.Count < 4)
                return false;
            for (int first = 0; first < polygon.Count; ++first)
            {
                int firstNext = (first + 1) % polygon.Count;
                for (int second = first + 1;
                    second < polygon.Count;
                    ++second)
                {
                    int secondNext = (second + 1) % polygon.Count;
                    if (first == second || firstNext == second ||
                        secondNext == first)
                    {
                        continue;
                    }
                    if (SegmentsIntersect(
                        polygon[first], polygon[firstNext],
                        polygon[second], polygon[secondNext]))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        internal static bool CanShapesTriangulate(
            IReadOnlyList<Vector2> polygon)
        {
            return TryShapesTriangulate(polygon, out _);
        }

        private static bool TryShapesTriangulate(
            IReadOnlyList<Vector2> polygon, out int[] triangles)
        {
            triangles = null;
            if (polygon == null || polygon.Count < 3)
                return false;

            float signedArea = 0f;
            for (int index = 0; index < polygon.Count; ++index)
            {
                Vector2 current = polygon[index];
                Vector2 next = polygon[(index + 1) % polygon.Count];
                if (!IsFinite(current) ||
                    (next - current).sqrMagnitude <= ConEpsilon * ConEpsilon)
                {
                    return false;
                }
                signedArea +=
                    (next.x - current.x) * (next.y + current.y);
            }
            if (Math.Abs(signedArea) <= ConEpsilon * ConEpsilon)
                return false;

            int winding = signedArea > 0f ? 1 : -1;
            List<ShapesEarPoint> points =
                new List<ShapesEarPoint>(polygon.Count);
            for (int index = 0; index < polygon.Count; ++index)
            {
                points.Add(new ShapesEarPoint
                {
                    Index = index,
                    Point = polygon[index],
                    State = ShapesEarState.Unknown
                });
            }
            for (int index = 0; index < points.Count; ++index)
            {
                points[index].Previous =
                    points[(index + points.Count - 1) % points.Count];
                points[index].Next =
                    points[(index + 1) % points.Count];
            }

            var indices = new int[(polygon.Count - 2) * 3];
            int written = 0;
            while (points.Count > 3)
            {
                bool removedEar = false;
                for (int index = 0; index < points.Count; ++index)
                {
                    ShapesEarPoint candidate = points[index];
                    if (ResolveShapesEarState(candidate, winding) !=
                        ShapesEarState.Convex)
                    {
                        continue;
                    }

                    bool isEar = true;
                    for (int otherIndex = 0;
                        otherIndex < points.Count;
                        ++otherIndex)
                    {
                        ShapesEarPoint other = points[otherIndex];
                        if (ReferenceEquals(other, candidate) ||
                            ReferenceEquals(other, candidate.Previous) ||
                            ReferenceEquals(other, candidate.Next) ||
                            ResolveShapesEarState(other, winding) !=
                                ShapesEarState.Reflex)
                        {
                            continue;
                        }
                        if (ShapesPointInsideTriangle(
                            candidate.Next.Point,
                            candidate.Point,
                            candidate.Previous.Point,
                            other.Point,
                            winding))
                        {
                            isEar = false;
                            break;
                        }
                    }
                    if (!isEar)
                        continue;

                    indices[written++] = candidate.Next.Index;
                    indices[written++] = candidate.Index;
                    indices[written++] = candidate.Previous.Index;
                    candidate.Next.Previous = candidate.Previous;
                    candidate.Previous.Next = candidate.Next;
                    candidate.Next.State = ShapesEarState.Unknown;
                    candidate.Previous.State = ShapesEarState.Unknown;
                    points.RemoveAt(index);
                    removedEar = true;
                    break;
                }
                if (!removedEar)
                    return false;
            }

            if (points.Count != 3 ||
                   Math.Abs(Cross(
                       points[1].Point - points[0].Point,
                       points[2].Point - points[0].Point)) <=
                       ConEpsilon * ConEpsilon)
                return false;
            indices[written++] = points[2].Index;
            indices[written++] = points[1].Index;
            indices[written] = points[0].Index;
            triangles = indices;
            return true;
        }

        private static ShapesEarState ResolveShapesEarState(
            ShapesEarPoint point,
            int winding)
        {
            if (point.State != ShapesEarState.Unknown)
                return point.State;
            if (!TryNormalizedDirection(
                    point.Previous.Point,
                    point.Point,
                    out Vector2 incoming) ||
                !TryNormalizedDirection(
                    point.Point,
                    point.Next.Point,
                    out Vector2 outgoing))
            {
                return point.State = ShapesEarState.Reflex;
            }

            float determinant = Cross(incoming, outgoing);
            point.State = winding * determinant >= -ConShapesConvexMargin
                ? ShapesEarState.Reflex
                : ShapesEarState.Convex;
            return point.State;
        }

        private static bool ShapesPointInsideTriangle(
            Vector2 a,
            Vector2 b,
            Vector2 c,
            Vector2 point,
            int winding)
        {
            if (!TryNormalizedDirection(a, b, out Vector2 ab) ||
                !TryNormalizedDirection(a, point, out Vector2 ap) ||
                !TryNormalizedDirection(b, c, out Vector2 bc) ||
                !TryNormalizedDirection(b, point, out Vector2 bp) ||
                !TryNormalizedDirection(c, a, out Vector2 ca) ||
                !TryNormalizedDirection(c, point, out Vector2 cp))
            {
                return true;
            }

            float first = Cross(ab, ap);
            float second = Cross(bc, bp);
            float third = Cross(ca, cp);
            bool firstSide = first < 0f;
            bool secondSide = second < 0f;
            bool thirdSide =
                third < winding * -ConShapesContainmentMargin;
            return firstSide == secondSide && secondSide == thirdSide;
        }

        private static bool TryNormalizedDirection(
            Vector2 from,
            Vector2 to,
            out Vector2 direction)
        {
            Vector2 delta = to - from;
            float length = delta.magnitude;
            if (float.IsNaN(length) || float.IsInfinity(length) ||
                length <= ConEpsilon)
            {
                direction = default;
                return false;
            }
            direction = delta / length;
            return IsFinite(direction);
        }

        private static bool SegmentsIntersect(
            Vector2 a,
            Vector2 b,
            Vector2 c,
            Vector2 d)
        {
            float abC = Cross(b - a, c - a);
            float abD = Cross(b - a, d - a);
            float cdA = Cross(d - c, a - c);
            float cdB = Cross(d - c, b - c);
            return ((abC > ConEpsilon && abD < -ConEpsilon) ||
                    (abC < -ConEpsilon && abD > ConEpsilon)) &&
                   ((cdA > ConEpsilon && cdB < -ConEpsilon) ||
                    (cdA < -ConEpsilon && cdB > ConEpsilon));
        }

        private static float HalfWidth(PressureSample sample, bool nativeStroke = false)
        {
            return Mathf.Max(nativeStroke ? 0f : 0.0005f, sample.HalfWidth);
        }

        private static float Cross(Vector2 first, Vector2 second)
        {
            return first.x * second.y - first.y * second.x;
        }

        private static Vector2 Perpendicular(Vector2 value)
        {
            return new Vector2(-value.y, value.x);
        }

        private static bool IsFinite(Vector2 value)
        {
            return !float.IsNaN(value.x) && !float.IsInfinity(value.x) &&
                   !float.IsNaN(value.y) && !float.IsInfinity(value.y);
        }

        private static Path64 ToPath64(IReadOnlyList<Vector2> points)
        {
            Path64 result = new Path64(points.Count);
            for (int index = 0; index < points.Count; ++index)
            {
                result.Add(new Point64(
                    Math.Round(points[index].x * ConCoordinateScale),
                    Math.Round(points[index].y * ConCoordinateScale)));
            }
            return result;
        }

        private static List<Vector2> ToVectors(Path64 path)
        {
            List<Vector2> result = new List<Vector2>(path.Count);
            foreach (Point64 point in path)
                result.Add(ToVector2(point));
            return result;
        }

        private static Vector2 ToVector2(Point64 point)
        {
            return new Vector2(
                (float)(point.X / ConCoordinateScale),
                (float)(point.Y / ConCoordinateScale));
        }
    }

}
