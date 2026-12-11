using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Linq;
using System.Reflection;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class FillBridge
    {
        private static void PrepareLocalMesh(DrawableShape shape, List<Vector2> contour)
        {
            if (ReferenceEquals(contour, shape.Polygon.points)) contour = new List<Vector2>(contour);
            var triangles = VectorFillSolver.Triangulate(contour);
            var vertices = Vertices(contour);
            var polygon = shape.Polygon;
            var original = polygon.points;
            try
            {
                polygon.points = new List<Vector2> {new Vector2(0,0),new Vector2(1,0),new Vector2(0,1)};
                polygon.UpdateMesh();
            }
            finally { polygon.points = original; }
            polygon.SetPoints(contour);
            var mesh = polygon.Mesh;
            mesh.Clear();
            mesh.indexFormat = contour.Count > ushort.MaxValue ? UnityEngine.Rendering.IndexFormat.UInt32 : UnityEngine.Rendering.IndexFormat.UInt16;
            mesh.SetVertices(vertices); mesh.subMeshCount = 1; mesh.SetTriangles(triangles, 0); mesh.RecalculateBounds();
            polygon.meshOutOfDate = false;
            polygon.UpdateMesh();
        }

        private static List<Vector3> Vertices(List<Vector2> contour)
        {
            var vertices = new List<Vector3>(contour.Count);
            foreach (var point in contour) vertices.Add(new Vector3(point.x, point.y, 0));
            return vertices;
        }

        private static readonly FieldInfo FillDebouncer = ReflectionHelper.FindField(
            typeof(DrawModule), "_specialToolDebouncer", typeof(Debounce));
        private static readonly FieldInfo FillSelectorModule = ReflectionHelper.FindField(
            typeof(AbstractLineSelect), "myDrawModule", typeof(DrawModule));
        private static readonly FieldInfo FillSelectorHover = ReflectionHelper.FindField(
            typeof(AbstractLineSelect), "mouseIsOverLine", typeof(global::System.Boolean));
        private static readonly MethodInfo FillSelectedColor = ReflectionHelper.FindMethod(
            typeof(SelectiveFillableLine), "FillThisWithDMColor", typeof(void), Type.EmptyTypes);
        private static bool NativeFillBindingsReady => FillDebouncer != null && FillSelectorModule != null &&
            FillSelectorHover != null && FillSelectedColor != null && MultiLines != null && MultiMarked != null;

        private static readonly GameDrawingAdapter Adapter = new GameDrawingAdapter();
        private static readonly FieldInfo CreatedDrawablesField = DrawingEditCoordinator.Created;
        private static readonly FieldInfo ShapeInProgressField = DrawingEditCoordinator.Shape;
        private static readonly FieldInfo SortingLayerTypeField = DrawingEditCoordinator.SortType;
        private static readonly FieldInfo DrawingToolHubField = DrawingEditCoordinator.ToolHub;
        private static readonly PropertyInfo LocalOwnerProperty = DrawingEditCoordinator.Owner;
        private static GameFillAppearance _appearance;
        public static bool BindingsReady() => NativeFillBindingsReady && CreatedDrawablesField != null && SortingLayerTypeField != null &&
            LocalOwnerProperty != null;
        private static bool IsFillSupported(DrawModule module) => NativeLayerBridge.IsSupported(module);
        internal static Func<DrawModule,int?> VirtualLayer;
        internal static Func<DrawModule, IEnumerable<LineInformation>> VirtualBoundaries;
        private static bool EnsureFillSession(DrawModule module) => VirtualLayer?.Invoke(module) is int id
            ? id > 0 && DrawingEditCoordinator.Observe(module) : NativeLayerBridge.Ensure(module);
        private static bool IsFillLayerVisible(DrawModule module, int layer) =>
            VirtualLayer?.Invoke(module) is int id ? id > 0 : NativeLayerBridge.IsVisible(layer);
        public static float Tick(DrawModule module, bool enabled, int clientWidth, int clientHeight, bool cursorPreview) {
            DrawingEditCoordinator.CheckThread();
            Adapter.UpdatePublishedHover(module, enabled);
            Adapter.ExpireFillClick(module);
            (_appearance ??= new GameFillAppearance()).Update(module, cursorPreview);
            return CanvasTransformBridge.DisplayedLongSidePixels(module, clientWidth, clientHeight) * 0.0001f;
        }
        public static void StopPending() { DrawingEditCoordinator.CheckThread(); Adapter.Stop(); }
        public static void Reset() {
            DrawingEditCoordinator.CheckThread();
            Adapter.Stop();
            FillOrigins.Reset();
            Adapter.ClearPublishedHover();
            _appearance?.Reset();
            if (!Adapter.ReleaseFailedNativeFill()) throw new InvalidOperationException("Fill candidate cleanup failed.");
            Adapter.ResetFillClick();
        }
        public static bool TryCreateOptimizedFill(DrawModule module, Vector2 point, bool enabled, int tolerance) => Adapter.TryCreateOptimizedFill(module, point, enabled, tolerance);
        public static bool TryCreateCentralFill(DrawModule module, bool enabled, int gapTolerance, bool clickTarget) => Adapter.TryCreateCentralFill(module, enabled, gapTolerance, clickTarget);
        public static bool SuppressPublishedHover(SelectiveFillableLine selector) => Adapter.SuppressPublishedHover(selector);
        public static bool ShouldSuppressFillRecolor(SelectiveFillableLine selector, bool enabled, bool clickTarget) => Adapter.ShouldSuppressFillRecolor(selector, enabled, clickTarget);
        public static IEnumerable<LineInformation> FilterFillLines(DrawModule module, IEnumerable<LineInformation> original) => Adapter.CollectFillLines(module, original);
        public static void ObserveRecolor(SelectiveFillableLine selector) {
            DrawingEditCoordinator.CheckThread();
            if (selector != null && FillSelectorModule.GetValue(selector) is DrawModule module) {
                DrawingEditCoordinator.Touch(module);
                if (DrawInput.GetPrimaryDown()) Adapter.RememberFillClick(module);
            }
        }
        private sealed class NativeFillContext
        {
            private readonly DrawModule module;
            private readonly DrawableSurface surface;
            private readonly Transform parent;
            private readonly UndoSystem undo;
            private readonly GameSpecialMode mode;
            private readonly int layer, background;
            private readonly int? virtualLayer;
            private readonly long generation, content;
            private readonly float minX, maxX, minY, maxY;
            internal NativeFillContext(DrawModule module) {
                this.module = module; surface = module.DrawSurface; parent = module.GetLineParent(); undo = module.UndoSystem;
                mode = module.SpecialMode; layer = module.SelectedLayer; background = DrawingEditCoordinator.ReadBackground(module);
                virtualLayer = VirtualLayer?.Invoke(module);
                generation = DrawingEditCoordinator.Generation; content = DrawingEditCoordinator.ContentRevision;
                minX = surface.MinX; maxX = surface.MaxX; minY = surface.MinY; maxY = surface.MaxY;
            }
            internal bool IsCurrent(bool published = false) => ReferenceEquals(module, DrawModule.DrawModuleInstance) &&
                DrawingEditCoordinator.Observe(module) && DrawingEditCoordinator.Generation == generation && !DrawingEditCoordinator.IsFaulted &&
                !module.HasSubmitted && !GamePause.Paused && module.isActiveAndEnabled && module.CanDraw() &&
                module.SpecialMode == mode && module.SelectedLayer == layer &&
                VirtualLayer?.Invoke(module) == virtualLayer && (virtualLayer.HasValue ? virtualLayer.Value > 0 : NativeLayerBridge.IsVisible(layer)) &&
                ReferenceEquals(module.DrawSurface, surface) && surface.IsInitialised && ReferenceEquals(module.GetLineParent(), parent) && ReferenceEquals(module.UndoSystem, undo) &&
                surface.MinX == minX && surface.MaxX == maxX && surface.MinY == minY && surface.MaxY == maxY &&
                DrawingEditCoordinator.ReadBackground(module) == background && (published || DrawingEditCoordinator.ContentRevision == content);
        }

        internal static LineInformation ReadFillBoundary(DrawableElement drawable, DrawableSurface surface)
        {
            var line = drawable.ToLineInformation(false, false);
            if (line?.Points == null) return line;
            var matrix = drawable.transform.localToWorldMatrix;
            if (drawable is DrawableDisc disc && line.Points.Length != 0)
            {
                float radius = disc.DiscRenderer.Radius;
                Vector3 center = matrix.MultiplyPoint3x4(new Vector3(0, 0, 0));
                Vector3 x = matrix.MultiplyPoint3x4(new Vector3(radius, 0, 0));
                Vector3 y = matrix.MultiplyPoint3x4(new Vector3(0, radius, 0));
                double xx = x.x - (double)center.x, xy = x.y - (double)center.y;
                double yx = y.x - (double)center.x, yy = y.y - (double)center.y;
                double a = xx * xx + xy * xy, b = yx * yx + yy * yy, c = xx * yx + xy * yy;
                double maximumRadius = Math.Sqrt((a + b + Math.Sqrt((a - b) * (a - b) + 4 * c * c)) / 2);
                double extent = Math.Max(surface.MaxX - (double)surface.MinX, surface.MaxY - (double)surface.MinY);
                var points = new SerializableV2[VectorFillSolver.CircleSegments(maximumRadius, extent)];
                for (int i = 0; i < points.Length; ++i)
                {
                    double angle = i * Math.PI * 2 / points.Length;
                    Vector3 p = matrix.MultiplyPoint3x4(new Vector3(
                        (float)Math.Cos(angle) * radius, (float)Math.Sin(angle) * radius, 0));
                    points[i] = new SerializableV2(p.x, p.y);
                }
                line.DrawElementType = 2; line.Points = points;
            }
            else
            {
                foreach (var point in line.Points)
                {
                    Vector3 p = matrix.MultiplyPoint3x4(new Vector3(point.x, point.y, 0));
                    point.x = p.x; point.y = p.y;
                }
            }
            return line;
        }

        private sealed partial class GameDrawingAdapter
        {
            private FillJob _pending;
            internal void Stop() { if (_pending != null) _pending.Cancelled = true; }
            private DrawableShape _failedNativeFill;
            private DrawModule _clickModule;
            private int _clickFrame = -1;

            private DrawableShape _publishedHover;
            private DrawModule _hoverModule;
            internal void ClearPublishedHover() { _publishedHover = null; _hoverModule = null; }
            internal void UpdatePublishedHover(DrawModule module, bool enabled)
            {
                if (ReferenceEquals(_publishedHover,null)) return;
                if (!enabled || _publishedHover == null || module == null || !ReferenceEquals(module,_hoverModule) ||
                    module.ActiveDrawTool != DrawModule.DrawTool.Fill || !_publishedHover.gameObject.activeInHierarchy ||
                    !module.GetWorldCoordsIfOverDrawSurface(out Vector2 point) || !DrawModule.IsDirectlyOverDrawSurface() ||
                    !_publishedHover.OverlapsPoint(point)) ClearPublishedHover();
            }
            internal bool SuppressPublishedHover(SelectiveFillableLine selector)
            {
                if (_publishedHover == null || !ReferenceEquals(_publishedHover.LineFillable,selector)) return false;
                FillSelectorHover.SetValue(selector,true);
                return true;
            }

            internal void ResetFillClick() { _clickModule = null; _clickFrame = -1; }
            internal void ExpireFillClick(DrawModule module) {
                if (_clickFrame != Time.frameCount || !ReferenceEquals(_clickModule, module)) ResetFillClick();
            }
            internal void RememberFillClick(DrawModule module) { _clickModule = module; _clickFrame = Time.frameCount; }
            private bool HandledFillClick(DrawModule module) => ReferenceEquals(_clickModule, module) && _clickFrame == Time.frameCount;

            private static void RefreshFillHover(DrawModule module, SelectiveFillableLine target)
            {
                foreach (var selector in SelectiveFillableLine.SelectiveFillableLines)
                    if (selector != null && !ReferenceEquals(selector, target) &&
                        ReferenceEquals(FillSelectorModule.GetValue(selector), module) && (bool)FillSelectorHover.GetValue(selector))
                        selector.OnPointerExit();
                if (!GlobalVars.IsMobile && target != null && !(bool)FillSelectorHover.GetValue(target)) target.OnPointerEnter();
            }

            private bool IsCentralFillPoint(DrawModule module, Vector2 point)
            {
                DrawableSurface surface = module?.DrawSurface;
                return surface != null && surface.IsInitialised && VectorFillSolver.IsCentral(point,
                    surface.MinX, surface.MaxX, surface.MinY, surface.MaxY);
            }

            internal bool ShouldSuppressFillRecolor(SelectiveFillableLine selector, bool enabled, bool clickTarget)
            {
                DrawingEditCoordinator.CheckThread();
                if (_pending != null && selector != null && ReferenceEquals(FillSelectorModule.GetValue(selector), _pending.Module)) return true;
                if (selector == null || !DrawInput.GetPrimaryDown()) return false;
                var module = FillSelectorModule.GetValue(selector) as DrawModule;
                if (!IsFillSupported(module)) return false;
                int? virtualLayer = module == null ? null : VirtualLayer?.Invoke(module);
                if (ReconnectDrawingBridge.BlocksDrawingInput(module) ||
                    (virtualLayer.HasValue && (virtualLayer == 0 || HandledFillClick(module))))
                    return true;
                if (!clickTarget && !virtualLayer.HasValue)
                    return enabled && ReferenceEquals(module, DrawingEditCoordinator.Module) && module != null && !module.HasSubmitted &&
                        module.ActiveDrawTool == DrawModule.DrawTool.Fill &&
                        module.GetWorldCoordsIfOverDrawSurface(out Vector2 nativePoint) && IsCentralFillPoint(module, nativePoint);
                if (!ReferenceEquals(module, DrawModule.DrawModuleInstance) || module.HasSubmitted ||
                    GamePause.Paused || !module.isActiveAndEnabled || module.ActiveDrawTool != DrawModule.DrawTool.Fill ||
                    !module.CanDraw() || !module.GetWorldCoordsIfOverDrawSurface(out Vector2 point) ||
                    !DrawModule.IsDirectlyOverDrawSurface() || DrawingEditCoordinator.IsBusy || DrawingEditCoordinator.IsFaulted || HandledFillClick(module) ||
                    enabled && IsCentralFillPoint(module, point)) return true;
                if (virtualLayer.HasValue)
                {
                    var hitKind = ResolveBucketHit(module, point, out var visible);
                    if (hitKind != VirtualBucketHit.Native)
                        return hitKind != VirtualBucketHit.Recolor || !ReferenceEquals(visible, selector);
                }
                return clickTarget && (!SelectiveFillableLine.AnyShapeUnderPointer(out var hit) || !ReferenceEquals(hit, selector));
            }

            internal bool TryCreateCentralFill(DrawModule module, bool enabled, int gapTolerance, bool clickTarget)
            {
                DrawingEditCoordinator.CheckThread();
                if (_pending != null && ReferenceEquals(module, _pending.Module)) return true;
                if (module == null || module.ActiveDrawTool != DrawModule.DrawTool.Fill || !IsFillSupported(module) || !DrawInput.GetPrimaryDown()) return false;
                bool virtualBoard = VirtualLayer?.Invoke(module) != null;
                if (ReconnectDrawingBridge.BlocksDrawingInput(module)) return false;
                if (!clickTarget && !virtualBoard) {
                    if (!enabled || module.HasSubmitted || GamePause.Paused ||
                        !module.GetWorldCoordsIfOverDrawSurface(out Vector2 nativePoint) ||
                        !DrawModule.IsDirectlyOverDrawSurface() || !IsCentralFillPoint(module, nativePoint) ||
                        !SelectiveFillableLine.AnyActive) return false;
                    if ((FillDebouncer.GetValue(module) as Debounce)?.CheckAllowed() == true)
                        TryCreateOptimizedFill(module, nativePoint, true, gapTolerance);
                    return true;
                }
                if (module.HasSubmitted || GamePause.Paused ||
                    !module.isActiveAndEnabled || !module.CanDraw() ||
                    !module.GetWorldCoordsIfOverDrawSurface(out Vector2 point) ||
                    !DrawModule.IsDirectlyOverDrawSurface() || !EnsureFillSession(module)) return false;
                if (DrawingEditCoordinator.IsBusy || DrawingEditCoordinator.IsFaulted || HandledFillClick(module)) return true;
                bool central = enabled && IsCentralFillPoint(module, point);
                SelectiveFillableLine target = null;
                var hit = virtualBoard ? ResolveBucketHit(module, point, out target) : VirtualBucketHit.Native;
                if (hit == VirtualBucketHit.Ignore)
                {
                    RefreshFillHover(module, null);
                    RememberFillClick(module);
                    return true;
                }
                bool hasTarget;
                if (clickTarget || hit != VirtualBucketHit.Native) {
                    if (hit == VirtualBucketHit.Native) SelectiveFillableLine.AnyShapeUnderPointer(out target);
                    hasTarget = target != null;
                    bool canRecolor = !central && hasTarget && target.enabled &&
                        ReferenceEquals(FillSelectorModule.GetValue(target), module);
                    RefreshFillHover(module, canRecolor ? target : null);
                    if (canRecolor) {
                        try { FillSelectedColor.Invoke(target, null); }
                        catch (Exception exception) { UnityEngine.Debug.LogError("[咕咕插件] Native fill recolor: " + exception); }
                        finally { RememberFillClick(module); }
                        return true;
                    }
                }
                else {
                    hasTarget = SelectiveFillableLine.AnyActive;
                    if (hasTarget && !central) return false;
                }
                RememberFillClick(module);
                if (hasTarget && !central) return true;
                if (virtualBoard) {
                    if (enabled) TryCreateOptimizedFill(module, point, true, gapTolerance);
                    else PaletteFillDragBridge.CreateNativeFill(module, point);
                    return true;
                }
                if (!hasTarget) return false;
                if ((FillDebouncer.GetValue(module) as Debounce)?.CheckAllowed() == true)
                    TryCreateOptimizedFill(module, point, true, gapTolerance);
                return true;
            }

            private IEnumerable<LineInformation> ReadNativeFillBoundaries(DrawModule module)
            {
                if (VirtualLayer?.Invoke(module) != null)
                {
                    var edges = VirtualBoundaries(module);
                    foreach (var edge in edges) yield return edge;
                    yield break;
                }
                IEnumerable<DrawableElement> drawables = CreatedDrawablesField.GetValue(module) as ObservableCollection<DrawableElement>;
                if (module is LobbyDrawModule lobby) drawables = lobby.GetAllUnhiddenDrawablesFromMulti();
                if (drawables == null) throw new InvalidOperationException("Native fill source unavailable.");
                var activeShape = ShapeInProgressField?.GetValue(module) as DrawableShape;
                foreach (DrawableElement drawable in drawables)
                {
                    if (drawable == null || drawable.IsMarkedAsDeleted || !drawable.gameObject.activeInHierarchy ||
                        !IsFillLayerVisible(module, drawable.Layer)) { yield return null; continue; }
                    if (ReferenceEquals(drawable, activeShape) && activeShape.ShapeCreator?.Finished != true)
                    { yield return null; continue; }
                    LineInformation line = ReadFillBoundary(drawable, module.DrawSurface);
                    yield return line;
                }
            }

            internal IEnumerable<LineInformation> CollectFillLines(
                DrawModule module, IEnumerable<LineInformation> original)
            {
                if (!EnsureFillSession(module) || original == null ||
                    module.ActiveDrawTool != DrawModule.DrawTool.Fill)
                    return original;
                return ReadNativeFillBoundaries(module).Where(line => line != null).ToList();
            }

            internal bool TryCreateOptimizedFill(DrawModule module, Vector2 point, bool enabled, int gapTolerance)
            {
                DrawingEditCoordinator.CheckThread();
                if (!enabled || module == null || module.ActiveDrawTool != DrawModule.DrawTool.Fill || !IsFillSupported(module))
                    return false;
                if (_pending != null || _failedNativeFill != null || !EnsureFillSession(module)) return true;
                using var lease = DrawingEditCoordinator.TryEnter(module);
                if (lease == null) return true;
                try
                {
                    if (module.DrawSurface == null || module.GetLineParent() == null || DrawHelpers.Instance?.FilledShape == null ||
                        !IsFillLayerVisible(module, module.SelectedLayer)) return true;
                    module.DrawSurface.ForceInit();
                    var job = new FillJob(module, gapTolerance);
                    _pending = job;
                    var lines = ReadNativeFillBoundaries(module).Where(line => line != null).ToList();
                    if (job.PanelBoundary != null) lines.Add(job.PanelBoundary);
                    if (!job.IsCurrent) return true;
                    var contour = job.Solver.Solve(lines, point, job.Gap);
                    if (contour?.Count >= 3 && job.IsCurrent) Publish(job, contour);
                }
                catch (Exception ex) { UnityEngine.Debug.LogError("[咕咕插件] Vector fill: " + ex); }
                finally
                {
                    bool completed = _pending?.Completed == true;
                    _pending = null;
                    if (module != null && ReferenceEquals(module, DrawModule.DrawModuleInstance))
                        Report(module, completed ? "填色完成" : "矢量填色未完成");
                }
                return true;
            }

            private sealed class FillJob
            {
                internal readonly DrawModule Module;
                internal readonly NativeFillContext Context;
                internal readonly Color Color;
                internal readonly byte BrushSize;
                internal readonly double Gap;
                internal readonly VectorFillSolver Solver;
                internal readonly LineInformation PanelBoundary;
                internal bool Cancelled, Completed;
                internal bool IsCurrent => !Cancelled && Context.IsCurrent();
                internal FillJob(DrawModule module, int gap)
                {
                    Module = module; Context = new NativeFillContext(module);
                    Color = module.GetActiveColorToUse(); BrushSize = (byte)DrawModule.BrushSize.Value;
                    var s = module.DrawSurface;
                    float minX=s.MinX,maxX=s.MaxX,minY=s.MinY,maxY=s.MaxY;
                    if (module is ComicDrawModule) {
                        var panel = module.GetLineParent().GetComponentInParent<ComicPanel>();
                        if (panel == null || !panel.TryGetWorldCorners(out var corners))
                            throw new InvalidOperationException("无法读取当前漫画分镜边界");
                        minX=corners.Min(p=>p.x); maxX=corners.Max(p=>p.x);
                        minY=corners.Min(p=>p.y); maxY=corners.Max(p=>p.y);
                        PanelBoundary = new LineInformation {DrawElementType=(byte)DrawElementT.Shape,
                            Points=corners.Select(p=>new SerializableV2(p.x,p.y)).ToArray()};
                    }
                    Gap = Math.Max(0,Math.Min(100,gap))*.0001*Math.Max(maxX-minX,maxY-minY);
                    Solver = new VectorFillSolver(minX,maxX,minY,maxY);
                }
            }
            private static void Report(DrawModule module,string message)
            {
                try { if (VirtualLayer?.Invoke(module)==null) NativeLayerBridge.ReportStatus(module,message); }
                catch (Exception ex) { UnityEngine.Debug.LogError("[咕咕插件] Fill feedback: "+ex); }
            }
            private void Publish(FillJob job, List<Vector2> contour)
            {
                var module = job.Module; var context = job.Context; int nativeLayer = module.SelectedLayer;
                var parent = module.GetLineParent();
                DrawableShape shape = null; bool published = false;
                try
                {
                    shape = UnityEngine.Object.Instantiate(DrawHelpers.Instance.FilledShape);
                    var sortType = (DrawHelpers.SortLayerType)SortingLayerTypeField.GetValue(module);
                    shape.Init(job.BrushSize, job.Color,
                        module.SortOrder.GetNextSortOrder(false), DrawHelpers.GetSortingLayer(nativeLayer, false, sortType),
                        LocalOwnerProperty.GetValue(module) as string, module);
                    shape.Layer = nativeLayer;
                    shape.transform.position = Vector3.zero;
                    shape.transform.SetParent(parent);
                    Vector3 position = shape.transform.localPosition;
                    shape.transform.localPosition = new Vector3(position.x, position.y, 0);
                    if (!job.IsCurrent) return;
                    PrepareLocalMesh(shape, contour);
                    shape.SetColliderPoints(contour.ToArray());
                    module.CheckSpecialMode(shape, true);
                    shape.OutlinePolyLine.points = new List<PolylinePoint>();
                    position = shape.transform.localPosition;
                    shape.transform.localPosition = new Vector3(position.x, position.y,
                        position.z - module.SortOrder.StrokeCount(false) * 0.01f);
                    if (!job.IsCurrent) return;
                    if (job.Color.Equals(module.GetActiveColorToUse())) shape.LineFillable.AssignOriginalColor();
                    FillOrigins.Mark(shape);
                    published = true;
                    module.OnFinishDrawingCurrent(shape);
                    if (!context.IsCurrent(true)) throw new InvalidOperationException("Fill owner changed during native publication.");
                    (CreatedDrawablesField.GetValue(module) as ObservableCollection<DrawableElement>).Add(shape);
                    (DrawingToolHubField.GetValue(module) as DrawingToolHub)?.SetEraseButtons(true);
                    module.ToolSounds.PlayFillSound();
                    shape.LineFillable.SetLineSelectActive(module.ActiveDrawTool==DrawModule.DrawTool.Fill);
                    ClearPublishedHover();
                    if (!GlobalVars.IsMobile && module.ActiveDrawTool == DrawModule.DrawTool.Fill &&
                        module.GetWorldCoordsIfOverDrawSurface(out Vector2 pointer) && DrawModule.IsDirectlyOverDrawSurface() && shape.OverlapsPoint(pointer))
                    { _publishedHover = shape; _hoverModule = module; }
                    job.Completed = true;
                    return;
                }
                catch (Exception exception)
                {
                    UnityEngine.Debug.LogError("[咕咕插件] Vector fill: " + exception);
                    if (published) DrawingEditCoordinator.Fault(module);

                }
                finally
                {
                    if (!published && shape != null)
                    {
                        try { UnityEngine.Object.Destroy(shape.gameObject); }
                        catch (Exception exception) {
                            _failedNativeFill = shape; DrawingEditCoordinator.Fault(module);
                            UnityEngine.Debug.LogError("[咕咕插件] Fill candidate cleanup: " + exception);
                        }
                    }
                }
            }

            internal bool ReleaseFailedNativeFill()
            {
                if (_failedNativeFill == null) return true;
                try { UnityEngine.Object.Destroy(_failedNativeFill.gameObject); _failedNativeFill = null; return true; }
                catch { return false; }
            }
        }
    }
}
