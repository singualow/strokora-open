using System;
using System.Collections.Generic;
using System.Reflection;
using Clipper2Lib;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class LassoEraseBridge
    {
        private static readonly FieldInfo RendererField = ReflectionHelper.FindField(typeof(LineMultiEraser), "lineRenderer", typeof(LineRenderer));
        private static readonly FieldInfo Depth = ReflectionHelper.FindField(typeof(LineMultiEraser), "Z", typeof(int));
        private static readonly FieldInfo Blocked = ReflectionHelper.FindField(typeof(LineMultiEraser), "blocked", typeof(bool));
        private static readonly Path64 Outline = new Path64();
        private static LineMultiEraser _owner;
        private static LineRenderer _preview;
        private static bool _originalLoop;
        private static float _originalWidth;
        private static int _originalCount, _layer, _depth, _lastFrame;
        private static long _generation;
        private static Vector2 _lastScreen;
        private const double Scale = 1000000;

        public static bool BindingsReady() => RendererField != null && Depth != null && Blocked != null && SendDelete != null && ImageChanged != null && DrawingEditCoordinator.ToolHub != null;

        public static void Reset()
        {
            if (_preview != null) {
                _preview.enabled = false;
                _preview.positionCount = _originalCount;
                _preview.loop = _originalLoop;
                _preview.widthMultiplier = _originalWidth;
            }
            _owner = null;
            _preview = null;
            Outline.Clear();
        }

        public static bool Update(LineMultiEraser eraser, bool available)
        {
            var module = eraser.hostModule;
            if (_owner != null && (!ReferenceEquals(_owner, eraser) || Time.frameCount - _lastFrame > 1)) Reset();
            _lastFrame = Time.frameCount;
            if (!available || !Application.isFocused || GamePause.Paused || module == null || module.HasSubmitted ||
                module.ActiveDrawTool != DrawModule.DrawTool.MultiEraser || !ReferenceEquals(module, DrawModule.DrawModuleInstance) ||
                !module.CanDraw() || (bool)Blocked.GetValue(eraser)) {
                Reset(); return true;
            }
            bool down = DrawInput.GetPrimaryDown();
            if (_owner == null && !down) return true;
            int layer = FillBridge.VirtualLayer?.Invoke(module) ?? NativeLayerBridge.PenInputLayer(module);
            if (layer <= 0 || !DrawInput.PointerPositionScreen(out var screen)) { Reset(); return true; }
            Vector2 point;
            if (_owner == null) {
                if (!DrawModule.IsDirectlyOverDrawSurface() || !module.GetWorldCoordsIfOverDrawSurface(out point)) return true;
                Reset();
                _preview = RendererField.GetValue(eraser) as LineRenderer;
                if (_preview == null) throw new InvalidOperationException("原生套索预览线不可用");
                _originalCount = _preview.positionCount;
                _originalLoop = _preview.loop;
                _originalWidth = _preview.widthMultiplier;
                _depth = (int)Depth.GetValue(eraser);
                _preview.positionCount = 0;
                _preview.loop = true;
                _preview.widthMultiplier = _originalWidth * 0.5f;
                _owner = eraser;
                _layer = layer;
                _generation = DrawingEditCoordinator.Generation;
            } else if (LobbyFullscreenBridge.Owns(module)) {
                if (!LobbyFullscreenBridge.TrySamplePoint(module, screen, false, out point)) { Reset(); return true; }
            } else {
                var camera = Camera.main;
                if (camera == null || module.DrawSurface == null || !module.DrawSurface.IsInitialised) { Reset(); return true; }
                point = CanvasTransformBridge.MapDisplayToSource(module, camera.ScreenToWorldPoint(screen));
                if (!DrawInput.IsValidPosition(point)) { Reset(); return true; }
            }
            if (layer != _layer || _generation != DrawingEditCoordinator.Generation) { Reset(); return true; }
            bool up = DrawInput.GetPrimaryUp();
            if (!down && !up && !DrawInput.GetPrimary()) { Reset(); return true; }
            if (Outline.Count == 0 || up || (screen - _lastScreen).sqrMagnitude >= 4f) {
                var vertex = Quantize(point);
                if (Outline.Count == 0 || Outline[Outline.Count - 1] != vertex) {
                    Outline.Add(vertex);
                    _preview.positionCount = Outline.Count;
                    var display = _preview.useWorldSpace ? point : (Vector2)_preview.transform.InverseTransformPoint(point);
                    _preview.SetPosition(Outline.Count - 1, new Vector3(display.x, display.y, _depth));
                    _preview.enabled = Outline.Count >= 2;
                }
                _lastScreen = screen;
            }
            if (up) {
                try { if (Outline.Count >= 3) DeleteInside(module); }
                finally { Reset(); }
            }
            return true;
        }

        private static Point64 Quantize(Vector2 p) => new Point64(p.x * Scale, p.y * Scale);

        private static void DeleteInside(DrawModule module)
        {
            var region = Clipper.Union(new Paths64 { Outline }, FillRule.EvenOdd);
            if (region.Count == 0) return;
            var bounds = Clipper.GetBounds(region);
            if (!PressureBridge.Flush(false) || !ReferenceEquals(module, DrawModule.DrawModuleInstance) ||
                _generation != DrawingEditCoordinator.Generation) return;
            var candidates = module.GetMyDrawnElements();
            var selected = new List<DrawableElement>();
            var surface = module.DrawSurface;
            double extent = Math.Max(surface.MaxX - (double)surface.MinX, surface.MaxY - (double)surface.MinY);
            bool MayHit(ShapeRenderer shape)
            {
                if (shape == null || !shape.isActiveAndEnabled) return false;
                var renderer = shape.GetComponent<MeshRenderer>();
                if (renderer == null) return true;
                var box = renderer.bounds;
                return Math.Floor(box.min.x * Scale) <= bounds.right && Math.Ceiling(box.max.x * Scale) >= bounds.left &&
                    Math.Floor(box.min.y * Scale) <= bounds.bottom && Math.Ceiling(box.max.y * Scale) >= bounds.top;
            }
            Path64 Ring(SerializableV2[] points)
            {
                var path = new Path64(points.Length);
                foreach (var p in points) path.Add(new Point64(p.x * Scale, p.y * Scale));
                return path;
            }
            bool HitsStroke(Polyline stroke)
            {
                if (!MayHit(stroke)) return false;
                var ink = new Paths64();
                foreach (var points in FillStrokeGeometry.Read(stroke, stroke.transform.localToWorldMatrix, extent)) {
                    if (points.Length >= 3) ink.Add(Ring(points));
                }
                return LassoRegion.HitsInk(region, bounds, ink);
            }
            bool HitsDrawable(DrawableElement drawable)
            {
                if (drawable is DrawableLine line) return HitsStroke(line.PolylineRenderer);
                if (MayHit(drawable.GetGenericRenderer())) {
                    var points = FillBridge.ReadFillBoundary(drawable, surface)?.Points;
                    if (points != null && points.Length >= 3 && LassoRegion.HitsInk(region, bounds, new Paths64 { Ring(points) })) return true;
                }
                return drawable is DrawableShape shape && shape.DrawType == DrawElementT.Fill && HitsStroke(shape.OutlinePolyLine);
            }
            foreach (var item in candidates) {
                if (item == null || item.IsMarkedAsDeleted || !item.gameObject.activeInHierarchy || item.DrawType == DrawElementT.PixelArt) continue;
                if (VirtualBoard.LassoHitsDisplay(module, item, HitsDrawable) ?? HitsDrawable(item)) selected.Add(item);
            }
            DeleteSelected(module, selected, _generation);
        }
    }
}
