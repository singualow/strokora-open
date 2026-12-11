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

    internal sealed class PressurePreview : IDisposable
    {
        private readonly DrawableLine _line;
        private readonly Polyline _source;
        private readonly Material _panelMaterial;
        private readonly PressureJoinStyle _join;
        private readonly bool _enabled, _start, _end, _gap, _nativeStroke;
        private PressurePreviewUpdate _update;
        private Func<PressurePolygon, List<PressurePolygon>> _clip;
        private readonly List<PressureSample> _raw = new List<PressureSample>();
        private readonly List<int> _indices = new List<int>();
        private readonly List<List<Polygon>> _visuals = new List<List<Polygon>>();
        private PressureContour _contour;
        private GameObject _root;
        private int _dirty, _predictedTail;
        private float _thickness, _maximumRadius;
        private bool _disposed;
        private float _opacity = 1f;
        private bool _liveNative;

        internal PressurePreview(DrawableLine line, PressureJoinStyle join, bool start, bool end, bool gap,
            bool nativeStroke = false)
        {
            _line = line; _source = line.PolylineRenderer;
            if (DrawModule.DrawModuleInstance is ComicDrawModule && line.transform.parent != null &&
                line.transform.parent.GetComponentInParent<ComicPanel>() is ComicPanel panel)
                _panelMaterial = LineMaskMaterialDictionary.GetPolygonMaterial(panel.PanelNumberFromOne,
                    LineMaskMaterialDictionary.MaskType.InsideMaskable);
            _join = join;
            _enabled = _source != null && _source.enabled;
            _start = start; _end = end; _gap = gap;
            _nativeStroke = nativeStroke;
            if (!nativeStroke)
            {
                _update = line.gameObject.AddComponent<PressurePreviewUpdate>();
                _update.Owner = this;
            }
        }

        internal bool Failed { get; private set; }
        internal bool IsClipped => _clip != null;
        internal bool UsesNativeSamples => _nativeStroke && _liveNative;
        internal PressureContour Contour => _contour;
        internal void Invalidate(int first) => _dirty = Math.Min(_dirty, Math.Max(0, first));

        internal void ConfigureLive(float opacity, Func<PressurePolygon, List<PressurePolygon>> projector)
        {
            _opacity = opacity;
            _clip = projector;
            _liveNative = true;
            if (_update == null)
            {
                _update = _line.gameObject.AddComponent<PressurePreviewUpdate>();
                _update.Owner = this;
            }
            _source.enabled = !IsClipped && opacity == 1f && _enabled;
        }

        private void Sync(IReadOnlyCollection<float> pressureTail, int brush, float chordError)
        {
            if (_disposed || _line == null || _source == null ||
                !ReferenceEquals(_source, _line.PolylineRenderer) || _source.Closed ||
                _source.Geometry != PolylineGeometry.Flat2D || _source.ThicknessSpace != ThicknessSpace.Meters)
                throw new InvalidOperationException("Pressure preview renderer changed.");
            int count = _source.Count;
            int last = count - 1;
            bool straight = _nativeStroke && StraightLineBridge.OwnsStroke(_line);
            if (straight && count >= 2) {
                count = 2;
                if (_raw.Count > 0 && !_raw[_raw.Count - 1].Point.Equals((Vector2)_source[last].point))
                    Invalidate(1);
            }
            if (count < _indices.Count || !Finite(_source.Thickness) || _source.Thickness <= 0)
                throw new InvalidOperationException("Pressure preview samples changed.");
            if (_source.Thickness != _thickness) {
                _thickness = _source.Thickness;
                Invalidate(0);
            }
            if (_dirty == int.MaxValue && count == _indices.Count)
                return;
            _contour ??= new PressureContour(_join, chordError, _start, _end, _gap, _nativeStroke);

            int first = Math.Min(_dirty, _indices.Count);
            if (first > 0) --first;
            while (first > 0 && first < _indices.Count && _indices[first] == _indices[first - 1]) --first;
            int sample = first < _indices.Count ? _indices[first] : _raw.Count;
            _raw.RemoveRange(sample, _raw.Count - sample);
            _indices.RemoveRange(first, _indices.Count - first);
            for (int index = first; index < count; ++index) {
                var point = straight
                    ? StraightLineGeometry.UseBrushThickness(_source[index == 0 ? 0 : last])
                    : _source[index];
                if (!Finite(point.point.x) || !Finite(point.point.y) || !Finite(point.thickness) ||
                    _nativeStroke && point.thickness < 0)
                    throw new InvalidOperationException("Pressure preview contains an invalid sample.");
                var value = PressureSample.FromPreview((Vector2)point.point, _source.Thickness, point.thickness);
                _maximumRadius = Math.Max(_maximumRadius, value.HalfWidth);
                if (_raw.Count > 0 && (_nativeStroke
                    ? _raw[_raw.Count - 1].Point.x == value.Point.x && _raw[_raw.Count - 1].Point.y == value.Point.y
                    : (_raw[_raw.Count - 1].Point - value.Point).sqrMagnitude <= 0.0000000001f))
                {
                    if (!_nativeStroke || value.HalfWidth > _raw[_raw.Count - 1].HalfWidth)
                        _raw[_raw.Count - 1] = value;
                }
                else _raw.Add(value);
                _indices.Add(_raw.Count - 1);
            }

            int tailStart = Math.Max(0, _raw.Count - PressureGeometry.ConEndTaperMinimumSamples);
            int changed = Math.Min(sample, Math.Min(_predictedTail, tailStart));
            var prepared = _raw.GetRange(changed, _raw.Count - changed);
            if (_end && _raw.Count >= PressureGeometry.ConEndTaperMinimumSamples) {
                var tail = PressureGeometry.PredictEndWidths(
                    _raw.GetRange(tailStart, _raw.Count - tailStart), new List<float>(pressureTail),
                    0, _source.Thickness, brush);
                for (int index = 0; index < tail.Count; ++index)
                    prepared[tailStart - changed + index] = tail[index];
            }
            var cached = _contour.Samples;
            bool same = cached.Count == _raw.Count;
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
                if (_contour == null || _contour.Samples.Count < 2) {
                    foreach (var window in _visuals)
                        foreach (var visual in window) visual.enabled = false;
                    _source.enabled = !IsClipped && _opacity == 1f && _enabled;
                    return;
                }
                int first = _contour.Rebuild();
                for (int window = first; window < _contour.Windows.Count; ++window) {
                    while (_visuals.Count <= window) _visuals.Add(new List<Polygon>());
                    var visuals = _visuals[window];
                    var polygons = _contour.Windows[window];
                    int used = 0;
                    void Show(PressurePolygon piece)
                    {
                        if (used == visuals.Count)
                            visuals.Add(CreateVisual());
                        var visual = visuals[used++];
                        PressurePolygonMesh.Prepare(visual, piece);
                        visual.enabled = true;
                    }
                    foreach (var polygon in polygons)
                    {
                        if (!IsClipped)
                            Show(polygon);
                        else
                            foreach (var piece in _clip(polygon))
                                Show(piece);
                    }
                    for (int index = used; index < visuals.Count; ++index)
                        visuals[index].enabled = false;
                }
                for (int window = _contour.Windows.Count; window < _visuals.Count; ++window)
                    foreach (var visual in _visuals[window]) visual.enabled = false;
                _source.enabled = false;
            }
            catch (Exception exception) {
                Failed = true;
                Dispose(!IsClipped);
                Debug.LogError("[咕咕插件] Stroke preview failed: " + exception);
            }
        }

        internal PressureGeometryInput Freeze(IReadOnlyCollection<float> pressureTail, int brush, float chordError)
        {
            if (_nativeStroke && !_liveNative)
            {
                Sync(pressureTail, brush, chordError);
                return _contour?.Freeze();
            }
            Render(pressureTail, brush, chordError);
            return Failed ? null : _contour?.Freeze();
        }

        internal void Hold()
        {
            if (_update != null) _update.Owner = null;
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
            if (_panelMaterial != null) polygon.SetMaterialOverride(_panelMaterial);
            var color = polygon.Color;
            color.a *= _opacity;
            polygon.Color = color;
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

        public void Dispose() => Dispose(true);

        internal void Dispose(bool restoreSource)
        {
            if (_disposed) return;
            _disposed = true;
            if (_update != null) {
                _update.Owner = null;
                UnityEngine.Object.Destroy(_update);
            }
            if (restoreSource && _source != null) _source.enabled = _enabled;
            if (_root != null) {
                _root.SetActive(false);
                UnityEngine.Object.Destroy(_root);
            }
            _visuals.Clear();
        }

        private static bool Finite(float value) => !float.IsNaN(value) && !float.IsInfinity(value);
    }
}
