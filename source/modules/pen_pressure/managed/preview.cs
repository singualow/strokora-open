using System;
using System.Collections.Generic;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{

    internal sealed class PressurePreviewUpdate : MonoBehaviour
    {
        internal PressurePreview Owner;
        private void LateUpdate()
        {
            if (Owner != null) PressureBridge.RenderPreview(Owner);
        }
    }

    internal sealed partial class PressurePreview : IDisposable
    {
        private readonly DrawableLine _line;
        private readonly Polyline _source;
        private readonly Material _panelMaterial;
        private readonly PressureJoinStyle _join;
        private readonly bool _enabled, _start, _end, _gap;
        private readonly PressurePreviewUpdate _update;
        private readonly List<PressureSample> _raw = new List<PressureSample>();
        private readonly List<int> _indices = new List<int>();
        private readonly List<List<Polygon>> _visuals = new List<List<Polygon>>();
        private PressureContour _contour;
        private GameObject _root;
        private int _dirty, _predictedTail;
        private float _thickness, _maximumRadius;
        private bool _disposed;

        internal readonly BrushStyle Style;
        private readonly List<float> _speeds;
        private readonly bool _pen;
        private long _clock;

        internal PressurePreview(DrawableLine line, PressureJoinStyle join, bool start, bool end, bool gap, BrushStyle style)
        {
            Style = style;
            if (style.Kind == BrushKind.Ink) {
                _speeds = new List<float>();
                _clock = System.Diagnostics.Stopwatch.GetTimestamp();
                _pen = UnityEngine.InputSystem.Pen.current?.tip.isPressed == true;
            }
            _line = line; _source = line.PolylineRenderer;
            if (DrawModule.DrawModuleInstance is ComicDrawModule && line.transform.parent != null &&
                line.transform.parent.GetComponentInParent<ComicPanel>() is ComicPanel panel)
                _panelMaterial = LineMaskMaterialDictionary.GetPolygonMaterial(panel.PanelNumberFromOne,
                    LineMaskMaterialDictionary.MaskType.InsideMaskable);
            _join = join;
            _enabled = _source != null && _source.enabled;
            _start = start; _end = end; _gap = gap;
            _update = line.gameObject.AddComponent<PressurePreviewUpdate>();
            _update.Owner = this;
        }

        internal bool Failed { get; private set; }
        internal void Invalidate(int first) => _dirty = Math.Min(_dirty, Math.Max(0, first));

        private void Sync(IReadOnlyCollection<float> pressureTail, int brush, float chordError)
        {
            if (_disposed || _line == null || _source == null ||
                !ReferenceEquals(_source, _line.PolylineRenderer) || _source.Closed ||
                _source.Geometry != PolylineGeometry.Flat2D || _source.ThicknessSpace != ThicknessSpace.Meters)
                throw new InvalidOperationException("Pressure preview renderer changed.");
            int count = _source.Count;
            if (count < _indices.Count || !Finite(_source.Thickness) || _source.Thickness <= 0)
                throw new InvalidOperationException("Pressure preview samples changed.");
            if (_source.Thickness != _thickness) {
                _thickness = _source.Thickness;
                Invalidate(0);
            }
            if (_dirty == int.MaxValue && count == _indices.Count)
                return;
            if (_speeds != null && count > _speeds.Count) {
                long now = System.Diagnostics.Stopwatch.GetTimestamp();
                float seconds = Math.Max(.001f, (float)(now-_clock)/System.Diagnostics.Stopwatch.Frequency);
                float frequency = (count-_speeds.Count) / seconds;
                _clock = now;
                while (_speeds.Count < count) {
                    int i = _speeds.Count;
                    float speed = i == 0 ? 0 : Vector2.Distance(_source[i].point,_source[i-1].point) * frequency;
                    if (i > 0) speed = Mathf.Lerp(speed,_speeds[i-1],Style.A*.009f);
                    _speeds.Add(speed);
                }
            }
            _contour ??= new PressureContour(_join, chordError, _start, _end, _gap, Style);

            int first = Math.Min(_dirty, _indices.Count);
            if (first > 0) --first;
            while (first > 0 && first < _indices.Count && _indices[first] == _indices[first - 1]) --first;
            int sample = first < _indices.Count ? _indices[first] : _raw.Count;
            _raw.RemoveRange(sample, _raw.Count - sample);
            _indices.RemoveRange(first, _indices.Count - first);
            for (int index = first; index < count; ++index) {
                var point = _source[index];
                if (!Finite(point.point.x) || !Finite(point.point.y) || !Finite(point.thickness))
                    throw new InvalidOperationException("Pressure preview contains an invalid sample.");
                var value = PressureSample.FromPreview((Vector2)point.point, _source.Thickness, point.thickness);
                if (Style.Draws)
                    value = new PressureSample(value.Point, Style.Width(value.HalfWidth, _speeds?[index] ?? 0f, _pen));
                _maximumRadius = Math.Max(_maximumRadius, value.HalfWidth);
                if (_raw.Count > 0 && (_raw[_raw.Count - 1].Point - value.Point).sqrMagnitude <= 0.0000000001f)
                    _raw[_raw.Count - 1] = value;
                else _raw.Add(value);
                _indices.Add(_raw.Count - 1);
            }

            int tailStart = Style.Tapered ? Style.TaperStart(_raw, _source.Thickness) :
                Math.Max(0, _raw.Count - PressureGeometry.ConEndTaperMinimumSamples);
            int changed = Math.Min(sample, Math.Min(_predictedTail, tailStart));

            if (Style.Tapered && changed < BrushStyle.ConTaperLimit) changed = 0;
            var prepared = _raw.GetRange(changed, _raw.Count - changed);
            Style.ApplyTaper(prepared,changed,_source.Thickness);
            if (_end && !Style.Draws && _raw.Count >= PressureGeometry.ConEndTaperMinimumSamples) {
                var tail = PressureGeometry.PredictEndWidths(
                    _raw.GetRange(tailStart, _raw.Count - tailStart), new List<float>(pressureTail),
                    0, _source.Thickness, brush);
                for (int index = 0; index < tail.Count; ++index)
                    prepared[tailStart - changed + index] = tail[index];
            }
            var cached = _contour.Samples;
            bool same = cached.Count == changed + prepared.Count;
            for (int index = 0; same && index < prepared.Count; ++index) {
                var previous = cached[changed + index];
                var current = prepared[index];
                same = previous.Point.x == current.Point.x && previous.Point.y == current.Point.y &&
                    previous.HalfWidth == current.HalfWidth;
            }
            if (!same)
                _contour.ReplaceTail(changed, prepared, _maximumRadius);
            _predictedTail = tailStart;
            _dirty = int.MaxValue;
        }

        internal void Render(IReadOnlyCollection<float> pressureTail, int brush, float chordError)
        {
            if (Failed || _disposed) return;
            try {
                Sync(pressureTail, brush, chordError);
                if (Style.NoInk || _spray != null) {
                    if (_spray != null) RenderSpray();
                    _source.enabled = false;
                    return;
                }
                if (_contour == null || _contour.Samples.Count < 2) {
                    foreach (var window in _visuals)
                        foreach (var visual in window) visual.enabled = false;
                    _source.enabled = _enabled;
                    return;
                }
                int first = _contour.Rebuild();
                for (int window = first; window < _contour.Windows.Count; ++window) {
                    while (_visuals.Count <= window) _visuals.Add(new List<Polygon>());
                    var visuals = _visuals[window];
                    var polygons = _contour.Windows[window];
                    if (Style.Tint) polygons = TintWindow(window, polygons);
                    for (int index = 0; index < polygons.Count; ++index) {
                        if (index == visuals.Count) visuals.Add(CreateVisual());
                        var visual = visuals[index];
                        PressurePolygonMesh.Prepare(visual, polygons[index], Style.Tint);
                        visual.enabled = true;
                    }
                    for (int index = polygons.Count; index < visuals.Count; ++index) visuals[index].enabled = false;
                }
                for (int window = _contour.Windows.Count; window < _visuals.Count; ++window)
                    foreach (var visual in _visuals[window]) visual.enabled = false;
                _source.enabled = false;
            }
            catch (Exception exception) {
                Failed = true;
                Dispose();
                Debug.LogError("[咕咕插件] Pressure preview returned to the native line: " + exception);
            }
        }

        internal List<PressurePolygon> Finish(IReadOnlyCollection<float> pressureTail, int brush, float chordError)
        {
            Sync(pressureTail, brush, chordError);
            if (_spray != null) {
                RenderSpray();
                return new SprayJob(_spray).Compute(System.Threading.CancellationToken.None);
            }
            if (_contour == null || _contour.Samples.Count == 0) return null;
            if (_contour.Samples.Count == 1)
                return Style.CanStamp ? PressureGeometry.Stamp(_contour.Samples[0], Style, chordError) : null;
            _contour.Rebuild();
            var result = new List<PressurePolygon>();
            foreach (var window in _contour.Windows) result.AddRange(window);
            if (result.Count == 0 || result[result.Count - 1].EndSampleIndex != _contour.Samples.Count - 1)
                throw new InvalidOperationException("Incomplete pressure stroke.");
            return result;
        }

        private Polygon CreateVisual()
        {
            if (_root == null) {
                _root = new GameObject("咕咕插件 Pressure Preview");
                _root.hideFlags = HideFlags.DontSave;
                _root.layer = _line.gameObject.layer;
                _root.transform.SetParent(_line.transform, false);
            }
            var part = new GameObject("Contour");
            part.hideFlags = HideFlags.DontSave;
            part.layer = _line.gameObject.layer;
            part.transform.SetParent(_root.transform, false);
            var polygon = part.AddComponent<Polygon>();
            polygon.enabled = false;
            polygon.UseFill = false;
            CopyAppearance(polygon);
            if (Style.Tint) {
                var tint = polygon.Color;
                tint.a *= Style.D * .01f;
                polygon.Color = tint;
            }
            if (_panelMaterial != null) polygon.SetMaterialOverride(_panelMaterial);
            return polygon;
        }

        internal void CopyAppearance(ShapeRenderer destination)
        {
            destination.Color = _source.Color;
            destination.BlendMode = _source.BlendMode;
            destination.ScaleMode = _source.ScaleMode;
            destination.SortingLayerID = _source.SortingLayerID;
            destination.SortingOrder = _source.SortingOrder;
            destination.RenderQueue = _source.RenderQueue;
            destination.ZTest = _source.ZTest;
            destination.ZOffsetFactor = _source.ZOffsetFactor;
            destination.ZOffsetUnits = _source.ZOffsetUnits;
            destination.ColorMask = _source.ColorMask;
            destination.StencilComp = _source.StencilComp;
            destination.StencilOpPass = _source.StencilOpPass;
            destination.StencilRefID = _source.StencilRefID;
            destination.StencilReadMask = _source.StencilReadMask;
            destination.StencilWriteMask = _source.StencilWriteMask;
        }

        public void Dispose()
        {
            if (_disposed) return;
            _disposed = true;
            if (_update != null) {
                _update.Owner = null;
                UnityEngine.Object.Destroy(_update);
            }
            if (_source != null) _source.enabled = _enabled;
            if (_root != null) {
                _root.SetActive(false);
                UnityEngine.Object.Destroy(_root);
            }
            _visuals.Clear();
        }

        private static bool Finite(float value) => !float.IsNaN(value) && !float.IsInfinity(value);
    }

    internal sealed class PressureContour
    {
        private readonly List<PressureSample> _samples = new List<PressureSample>();
        private readonly List<List<PressurePolygon>> _windows = new List<List<PressurePolygon>>();
        private readonly PressureJoinStyle _join;
        private readonly float _chordError;
        private readonly bool _start, _end, _gap;
        private int _dirtyWindow, _endReach;

        private readonly BrushStyle _style;
        internal PressureContour(PressureJoinStyle join, float chordError, bool start, bool end, bool gap, BrushStyle style)
        { _style = style; _join = join; _chordError = chordError; _start = start; _end = end; _gap = gap; }

        internal IReadOnlyList<List<PressurePolygon>> Windows => _windows;
        internal IReadOnlyList<PressureSample> Samples => _samples;

        internal void ReplaceTail(int first, IReadOnlyList<PressureSample> tail, float maximumRadius)
        {

            int affected = Math.Max(0, Math.Min(first, _endReach) - 2);
            _dirtyWindow = Math.Min(_dirtyWindow, affected / PressureGeometry.ConWindowStep);
            _samples.RemoveRange(first, _samples.Count - first);
            for (int index = 0; index < tail.Count; ++index) _samples.Add(tail[index]);
            _endReach = Math.Max(0, _samples.Count - 1);
            float reach = 0;
            while (_endReach > 0 && reach <= maximumRadius) {
                reach += Vector2.Distance(_samples[_endReach].Point, _samples[_endReach - 1].Point);
                --_endReach;
            }
        }

        internal int Rebuild()
        {
            int first = _dirtyWindow;
            if (first < _windows.Count) _windows.RemoveRange(first, _windows.Count - first);
            for (int start = first * PressureGeometry.ConWindowStep; start < _samples.Count - 1;
                 start += PressureGeometry.ConWindowStep) {
                var window = PressureGeometry.CreateWindow(_samples, start, _join, _chordError, _start, _end, _gap, _style);
                if (window.Count == 0) throw new InvalidOperationException("Pressure preview contains an empty window.");
                _windows.Add(window);
            }
            _dirtyWindow = _windows.Count;
            return first;
        }

    }
}
