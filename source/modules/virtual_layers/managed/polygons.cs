using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static class LayerPolygons
    {
        private const int ConMaximumMergedPoints = 64;

        internal static List<DrawingPoint[]> MergeTriangles(DrawingPoint[] points, DrawingPoint[] rendered,
            IReadOnlyList<int> triangles, CancellationToken cancellation)
        {
            if (triangles.Count == 0)
                throw new InvalidOperationException("Polygon partition produced no coverage.");

            var pieces = new SortedDictionary<int, List<int>>();
            var edges = new Dictionary<(int, int), HashSet<int>>();
            var pending = new Queue<(int, int)>();
            (int, int) Edge(int a, int b) => a < b ? (a, b) : (b, a);
            void Register(int id, List<int> polygon, bool add)
            {
                for (int i = 0; i < polygon.Count; ++i)
                {
                    var edge = Edge(polygon[i], polygon[(i + 1) % polygon.Count]);
                    if (add)
                    {
                        if (!edges.TryGetValue(edge, out var owners))
                            edges.Add(edge, owners = new HashSet<int>());
                        owners.Add(id);
                        if (owners.Count == 2) pending.Enqueue(edge);
                    }
                    else if (edges.TryGetValue(edge, out var owners))
                    {
                        owners.Remove(id);
                        if (owners.Count == 0) edges.Remove(edge);
                    }
                }
            }
            for (int i = 0; i < triangles.Count; i += 3)
            {
                cancellation.ThrowIfCancellationRequested();
                var polygon = new List<int> {triangles[i], triangles[i + 1], triangles[i + 2]};
                pieces.Add(i, polygon);
                Register(i, polygon, true);
            }
            while (pending.Count != 0)
            {
                cancellation.ThrowIfCancellationRequested();
                var edge = pending.Dequeue();
                if (!edges.TryGetValue(edge, out var owners) || owners.Count != 2) continue;
                int first = owners.Min(), second = owners.Max();
                var a = pieces[first]; var b = pieces[second];
                if (a.Count + b.Count - 2 > ConMaximumMergedPoints) continue;
                var merged = Join(a, b, edge.Item1, edge.Item2);
                if (merged == null || !CanMerge(merged, rendered)) continue;
                Register(first, a, false); Register(second, b, false);
                pieces[first] = merged; pieces.Remove(second);
                Register(first, merged, true);
            }
            var result = new List<DrawingPoint[]>(pieces.Count);
            foreach (var polygon in pieces.Values)
            {
                result.Add(polygon.Select(index => points[index]).ToArray());
            }
            return result;
        }

        private static List<int> Join(List<int> a, List<int> b, int u, int v)
        {
            int first = -1, second = -1;
            for (int i = 0; i < a.Count; ++i)
                if (a[i] == u && a[(i + 1) % a.Count] == v || a[i] == v && a[(i + 1) % a.Count] == u)
                { first = i; u = a[i]; v = a[(i + 1) % a.Count]; break; }
            for (int i = 0; i < b.Count; ++i)
                if (b[i] == v && b[(i + 1) % b.Count] == u) { second = i; break; }
            if (first < 0 || second < 0) return null;
            var result = new List<int>(a.Count + b.Count - 2);
            for (int i = 1; i <= a.Count; ++i) result.Add(a[(first + i) % a.Count]);
            for (int i = 2; i < b.Count; ++i) result.Add(b[(second + i) % b.Count]);
            return result;
        }

        private static bool CanMerge(List<int> polygon, DrawingPoint[] points)
        {
            if (polygon.Count > ConMaximumMergedPoints) return false;
            var unique = new HashSet<(float, float)>();
            float signedArea = 0;
            double expected = 0;
            var origin = points[polygon[0]];
            for (int i = 0; i < polygon.Count; ++i)
            {
                var a = points[polygon[i]];
                var b = points[polygon[(i + 1) % polygon.Count]];
                double x = (double)b.x - a.x, y = (double)b.y - a.y;
                if (!(x * x + y * y >= 1e-12) || !unique.Add((a.x, a.y))) return false;
                signedArea += (b.x - a.x) * (b.y + a.y);
                expected += ((double)a.x - origin.x) * ((double)b.y - origin.y) -
                    ((double)b.x - origin.x) * ((double)a.y - origin.y);
            }
            if (signedArea == 0 || double.IsNaN(expected)) return false;
            int winding = signedArea > 0 ? 1 : -1;
            var remaining = new List<int>(polygon);
            double covered = 0;
            while (remaining.Count > 3)
            {
                int count = remaining.Count;
                var reflex = new bool[count];
                for (int i = 0; i < count; ++i)
                {
                    float turn = Turn(points[remaining[(i + count - 1) % count]],
                        points[remaining[i]], points[remaining[(i + 1) % count]]);
                    reflex[i] = float.IsNaN(turn) || winding * turn >= -0.001f;
                }
                bool removed = false;
                for (int i = 0; i < count; ++i)
                {
                    if (reflex[i]) continue;
                    int previous = (i + count - 1) % count, next = (i + 1) % count;
                    var a = points[remaining[next]]; var b = points[remaining[i]]; var c = points[remaining[previous]];
                    bool ear = true;
                    for (int j = 0; j < count; ++j)
                    {
                        if (j == i || j == previous || j == next || !reflex[j]) continue;
                        var p = points[remaining[j]];
                        float ab = Side(a, b, p), bc = Side(b, c, p), ca = Side(c, a, p);
                        bool first = ab < 0, second = bc < 0;
                        if (float.IsNaN(ab) || float.IsNaN(bc) || float.IsNaN(ca) ||
                            first == second && second == (ca < winding * -0.0001f))
                        { ear = false; break; }
                    }
                    if (!ear) continue;
                    covered += TriangleArea(a, b, c);
                    remaining.RemoveAt(i); removed = true; break;
                }
                if (!removed) return false;
            }
            double finalArea = TriangleArea(points[remaining[0]], points[remaining[1]], points[remaining[2]]);
            if (!(finalArea > 1e-12)) return false;
            covered += finalArea;
            return Math.Abs(covered - Math.Abs(expected)) <= Math.Max(1e-12, Math.Abs(expected) * 1e-9);
        }

        private static (float X, float Y) Direction(DrawingPoint a, DrawingPoint b)
        {
            float x = b.x - a.x, y = b.y - a.y;
            float length = (float)Math.Sqrt(x * x + y * y);
            if (!(length > 0.000001f)) return (float.NaN, float.NaN);
            return (x / length, y / length);
        }
        private static float Turn(DrawingPoint a, DrawingPoint b, DrawingPoint c)
        {
            var u = Direction(a, b); var v = Direction(b, c);
            return u.X * v.Y - u.Y * v.X;
        }
        private static float Side(DrawingPoint a, DrawingPoint b, DrawingPoint p)
        {
            var u = Direction(a, b); var v = Direction(a, p);
            return u.X * v.Y - u.Y * v.X;
        }
        private static double TriangleArea(DrawingPoint a, DrawingPoint b, DrawingPoint c) =>
            Math.Abs(((double)b.x - a.x) * ((double)c.y - a.y) - ((double)b.y - a.y) * ((double)c.x - a.x));
    }
}
