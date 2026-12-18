using System;
using System.Collections.Generic;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class PressureGeometry
    {
        private static PressurePolygon CreatePolygon(List<Vector2> points, int[] triangles, int startSampleIndex, int endSampleIndex)
        {
            var vertices = new Vector3[points.Count];
            for (int index = 0; index < points.Count; ++index) vertices[index] = points[index];
            return new PressurePolygon
            {
                StartSampleIndex = startSampleIndex,
                EndSampleIndex = endSampleIndex,
                Points = points,
                Vertices = vertices,
                Triangles = triangles
            };
        }

        internal static List<PressurePolygon> SplitTint(Paths64 area)
        {
            if (TrySplitRegion(area, 1, out var pieces)) return pieces;

            for (int radius = 4; radius <= 16; radius *= 4) {
                var inner = Clipper.InflatePaths(area, -radius, JoinType.Miter, EndType.Polygon);
                var clean = Clipper.InflatePaths(inner, radius, JoinType.Miter, EndType.Polygon);
                if (TrySplitRegion(clean, 1, out pieces)) return pieces;
            }
            throw new InvalidOperationException("透色轮廓无法安全分片");
        }

        internal static Paths64 TintCoverage(List<PressurePolygon> window)
        {
            var paths = new Paths64();
            void Add(Path64 ring) {
                if (!Clipper.IsPositive(ring)) ring.Reverse();
                paths.Add(ring);
            }
            foreach (var source in window) Add(ToPath64(source.Points));
            return paths.Count <= 1 ? paths : Clipper.Union(paths, FillRule.NonZero);
        }

        internal static List<PressurePolygon> TintMeshes(Paths64 area)
        {
            if (area.Count == 0) return new List<PressurePolygon>();
            if (Clipper.Triangulate(area, out var triangles, false) != TriangulateResult.success ||
                triangles.Count == 0) return SplitTint(area);

            var result = new List<PressurePolygon>();
            const int batch = ushort.MaxValue / 3;
            for (int first = 0; first < triangles.Count; first += batch) {
                int count = Math.Min(batch, triangles.Count - first);
                var points = new List<Vector2>(count * 3);
                var indices = new int[count * 3];
                for (int j = 0; j < count; ++j) {
                    var triangle = triangles[first+j];
                    if (Clipper.IsPositive(triangle)) triangle.Reverse();
                    foreach (var point in triangle) {
                        indices[points.Count] = points.Count;
                        points.Add(ToVector2(point));
                    }
                }
                result.Add(CreatePolygon(points, indices, 0, 0));
            }
            return result;
        }
    }

    internal sealed partial class PressurePreview
    {
        private List<(Rect64 Bounds, Paths64 Area)> _tintWindows;

        private List<PressurePolygon> TintWindow(int window, List<PressurePolygon> polygons)
        {
            _tintWindows ??= new List<(Rect64, Paths64)>();
            if (window < _tintWindows.Count)
                _tintWindows.RemoveRange(window, _tintWindows.Count - window);

            if (window == 0 && polygons.Count == 1) return polygons;
            if (window == 1 && _tintWindows.Count == 0) {
                var prefix = PressureGeometry.TintCoverage(_contour.Windows[0]);
                _tintWindows.Add((Clipper.GetBounds(prefix), prefix));
            }
            var area = PressureGeometry.TintCoverage(polygons);
            var bounds = Clipper.GetBounds(area);
            var previous = new Paths64();
            foreach (var entry in _tintWindows)
                if (bounds.Intersects(entry.Bounds)) previous.AddRange(entry.Area);
            _tintWindows.Add((bounds, area));
            if (previous.Count > 0)
                area = Clipper.Difference(area, previous, FillRule.NonZero);
            else if (polygons.Count == 1)
                return polygons;
            return PressureGeometry.TintMeshes(area);
        }
    }
}
