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
            FillSelectorHover != null && FillSelectedColor != null;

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
        public static float Tick(DrawModule module, int clientWidth, int clientHeight, bool cursorPreview) {
            DrawingEditCoordinator.CheckThread();
            Adapter.ExpireFillClick(module);
            (_appearance ??= new GameFillAppearance()).Update(module, cursorPreview);
            return CanvasTransformBridge.DisplayedLongSidePixels(module, clientWidth, clientHeight) * 0.0001f;
        }
        public static void Reset() {
            DrawingEditCoordinator.CheckThread();
            _appearance?.Reset();
            if (!Adapter.ReleaseFailedNativeFill()) throw new InvalidOperationException("Fill candidate cleanup failed.");
            Adapter.ResetFillClick();
        }
        public static bool TryCreateOptimizedFill(DrawModule module, Vector2 point, bool enabled, int tolerance) => Adapter.TryCreateOptimizedFill(module, point, enabled, tolerance);
        public static bool TryCreateCentralFill(DrawModule module, bool enabled, int gapTolerance, bool clickTarget) => Adapter.TryCreateCentralFill(module, enabled, gapTolerance, clickTarget);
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
            private readonly long generation, content;
            private readonly float minX, maxX, minY, maxY;
            internal NativeFillContext(DrawModule module) {
                this.module = module; surface = module.DrawSurface; parent = module.GetLineParent(); undo = module.UndoSystem;
                mode = module.SpecialMode; layer = module.SelectedLayer; background = DrawingEditCoordinator.ReadBackground(module);
                generation = DrawingEditCoordinator.Generation; content = DrawingEditCoordinator.ContentRevision;
                minX = surface.MinX; maxX = surface.MaxX; minY = surface.MinY; maxY = surface.MaxY;
            }
            internal bool IsCurrent(bool published = false) => ReferenceEquals(module, DrawModule.DrawModuleInstance) &&
                DrawingEditCoordinator.Observe(module) && DrawingEditCoordinator.Generation == generation && !DrawingEditCoordinator.IsFaulted &&
                !module.HasSubmitted && !GamePause.Paused && module.isActiveAndEnabled && module.CanDraw() &&
                module.SpecialMode == mode && module.SelectedLayer == layer &&
                NativeLayerBridge.IsVisible(layer) &&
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
            private DrawModule _filling;
            private DrawableShape _failedNativeFill;
            private DrawModule _clickModule;
            private int _clickFrame = -1;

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
                if (_filling != null && selector != null && ReferenceEquals(FillSelectorModule.GetValue(selector), _filling)) return true;
                if (selector == null || !DrawInput.GetPrimaryDown()) return false;
                var module = FillSelectorModule.GetValue(selector) as DrawModule;
                if (!IsFillSupported(module)) return false;
                if (ReconnectDrawingBridge.BlocksDrawingInput(module)) return true;
                if (!clickTarget)
                    return enabled && ReferenceEquals(module, DrawingEditCoordinator.Module) && module != null && !module.HasSubmitted &&
                        module.ActiveDrawTool == DrawModule.DrawTool.Fill &&
                        module.GetWorldCoordsIfOverDrawSurface(out Vector2 nativePoint) && IsCentralFillPoint(module, nativePoint);
                if (!ReferenceEquals(module, DrawModule.DrawModuleInstance) || module.HasSubmitted ||
                    GamePause.Paused || !module.isActiveAndEnabled || module.ActiveDrawTool != DrawModule.DrawTool.Fill ||
                    !module.CanDraw() || !module.GetWorldCoordsIfOverDrawSurface(out Vector2 point) ||
                    !DrawModule.IsDirectlyOverDrawSurface() || DrawingEditCoordinator.IsBusy || DrawingEditCoordinator.IsFaulted || HandledFillClick(module) ||
                    enabled && IsCentralFillPoint(module, point)) return true;
                return !SelectiveFillableLine.AnyShapeUnderPointer(out var hit) || !ReferenceEquals(hit, selector);
            }

            internal bool TryCreateCentralFill(DrawModule module, bool enabled, int gapTolerance, bool clickTarget)
            {
                DrawingEditCoordinator.CheckThread();
                if (_filling != null && ReferenceEquals(module, _filling)) return true;
                if (module == null || module.ActiveDrawTool != DrawModule.DrawTool.Fill || !IsFillSupported(module) || !DrawInput.GetPrimaryDown()) return false;
                if (ReconnectDrawingBridge.BlocksDrawingInput(module)) return false;
                if (!clickTarget) {
                    if (!enabled || module.HasSubmitted || GamePause.Paused ||
                        !module.GetWorldCoordsIfOverDrawSurface(out Vector2 nativePoint) ||
                        !DrawModule.IsDirectlyOverDrawSurface() || !IsCentralFillPoint(module, nativePoint) ||
                        (!GlobalVars.IsMobile && !SelectiveFillableLine.AnyShapeUnderPointer(out _))) return false;
                    if ((FillDebouncer.GetValue(module) as Debounce)?.CheckAllowed() == true)
                        TryCreateOptimizedFill(module, nativePoint, true, gapTolerance);
                    return true;
                }
                if (module.HasSubmitted || GamePause.Paused ||
                    !module.isActiveAndEnabled || !module.CanDraw() ||
                    !module.GetWorldCoordsIfOverDrawSurface(out Vector2 point) ||
                    !DrawModule.IsDirectlyOverDrawSurface() || !NativeLayerBridge.Ensure(module)) return false;
                if (DrawingEditCoordinator.IsBusy || DrawingEditCoordinator.IsFaulted || HandledFillClick(module)) return true;
                bool central = enabled && IsCentralFillPoint(module, point);
                SelectiveFillableLine.AnyShapeUnderPointer(out var target);
                bool canRecolor = !central && target != null && target.enabled &&
                    ReferenceEquals(FillSelectorModule.GetValue(target), module);
                RefreshFillHover(module, canRecolor ? target : null);
                if (canRecolor) {
                    try { FillSelectedColor.Invoke(target, null); }
                    catch (Exception exception) { UnityEngine.Debug.LogError("[咕咕插件] Native fill recolor: " + exception); }
                    finally { RememberFillClick(module); }
                    return true;
                }
                RememberFillClick(module);
                if (target == null) return false;
                if (!central) return true;
                if ((FillDebouncer.GetValue(module) as Debounce)?.CheckAllowed() == true)
                    TryCreateOptimizedFill(module, point, true, gapTolerance);
                return true;
            }

            private IEnumerable<LineInformation> ReadNativeFillBoundaries(DrawModule module)
            {
                IEnumerable<DrawableElement> drawables = CreatedDrawablesField.GetValue(module) as ObservableCollection<DrawableElement>;
                if (module is LobbyDrawModule lobby) drawables = lobby.GetAllUnhiddenDrawablesFromMulti();
                if (drawables == null) throw new InvalidOperationException("Native fill source unavailable.");
                var activeShape = ShapeInProgressField?.GetValue(module) as DrawableShape;
                foreach (DrawableElement drawable in drawables)
                {
                    if (drawable == null || drawable.IsMarkedAsDeleted || !drawable.gameObject.activeInHierarchy ||
                        !NativeLayerBridge.IsVisible(drawable.Layer)) { yield return null; continue; }
                    if (ReferenceEquals(drawable, activeShape) && activeShape.ShapeCreator?.Finished != true)
                    { yield return null; continue; }
                    LineInformation line = ReadFillBoundary(drawable, module.DrawSurface);
                    yield return line;
                }
            }

            internal IEnumerable<LineInformation> CollectFillLines(
                DrawModule module, IEnumerable<LineInformation> original)
            {
                if (!NativeLayerBridge.Ensure(module) || original == null ||
                    module.ActiveDrawTool != DrawModule.DrawTool.Fill)
                    return original;
                return ReadNativeFillBoundaries(module).Where(line => line != null).ToList();
            }

            internal bool TryCreateOptimizedFill(DrawModule module, Vector2 point, bool enabled, int gapTolerance)
            {
                DrawingEditCoordinator.CheckThread();
                if (!enabled || module == null || module.ActiveDrawTool != DrawModule.DrawTool.Fill || !IsFillSupported(module))
                    return false;
                if (_filling != null || _failedNativeFill != null || !NativeLayerBridge.Ensure(module)) return true;
                using var lease = DrawingEditCoordinator.TryEnter(module);
                if (lease == null) return true;
                bool completed = false;
                _filling = module;
                try
                {
                    if (module.DrawSurface == null || module.GetLineParent() == null || DrawHelpers.Instance?.FilledShape == null ||
                        !NativeLayerBridge.IsVisible(module.SelectedLayer)) return true;
                    module.DrawSurface.ForceInit();
                    var request = new FillRequest(module, gapTolerance);
                    var lines = ReadNativeFillBoundaries(module).Where(line => line != null).ToList();
                    if (request.PanelBoundary != null) lines.Add(request.PanelBoundary);
                    if (!request.IsCurrent) return true;
                    var contour = request.Solver.Solve(lines, point, request.Gap);
                    if (contour?.Count >= 3 && request.IsCurrent) {
                        Publish(request, contour);
                        completed = request.Completed;
                    }
                }
                catch (Exception ex) { UnityEngine.Debug.LogError("[咕咕插件] Vector fill: " + ex); }
                finally
                {
                    _filling = null;
                    if (module != null && ReferenceEquals(module, DrawModule.DrawModuleInstance))
                        Report(module, completed ? "填色完成" : "矢量填色未完成");
                }
                return true;
            }

            private sealed class FillRequest
            {
                internal readonly DrawModule Module;
                internal readonly NativeFillContext Context;
                internal readonly Color Color;
                internal readonly byte BrushSize;
                internal readonly double Gap;
                internal readonly VectorFillSolver Solver;
                internal readonly LineInformation PanelBoundary;
                internal bool Completed;
                internal bool IsCurrent => Context.IsCurrent();
                internal FillRequest(DrawModule module, int gap)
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
                try { NativeLayerBridge.ReportStatus(module,message); }
                catch (Exception ex) { UnityEngine.Debug.LogError("[咕咕插件] Fill feedback: "+ex); }
            }
            private void Publish(FillRequest request, List<Vector2> contour)
            {
                var module = request.Module; var context = request.Context; int nativeLayer = module.SelectedLayer;
                var parent = module.GetLineParent();
                DrawableShape shape = null; bool published = false;
                try
                {
                    shape = UnityEngine.Object.Instantiate(DrawHelpers.Instance.FilledShape);
                    var sortType = (DrawHelpers.SortLayerType)SortingLayerTypeField.GetValue(module);
                    shape.Init(request.BrushSize, request.Color,
                        module.SortOrder.GetNextSortOrder(false), DrawHelpers.GetSortingLayer(nativeLayer, false, sortType),
                        LocalOwnerProperty.GetValue(module) as string, module);
                    shape.Layer = nativeLayer;
                    shape.transform.position = Vector3.zero;
                    shape.transform.SetParent(parent);
                    Vector3 position = shape.transform.localPosition;
                    shape.transform.localPosition = new Vector3(position.x, position.y, 0);
                    if (!request.IsCurrent) return;
                    PrepareLocalMesh(shape, contour);
                    shape.SetColliderPoints(contour.ToArray());
                    module.CheckSpecialMode(shape, true);
                    shape.OutlinePolyLine.points = new List<PolylinePoint>();
                    position = shape.transform.localPosition;
                    shape.transform.localPosition = new Vector3(position.x, position.y,
                        position.z - module.SortOrder.StrokeCount(false) * 0.01f);
                    if (!request.IsCurrent) return;
                    shape.LineFillable.SetOriginalLineColor(request.Color);
                    published = true;
                    module.OnFinishDrawingCurrent(shape);
                    if (!context.IsCurrent(true)) throw new InvalidOperationException("Fill owner changed during native publication.");
                    (CreatedDrawablesField.GetValue(module) as ObservableCollection<DrawableElement>).Add(shape);
                    (DrawingToolHubField.GetValue(module) as DrawingToolHub)?.SetEraseButtons(true);
                    module.ToolSounds.PlayFillSound();
                    shape.LineFillable.SetLineSelectActive(true);
                    if (!GlobalVars.IsMobile) shape.LineFillable.OnPointerEnter();
                    request.Completed = true;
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
