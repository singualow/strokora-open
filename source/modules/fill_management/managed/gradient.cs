using System;
using System.Collections.Generic;
using System.Linq;
using Clipper2Lib;
using Shapes;
using UnityEngine;
using Object = UnityEngine.Object;

namespace Strokora.GameBridge
{

    internal sealed class FillChoice
    {
        internal bool Gradient { get; private set; }
        internal bool Selection { get; private set; }
        internal int Editing { get; private set; } = -1;
        internal int HighlightedStop => Editing;
        internal bool PickerOpen { get; private set; }
        internal bool Dragging { get; private set; }
        internal Color Start { get; private set; }
        internal Color End { get; private set; }
        private bool _initialized;
        internal void Select(bool gradient,Color current,bool selection=false)
        {
            if (gradient && !_initialized)
            {
                Start=current;
                End=current.Equals(Color.white) ? Color.black : Color.white;
                _initialized=true;
            }

            Gradient=gradient;
            Selection=gradient && selection;
            Close();
        }
        internal void Close() { Editing=-1; PickerOpen=Dragging=false; }
        internal void Edit(int index)
        {
            if (!Gradient || Dragging || (uint)index>1) return;
            PickerOpen=true;
            Editing=index;
        }
        internal bool PickerDismissed(bool visible) => PickerOpen && !visible;
        internal bool BeginDrag(int index)
        {
            if (!Gradient || Dragging || (uint)index>1) return false;
            PickerOpen=false;
            Editing=index;
            Dragging=true;
            return true;
        }
        internal void EndDrag(Color? sample)
        {
            if (!Dragging) return;
            Dragging=false;
            if (sample.HasValue) Changed(sample.Value);
        }
        internal void Changed(Color color)
        {
            if (Editing>=0) SetStop(Editing,color);
        }
        internal void SetStop(int index,Color color)
        {
            if (index==0) Start=color;
            else End=color;

        }
    }

    internal static class GradientBands
    {
        internal static List<PressurePolygon> Build(List<Vector2> contour, Vector2 start, Vector2 end,
            Color first, Color last)
        {
            const double scale = PushGeometry.ConScale;
            const int steps = 48;
            var delta = end - start;
            double length = delta.magnitude;
            if (!(length > 0) || contour.Count < 3) return null;
            double x = delta.x / length, y = delta.y / length;
            double lo = 0, hi = length, half = 0;
            var outline = new Path64(contour.Count);
            foreach (var point in contour) {
                var p = point - start;
                double along = p.x*x + p.y*y;
                lo = Math.Min(lo, along);
                hi = Math.Max(hi, along);
                half = Math.Max(half, Math.Abs(p.y*x - p.x*y));
                outline.Add(new Point64(point.x*scale, point.y*scale));
            }
            half += .01;
            Point64 At(double a, double b) =>
                new Point64((start.x + a*x - b*y)*scale, (start.y + a*y + b*x)*scale);
            var subject = new Paths64 { outline };
            var result = new List<PressurePolygon>();
            for (int i = 0; i < steps; ++i) {
                double left = i == 0 ? lo - .01 : length*i/steps;
                double right = i == steps-1 ? hi + .01 : length*(i+1)/steps;
                var strip = new Path64 { At(left,-half), At(right,-half), At(right,half), At(left,half) };
                var area = Clipper.Intersect(subject, new Paths64 { strip }, FillRule.EvenOdd);
                if (area.Count == 0) continue;
                var color = Color.Lerp(first, last, i/(float)(steps-1));
                if (!PressureGeometry.AppendBand(area, color, result)) return null;
            }
            return result.Count == 0 ? null : result;
        }
    }

    internal static partial class PressureGeometry
    {
        internal static bool AppendBand(Paths64 area, Color color, List<PressurePolygon> output)
        {
            int start = output.Count;
            foreach (var path in area) {
                if (!Clipper.IsPositive(path) || path.Count > ConMaximumPolygonPoints) break;
                var points = ToVectors(NormalizePath(path));
                if (!TryShapesTriangulate(points, out var indices)) break;
                var piece = CreatePolygon(points, indices, 0, 1);
                piece.Tint = color;
                output.Add(piece);
            }
            if (output.Count - start == area.Count) return true;
            output.RemoveRange(start, output.Count - start);
            if (Clipper.Triangulate(area, out var triangles, false) != TriangulateResult.success) return false;
            foreach (var triangle in triangles) {
                var points = ToVectors(NormalizePath(triangle));
                if (points.Count != 3) continue;
                var piece = CreatePolygon(points, new[] { 2, 1, 0 }, 0, 1);
                piece.Tint = color;
                output.Add(piece);
            }
            return output.Count > start;
        }
    }

    internal static partial class PressureBridge
    {
        internal static void PublishGradient(DrawModule module, List<DrawableElement> shapes)
        {
            var items = DrawingEditCoordinator.Elements(module);
            var id = ++_nextGroupId;
            GroupPolygons.Add(id, shapes);
            try {
                foreach (var shape in shapes) {
                    PolygonGroups[shape] = id;
                    items.Add(shape);
                    module.OnFinishDrawingCurrent(shape);
                    module.CheckSpecialMode(shape, true);
                }
                (DrawingToolHubField.GetValue(module) as DrawingToolHub)?.SetEraseButtons(true);
                module.ToolSounds.PlayFillSound();
            }
            finally {
                if (!CommitCapturedUndo(module)) DrawingEditCoordinator.Fault(module);
            }
        }
    }

    internal static partial class FillBridge
    {
        internal static bool UsesGradient(DrawModule module) => module != null && ReferenceEquals(Adapter.GradientOwner,module);
        internal static int GradientFlags(DrawModule module) => UsesGradient(module) ? Adapter.GradientFlags : 0;
        internal static bool CanPickGradient(DrawModule m) => m != null && IsFillSupported(m) && FillToolbar.BindingsReady &&
            !m.IsPixelArt && m.SpecialMode != GameSpecialMode.PixelArt && m.SpecialMode != GameSpecialMode.Weight &&
            !GlobalVars.IsMobile && !m.HasSubmitted && !GamePause.Paused;
        internal static void LeaveBrushGradient(DrawModule module)
        {
            if (ReferenceEquals(module,Adapter.GradientOwner)) Adapter.LeaveGradient();
        }
        internal static bool PickGradient(DrawModule module,bool selection) =>
            CanPickGradient(module) && Adapter.PickGradient(module,selection);
        internal static int TickGradient(DrawModule module,bool available) =>
            UsesGradient(module) ? Adapter.TickGradient(module,available) : 0;
        internal static bool GradientInput(DrawModule module,bool available,int gap)
        {
            try { Adapter.GradientInput(module,available,gap); }
            catch (Exception error) {
                Adapter.LeaveGradient();
                UnityEngine.Debug.LogError("[咕咕插件] Gradient: "+error);
                NativeLayerBridge.ReportStatus(module,"渐变填色未完成");
            }
            return true;
        }

        private sealed partial class GameDrawingAdapter
        {
            private readonly FillChoice _choice = new();
            private readonly FillToolbar _toolbar = new();
            internal DrawModule GradientOwner { get; private set; }
            internal int GradientFlags => _choice.Selection ? 1536 : 512;
            private long _gradientGeneration;
            private NativeFillContext _gradientContext;
            private Vector2 _start, _end;
            private List<Vector2> _region;
            private Polygon _preview;

            private static float Unit(DrawModule m) => (m.DrawSurface.MaxX-m.DrawSurface.MinX)/1000f;
            private static Polygon CreatePreview(DrawModule m)
            {
                var go=new GameObject("Strokora Gradient");
                try
                {
                    var parent=m.GetLineParent();
                    go.layer=parent.gameObject.layer;

                    go.transform.position=new Vector3(0,0,parent.position.z);
                    go.transform.SetParent(parent,true);
                    var renderer=go.AddComponent<Polygon>();
                    renderer.SortingLayerID=DrawHelpers.GetSortingLayer(m.SelectedLayer,false,
                        (DrawHelpers.SortLayerType)SortingLayerTypeField.GetValue(m));
                    renderer.SortingOrder=32764;
                    return renderer;
                }
                catch { Object.Destroy(go); throw; }
            }

            internal bool PickGradient(DrawModule module,bool selection)
            {
                LeaveGradient();
                _choice.Select(true,module.GetActiveColorToUse(),selection);
                GradientOwner = module;
                _gradientGeneration = DrawingEditCoordinator.Generation;
                Report(module,selection ? "按住拖动圈选，松开后在选区内拖动渐变" : "在封闭区域内按住并拖动渐变");
                return true;
            }

            private void CancelGradient()
            {
                if (_preview != null) {
                    _preview.gameObject.SetActive(false);
                    Object.Destroy(_preview.gameObject);
                }
                _preview = null;
                _gradientContext = null;
                _region = null;
            }

            internal void LeaveGradient()
            {
                GradientOwner = null;
                CancelGradient();
                ClearSelection();
                _toolbar.Reset();
                _choice.Select(false,default);
            }

            private bool CurrentGradient(DrawModule m) => CanPickGradient(m) && Application.isFocused &&
                m.ActiveDrawTool == DrawModule.DrawTool.Brush && DrawingEditCoordinator.Observe(m) &&
                _gradientGeneration == DrawingEditCoordinator.Generation && !ReconnectDrawingBridge.BlocksDrawingInput(m);

            internal int TickGradient(DrawModule m,bool available)
            {
                if (!CurrentGradient(m) || !_toolbar.Update(m,_choice)) {
                    LeaveGradient();
                    return 0;
                }
                if (!available || _gradientContext != null && !_gradientContext.IsCurrent()) CancelGradient();
                if (_selectionContext != null && (!_selectionContext.IsCurrent() || !available && _tracing))
                    ClearSelection();
                if (_contour != null) _previewOutline?.Show(_outline,true);
                return _toolbar.ReadHint();
            }

            private void BeginGradient(DrawModule m,Vector2 point,List<Vector2> contour)
            {
                if (contour == null || contour.Count < 3) {
                    Report(m,"没有可填色的区域");
                    return;
                }
                _start = _end = point;
                _region = contour;
                _gradientContext = new NativeFillContext(m);
                _preview = CreatePreview(m);
                PrepareLocalMesh(_preview,contour);
                _preview.gameObject.SetActive(false);
            }

            internal void GradientInput(DrawModule m,bool available,int gap)
            {
                if (!available || !CurrentGradient(m) || !m.CanDraw() || DrawingEditCoordinator.IsBusy ||
                    _choice.Dragging || _choice.PickerOpen || DrawInput.GetSecondaryDown()) {
                    CancelGradient();
                    if (_tracing || DrawInput.GetSecondaryDown()) ClearSelection();
                    return;
                }
                if (_selectionContext != null && !_selectionContext.IsCurrent()) ClearSelection();
                if (_tracing) { TraceSelection(m); return; }
                if (_gradientContext == null) {
                    if (!DrawInput.GetPrimaryDown() || !DrawModule.IsDirectlyOverDrawSurface() ||
                        !m.GetWorldCoordsIfOverDrawSurface(out var point) || !NativeLayerBridge.Ensure(m) ||
                        !NativeLayerBridge.IsVisible(m.SelectedLayer)) return;
                    m.DrawSurface.ForceInit();
                    if (_choice.Selection) { SelectionPress(m,point); return; }
                    var request = new FillRequest(m,gap);
                    var lines = ReadNativeFillBoundaries(m).Where(line=>line!=null).ToList();
                    if (request.PanelBoundary != null) lines.Add(request.PanelBoundary);
                    var contour = request.Solver.Solve(lines,point,request.Gap);
                    if (request.IsCurrent) BeginGradient(m,point,contour);
                    return;
                }
                if (!_gradientContext.IsCurrent()) { CancelGradient(); return; }
                if (m.GetWorldCoordsIfOverDrawSurface(out var current)) _end = current;
                bool valid = Vector2.Distance(_start,_end) >= Unit(m)*2;
                _preview.gameObject.SetActive(valid);
                if (valid) {
                    _preview.UseFill = true;
                    _preview.Fill = GradientFill.Linear(_start,_end,_choice.Start,_choice.End);
                    _preview.FillLinearEnd = _end;
                }
                if (!DrawInput.GetPrimaryUp() && DrawInput.GetPrimary()) return;
                try {
                    if (!valid) { Report(m,"渐变填色需要按住并拖动"); return; }
                    using var lease = DrawingEditCoordinator.TryEnter(m);
                    if (lease == null) return;
                    var parts = GradientBands.Build(_region,_start,_end,_choice.Start,_choice.End);
                    if (parts == null || !_gradientContext.IsCurrent()) {
                        Report(m,"渐变填色未完成");
                        return;
                    }
                    PublishBands(m,parts);
                    ClearSelection();
                }
                finally { CancelGradient(); }
            }

            private void PublishBands(DrawModule m,List<PressurePolygon> parts)
            {
                var group = new List<DrawableElement>(parts.Count);
                var parent = m.GetLineParent();
                int layer = m.SelectedLayer;
                int sorting = DrawHelpers.GetSortingLayer(layer,false,(DrawHelpers.SortLayerType)SortingLayerTypeField.GetValue(m));
                int order = m.SortOrder.GetNextSortOrder(false);
                var owner = LocalOwnerProperty.GetValue(m) as string;
                var items = DrawingEditCoordinator.Elements(m);
                try {
                    foreach (var part in parts) {
                        var shape = Object.Instantiate(DrawHelpers.Instance.FilledShape);
                        group.Add(shape);
                        shape.Init((byte)DrawModule.BrushSize.Value,part.Tint.Value,order,sorting,owner,m);
                        shape.Layer = layer;
                        shape.transform.position = new Vector3(0,0,parent.position.z);
                        shape.transform.SetParent(parent,true);
                        PressurePolygonMesh.Prepare(shape.Polygon,part);
                        shape.SetColliderPoints(part.Points.ToArray());
                        PressureBridge.FinishBrushShape(shape);
                        shape.LineFillable.SetOriginalLineColor(part.Tint.Value);
                        if (m is ComicDrawModule && parent.GetComponentInParent<ComicPanel>() is ComicPanel panel)
                            shape.SetMaskMaterial(panel.PanelNumberFromOne,LineMaskMaterialDictionary.MaskType.InsideMaskable);
                    }
                    if (_gradientContext.IsCurrent()) PressureBridge.PublishGradient(m,group);
                }
                finally {
                    foreach (var shape in group)
                        if (shape != null && !items.Contains(shape)) Object.Destroy(shape.gameObject);
                }
            }
        }
    }
}
