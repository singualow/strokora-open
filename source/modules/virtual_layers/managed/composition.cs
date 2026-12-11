using System;
using System.Collections.Generic;
using System.Linq;
using System.IO;
using System.Runtime.CompilerServices;
using System.Threading;
using Clipper2Lib;
using Strokora.Drawing.Core;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class VirtualComposition
    {
        internal sealed class Piece
        {
            internal DrawingElement Line;
            internal int Source, Part;
        }
        private const int ConOrderSlots = 28672;
        internal static void PreserveOrder(List<Piece> output,
                                           IReadOnlyDictionary<(int, int), (sbyte layer, bool fill, short order)> prior,
                                           CancellationToken token = default)
        {
            foreach (var group in output.GroupBy(p => (p.Line.Layer, p.Line.DrawElementType == 3)))
            {
                var pieces = group.ToList();
                int right = pieces.Count;
                if (prior.Count != 0)
                {
                    var tails = new (int index, int slack)[pieces.Count];
                    var parent = new int[pieces.Count];
                    int length = 0;
                    for (int i = 0; i < pieces.Count; ++i)
                    {
                        token.ThrowIfCancellationRequested();
                        var p = pieces[i];
                        if (!prior.TryGetValue((p.Source, p.Part), out var old) || (old.layer, old.fill) != group.Key) continue;
                        int slack = old.order - i;
                        if (slack < 1 - ConOrderSlots || slack > 1 - pieces.Count) continue;
                        int lo = length > 0 && tails[length - 1].slack <= slack ? length : 0;
                        int hi = length;
                        while (lo < hi)
                        {
                            int mid = (lo + hi) / 2;
                            if (tails[mid].slack <= slack) lo = mid + 1;
                            else hi = mid;
                        }
                        parent[i] = lo == 0 ? -1 : tails[lo - 1].index;
                        tails[lo] = (i, slack);
                        if (lo == length) ++length;
                        p.Line.SortingOrder = old.order;
                    }
                    for (int left = length == 0 ? -1 : tails[length - 1].index; left >= 0; left = parent[left])
                    {
                        SpaceBetween(pieces, left, right);
                        right = left;
                    }
                }
                SpaceBetween(pieces, -1, right);
            }
        }
        private static void SpaceBetween(List<Piece> pieces, int left, int right)
        {
            int start = left < 0 ? -ConOrderSlots : pieces[left].Line.SortingOrder;
            int end = right == pieces.Count ? 1 : pieces[right].Line.SortingOrder;
            for (int i = left + 1; i < right; ++i)
                pieces[i].Line.SortingOrder = checked((short)(start + (long)(end - start) * (i - left) / (right - left)));
        }

        private sealed class Overlap
        {
            internal Paths64 Inside, Outside;
        }
        private sealed class Neighbours
        {
            internal readonly ConditionalWeakTable<Paths64, Overlap> Pairs = new ConditionalWeakTable<Paths64, Overlap>();
            internal int Count, Vertices;
        }
        private static readonly ConditionalWeakTable<Paths64, Neighbours> Intersections =
            new ConditionalWeakTable<Paths64, Neighbours>();
        private static Overlap Cut(Paths64 subject, Paths64 clip, bool outsideOnly=false)
        {
            var cache = Intersections.GetValue(subject,
                                               _ => new Neighbours());
            lock (cache)
            {
                if (cache.Pairs.TryGetValue(clip, out var hit)) {
                    if (outsideOnly || hit.Inside!=null) return hit;
                    var intersection=Clipper.Intersect(subject,clip,FillRule.NonZero);
                    int extra=intersection.Sum(path=>path.Count);
                    if (extra>2048-cache.Vertices)
                        return new Overlap { Inside=intersection, Outside=hit.Outside };
                    hit.Inside=intersection;
                    cache.Vertices+=extra;
                    return hit;
                }
                var inside=outsideOnly ? null : Clipper.Intersect(subject,clip,FillRule.NonZero);
                var outside=inside?.Count==0 ? subject : Clipper.Difference(subject,clip,FillRule.NonZero);
                var found=new Overlap { Inside=inside, Outside=outside };
                if (cache.Count < 12)
                {
                    int vertices =
                        (inside?.Sum(path => path.Count) ?? 0) + (ReferenceEquals(outside,subject) ? 0 : outside.Sum(path => path.Count));
                    if (vertices <= 2048 - cache.Vertices)
                    {
                        cache.Pairs.Add(clip, found);
                        ++cache.Count;
                        cache.Vertices += vertices;
                    }
                }
                return found;
            }
        }
        private sealed class MaskGeometry
        {
            internal readonly Paths64 Paths;
            private readonly SpatialIndex _index = new SpatialIndex();
            private readonly Rect64[] _bounds;
            internal MaskGeometry(DrawingPoint[][] source)
            {
                Paths = new Paths64(source.Select(
                    path =>
                        new Path64(path.Select(p => new Point64(Math.Round(p.x * ConScale), Math.Round(p.y * ConScale))))));
                _bounds = new Rect64[Paths.Count];
                for (int i = 0; i < Paths.Count; ++i)
                {
                    _bounds[i] = Clipper.GetBounds(Paths[i]);
                    _index.Add(i, _bounds[i]);
                }
            }
            internal Paths64 Around(Rect64 area) =>
                new Paths64(_index.Hits(area).Where(i => Overlaps(area, _bounds[i])).Select(i => Paths[i]));
        }
        private static readonly ConditionalWeakTable<DrawingPoint[][], MaskGeometry> MaskPaths =
            new ConditionalWeakTable<DrawingPoint[][], MaskGeometry>();
        private sealed class Geometry
        {
            internal Paths64 Footprint;
            internal Rect64? Bounds;
            internal int? Signature;
        }

        private sealed class Paint
        {
            internal DrawingElement Line;
            internal Paths64 Shape;
            internal int Source, Rank, Color;
            internal bool Original;
            internal Rect64 Bounds;
            internal Paths64 Paths(CancellationToken token) => Shape ?? Footprint(Line, token);
        }

        private sealed class SpatialIndex
        {
            private readonly Dictionary<(int, int), List<int>> _cells = new Dictionary<(int, int), List<int>>();
            private static int Cell(long v) => (int)Math.Max(-1, Math.Min(32, Math.Floor(v / 31250.0)));
            internal void Add(int index, Rect64 r)
            {
                for (int y = Cell(r.top); y <= Cell(r.bottom); ++y)
                    for (int x = Cell(r.left); x <= Cell(r.right); ++x)
                    {
                        if (!_cells.TryGetValue((x, y), out var cell))
                            _cells[(x, y)] = cell = new List<int>();
                        cell.Add(index);
                    }
            }
            internal bool MayCover(Point64 point, List<Paint> paints, CancellationToken token)
            {
                if (!_cells.TryGetValue((Cell(point.X), Cell(point.Y)), out var candidates))
                    return false;
                for (int i = candidates.Count - 1; i >= 0; --i)
                {
                    var paint = paints[candidates[i]];
                    var bounds = paint.Bounds;
                    if (point.X < bounds.left || point.X > bounds.right || point.Y < bounds.top || point.Y > bounds.bottom)
                        continue;
                    if (paint.Paths(token).Any(path =>
                                                   Clipper.PointInPolygon(point, path) != PointInPolygonResult.IsOutside))
                        return true;
                }
                return false;
            }
            internal IEnumerable<int> Hits(Rect64 r)
            {
                var hits = new HashSet<int>();
                for (int y = Cell(r.top); y <= Cell(r.bottom); ++y)
                    for (int x = Cell(r.left); x <= Cell(r.right); ++x)
                        if (_cells.TryGetValue((x, y), out var cell))
                            hits.UnionWith(cell);
                return hits.OrderByDescending(i => i);
            }
        }

        private const double ConScale = 1000000;
        private static readonly ConditionalWeakTable<DrawingElement, Geometry> Cache =
            new ConditionalWeakTable<DrawingElement, Geometry>();
        private static Geometry Cached(DrawingElement line) => Cache.GetValue(line,
                                                                              _ => new Geometry());
        internal static Paths64 Footprint(DrawingElement line, CancellationToken token)
        {
            var geometry = Cached(line);
            lock (geometry) return geometry.Footprint ??= DrawingFootprint.Build(line, token);
        }
        internal static DrawingElement Copy(DrawingElement line) => new DrawingElement {
            Points = line.Points,
            DrawElementType = line.DrawElementType,
            BrushSize = line.BrushSize,
            Color = line.Color,
            Ident = line.Ident,
            Owner = line.Owner,
            SortingOrder = line.SortingOrder,
            Layer = line.Layer,
            IsNormalized = line.IsNormalized,
            AspectRatio = line.AspectRatio,
            ScaleFactorWidth = line.ScaleFactorWidth,
            IsMobileLine = line.IsMobileLine
        };

        private static Rect64 Bounds(DrawingElement line)
        {
            var geometry = Cached(line);
            lock (geometry)
            {
                if (geometry.Bounds.HasValue)
                    return geometry.Bounds.Value;
                geometry.Bounds = Measure(line);
                return geometry.Bounds.Value;
            }
        }
        private static Rect64 Measure(DrawingElement line)
        {
            double r = line.DrawElementType <= 1 ? line.BrushSize * line.ScaleFactorWidth / 200.0 : 0;
            double left = double.MaxValue, right = double.MinValue, top = double.MaxValue, bottom = double.MinValue;
            foreach (var p in line.Points)
            {
                left = Math.Min(left, p.x);
                right = Math.Max(right, p.x);
                double y = p.y / line.AspectRatio;
                top = Math.Min(top, y);
                bottom = Math.Max(bottom, y);
            }
            return new Rect64((long)Math.Floor((left - r) * ConScale), (long)Math.Floor((top - r) * ConScale),
                              (long)Math.Ceiling((right + r) * ConScale), (long)Math.Ceiling((bottom + r) * ConScale));
        }
        private static bool Overlaps(Rect64 a, Rect64 b) => a.left <= b.right && b.left <= a.right && a.top <= b.bottom
                                                            && b.top <= a.bottom;
        private static int Signature(DrawingElement line)
        {
            var geometry = Cached(line);
            lock (geometry)
            {
                if (geometry.Signature.HasValue)
                    return geometry.Signature.Value;
                int hash = System.HashCode.Combine(line.DrawElementType, line.BrushSize, line.AspectRatio,
                                                   line.ScaleFactorWidth, line.IsMobileLine);
                foreach (var point in line.Points)
                    hash = System.HashCode.Combine(hash, point.x, point.y);
                geometry.Signature = hash;
                return hash;
            }
        }
        private static bool SameOutline(DrawingElement a, DrawingElement b)
        {
            if (a.DrawElementType != b.DrawElementType || a.BrushSize != b.BrushSize ||
                a.ScaleFactorWidth != b.ScaleFactorWidth || a.AspectRatio != b.AspectRatio ||
                a.IsMobileLine != b.IsMobileLine || a.Points.Length != b.Points.Length)
                return false;
            for (int i = 0; i < a.Points.Length; ++i)
                if (a.Points[i].x != b.Points[i].x || a.Points[i].y != b.Points[i].y)
                    return false;
            return true;
        }
        internal static DrawingPoint[][] FreezeMask(Paths64 paths)
        {
            var frozen =
                paths
                    .Select(
                        path =>
                            path.Select(p => new DrawingPoint((float)(p.X / ConScale), (float)(p.Y / ConScale))).ToArray())
                    .ToArray();
            MaskPaths.GetValue(frozen, p => new MaskGeometry(p));
            return frozen;
        }
        private static bool ContainsInk(Paths64 shape, Point64 point)
        {
            int winding = 0;
            foreach (var ring in shape)
            {
                var hit = Clipper.PointInPolygon(point, ring);
                if (hit == PointInPolygonResult.IsOn) return true;
                if (hit == PointInPolygonResult.IsInside) winding += Clipper.IsPositive(ring) ? 1 : -1;
            }
            return winding != 0;
        }
        internal static bool MaskContains(DrawingPoint[][] mask, Vector2 point, float minX, float maxX, float minY)
        {
            double width = maxX - (double)minX;
            if (mask.Length == 0 || !(width > 0)) return false;
            var location = new Point64(Math.Round((point.x - (double)minX) / width * ConScale),
                                       Math.Round((point.y - (double)minY) / width * ConScale));
            var local = MaskPaths.GetValue(mask, p => new MaskGeometry(p))
                .Around(new Rect64(location.X, location.Y, location.X, location.Y));
            return ContainsInk(local, location);
        }
        private static Paths64 ClipToMask(DrawingElement line, DrawingPoint[][] mask, CancellationToken token)
        {
            var geometry = MaskPaths.GetValue(mask, p => new MaskGeometry(p));
            var subject = Footprint(line, token);
            var local = geometry.Around(Bounds(line));
            return local.Count == 0 ? new Paths64() : Clipper.Intersect(subject, local, FillRule.NonZero);
        }

        internal static DrawingPoint[][] MaskedContours(DrawingElement line, DrawingPoint[][] mask)
        {
            var clipped = ClipToMask(line, mask, CancellationToken.None);
            if (clipped.Count == 0) return Array.Empty<DrawingPoint[]>();
            if (Clipper.Xor(clipped, Footprint(line, CancellationToken.None), FillRule.NonZero).Count == 0)
                return null;
            return Contours(clipped, line.AspectRatio, CancellationToken.None).ToArray();
        }

        internal static List<PressurePolygon> ClipLive(PressurePolygon source, DrawingPoint[][] mask, float minX,
                                                       float maxX, float minY, float maxY,
                                                       Matrix4x4? sourceToPanel=null, Matrix4x4? panelToSource=null)
        {
            var result = new List<PressurePolygon>();
            if (source?.Points == null || source.Points.Count < 3 || mask == null || mask.Length == 0)
                return result;
            float width = maxX - minX, height = maxY - minY;
            if (!(width > 0 && height > 0))
                throw new InvalidOperationException("虚拟画板的预览坐标尚未就绪");
            var xs = new Vector2(minX, maxX);
            var ys = new Vector2(minY, maxY);
            var shape = new DrawingElement { DrawElementType = 2, IsNormalized = true, AspectRatio = width / height,
                                             Points = source.Points
                                                          .Select(p =>
                                                                  {
                                                                      var local = sourceToPanel.HasValue ? (Vector2)sourceToPanel.Value.MultiplyPoint3x4(p) : p;
                                                                      var n = local.Normalize(xs, ys);
                                                                      return new DrawingPoint(n.x, n.y);
                                                                  })
                                                          .ToArray() };
            var visible = ClipToMask(shape, mask, CancellationToken.None);
            if (visible.Count == 0)
                return result;
            if (Clipper.Xor(visible, Footprint(shape, CancellationToken.None), FillRule.NonZero).Count == 0)
            {
                result.Add(source);
                return result;
            }
            foreach (var points in Contours(visible, shape.AspectRatio, CancellationToken.None))
            {
                var local = points.Select(p => {
                    var panel = new Vector2(p.x,p.y).DeNormalize(xs,ys);
                    return panelToSource.HasValue ? (Vector2)panelToSource.Value.MultiplyPoint3x4(panel) : panel;
                }).ToList();
                var triangles = VectorFillSolver.Triangulate(local);
                if (triangles.Count != (local.Count - 2) * 3)
                    throw new InvalidOperationException("锁定预览轮廓无法完整显示");
                result.Add(new PressurePolygon { Points = local, Vertices = local.Select(p => (Vector3)p).ToArray(),
                                                 Triangles = triangles.ToArray(),
                                                 StartSampleIndex = source.StartSampleIndex,
                                                 EndSampleIndex = source.EndSampleIndex });
            }
            return result;
        }
        internal static DrawingPoint[][] InkMask(List<(DrawingElement Line, CapturedAction Action)> strokes, CancellationToken token)
        {
            var ink = new Paths64();
            foreach (var (line, action) in strokes)
            {
                token.ThrowIfCancellationRequested();
                var p = action.Mask == null ? Footprint(line, token) : ClipToMask(line, action.Mask, token);
                if (action.Eraser) ink = Clipper.Difference(ink, p, FillRule.NonZero);
                else ink.AddRange(p);
            }
            token.ThrowIfCancellationRequested();
            return FreezeMask(Clipper.Union(ink, FillRule.NonZero));
        }
        private static int Blend(int color, int below, int opacity)
        {
            int Channel(int shift) =>
                (((color >> shift & 255) * opacity + (below >> shift & 255) * (100 - opacity) + 50) / 100) << shift;
            return Channel(16) | Channel(8) | Channel(0);
        }
        private static Paint Fragment(Paint source, Paths64 shape,
                                      int color) => new Paint { Line = source.Line, Source = source.Source,
                                                                Rank = source.Rank, Color = color,
                                                                Shape = shape,      Bounds = Clipper.GetBounds(shape) };

        private static IEnumerable<(int Index, Paint Paint)> LayerInk(
            IReadOnlyList<(DrawingElement Line, CapturedAction Action)> strokes, int rank, CancellationToken token)
        {
            var erasers = new List<(int Index, Rect64 Bounds, Paths64 Paths)>();
            for (int i = 0; i < strokes.Count; ++i)
            {
                var (line, action) = strokes[i];
                if (!action.Eraser) continue;
                var path = action.Mask == null ? Footprint(line, token) : ClipToMask(line, action.Mask, token);
                erasers.Add((i, Clipper.GetBounds(path), path));
            }
            foreach (int i in Enumerable.Range(0, strokes.Count).OrderBy(i => strokes[i].Line.DrawElementType == 3 ? 0 : 1))
            {
                token.ThrowIfCancellationRequested();
                var (line, action) = strokes[i];
                if (action.Eraser) continue;
                var paint = new Paint { Line = line, Source = line.Ident, Rank = rank, Color = line.Color,
                                        Original = true, Bounds = Bounds(line) };
                Paths64 shape = action.Mask == null ? null : ClipToMask(line, action.Mask, token);
                foreach (var e in erasers)
                {
                    if (e.Index <= i || !Overlaps(paint.Bounds, e.Bounds)) continue;
                    var cut = Cut(shape ?? Footprint(line, token), e.Paths);
                    if (cut.Inside.Count != 0) shape = cut.Outside;
                }
                if (shape != null)
                {
                    if (shape.Count == 0) continue;
                    if (Clipper.Xor(shape, Footprint(line, token), FillRule.NonZero).Count != 0)
                        paint = Fragment(paint, shape, line.Color);
                }
                yield return (i, paint);
            }
        }

        internal sealed class LayerInkDisplay
        {
            internal DrawingPoint[][] Opaque, Translucent;

            internal DrawingPoint[][] ContoursAt(CapturedLayer layer)
            {
                if (layer == null || !layer.IsVisible || layer.Opacity == 0) return Array.Empty<DrawingPoint[]>();
                return (layer.Opacity ?? 100) == 100 ? Opaque : Translucent;
            }

            internal static LayerInkDisplay[] Prepare((DrawingElement Line, CapturedAction Action)[] strokes, CancellationToken token)
            {
                var ink = Enumerable.Range(0, strokes.Length).Select(_ => new LayerInkDisplay {
                    Opaque = Array.Empty<DrawingPoint[]>(), Translucent = Array.Empty<DrawingPoint[]>()
                }).ToArray();
                var paints = LayerInk(strokes, 0, token).ToList();
                var front = new SpatialIndex();
                for (int i = paints.Count - 1; i >= 0; --i)
                {
                    token.ThrowIfCancellationRequested();
                    var (index, paint) = paints[i];
                    var display = ink[index];
                    display.Opaque = paint.Original ? null : Contours(paint.Shape, paint.Line.AspectRatio, token).ToArray();
                    display.Translucent = display.Opaque;
                    var covers = new Paths64();
                    foreach (int j in front.Hits(paint.Bounds))
                    {
                        token.ThrowIfCancellationRequested();
                        var above = paints[j].Paint;
                        if (Overlaps(paint.Bounds, above.Bounds)) covers.AddRange(above.Paths(token));
                    }
                    if (covers.Count != 0)
                    {
                        var footprint = paint.Paths(token);
                        var remaining = Clipper.Difference(footprint, covers, FillRule.NonZero);
                        if (remaining.Count == 0) display.Translucent = Array.Empty<DrawingPoint[]>();
                        else if (Clipper.Xor(remaining, footprint, FillRule.NonZero).Count != 0)
                            display.Translucent = Contours(remaining, paint.Line.AspectRatio, token).ToArray();
                    }
                    front.Add(i, paint.Bounds);
                }
                return ink;
            }
        }

        private static IEnumerable<Paint> VisiblePaints(LayerDocument doc, CancellationToken token)
        {
            var paints = new List<Paint>();
            var spatial = doc.LayerSnapshots.Any(l => l.IsVisible && (l.Opacity ?? 100) > 0 && (l.Opacity ?? 100) < 100)
                ? new SpatialIndex() : null;
            void Add(Paint item)
            {
                spatial?.Add(paints.Count, item.Bounds);
                paints.Add(item);
            }
            foreach (var layer in doc.LayerSnapshots.OrderBy(l => l.Rank))
            {
                if (!layer.IsVisible || layer.Opacity == 0)
                    continue;
                var strokes = Enumerable.Range(0, doc.Elements.Count).Where(i => doc.Actions[i].LayerId == layer.Id)
                    .Select(i => (doc.Elements[i], doc.Actions[i])).ToArray();
                foreach (var (_, paint) in LayerInk(strokes, layer.Rank, token))
                {
                    var line = paint.Line;
                    int opacity = layer.Opacity ?? 100;
                    if (opacity == 100)
                    {
                        Add(paint);
                        continue;
                    }
                    var remaining = paint.Paths(token);
                    var regions = new Dictionary<int, Paths64>();
                    void Region(int color, Paths64 paths)
                    {
                        if (!regions.TryGetValue(color, out var area))
                            regions[color] = area = new Paths64();
                        area.AddRange(paths);
                    }
                    foreach (int j in spatial.Hits(paint.Bounds))
                    {
                        token.ThrowIfCancellationRequested();
                        var below = paints[j];
                        if (below.Rank == layer.Rank || !Overlaps(paint.Bounds, below.Bounds))
                            continue;
                        var coverage = below.Paths(token);
                        var cut = Cut(remaining, coverage);
                        var covered = cut.Inside;
                        if (covered.Count == 0)
                            continue;
                        Region(Blend(line.Color, below.Color, opacity), covered);
                        remaining = cut.Outside;
                        if (remaining.Count == 0)
                            break;
                    }
                    if (remaining.Count != 0)
                        Region(Blend(line.Color, doc.BackgroundColor, opacity), remaining);
                    if (regions.Count == 1)
                    {
                        paint.Color = regions.First().Key;
                        Add(paint);
                    }
                    else
                        foreach (var region in regions)
                            Add(Fragment(paint, Clipper.Union(region.Value, FillRule.NonZero), region.Key));
                }
            }
            var keep = new bool[paints.Count];
            var order = Enumerable.Range(0,paints.Count).Reverse();
            MarkVisible(paints,order,keep,token);
            for (int i = 0; i < paints.Count; ++i)
                if (keep[i]) yield return paints[i];
        }
        private static void MarkVisible(List<Paint> paints,IEnumerable<int> frontToBack,bool[] keep,CancellationToken token)
        {
            var visible = new SpatialIndex();
            var duplicates = new Dictionary<int, List<DrawingElement>>();
            foreach (int i in frontToBack)
            {
                token.ThrowIfCancellationRequested();
                var item = paints[i];
                Paths64 remaining = null;
                if (item.Original)
                {
                    int signature = Signature(item.Line);
                    if (!duplicates.TryGetValue(signature, out var candidates))
                        duplicates[signature] = candidates = new List<DrawingElement>();
                    if (candidates.Any(other => SameOutline(item.Line, other))) continue;
                    candidates.Add(item.Line);
                }
                bool possible = true;
                if (item.Original && item.Line.Points.Length != 0)
                {
                    var vertices = item.Line.Points;
                    for (int k = 0; k < 3 && possible; ++k)
                    {
                        var p = vertices[(vertices.Length - 1) * k / 2];
                        var point = new Point64(Math.Round(p.x * ConScale), Math.Round(p.y / item.Line.AspectRatio * ConScale));
                        possible = visible.MayCover(point, paints, token);
                    }
                }
                if (possible && (item.Line.DrawElementType==2 || !item.Original))
                {
                    foreach (var ring in item.Paths(token))
                    {
                        int probes=Math.Min(16,ring.Count);
                        for (int k=0;k<probes && possible;++k)
                        {
                            var point = ring[(int)((long)k*ring.Count/probes)];
                            possible=visible.MayCover(point,paints,token);
                        }
                        if (!possible) break;
                    }
                }
                foreach (int j in possible ? visible.Hits(item.Bounds) : Enumerable.Empty<int>())
                {
                    var front = paints[j];
                    if (!Overlaps(item.Bounds, front.Bounds))
                        continue;
                    if (item.Original && item.Line.DrawElementType != 2 &&
                        (front.Bounds.left > item.Bounds.left || front.Bounds.right < item.Bounds.right ||
                         front.Bounds.top > item.Bounds.top || front.Bounds.bottom < item.Bounds.bottom))
                        continue;
                    var cover = front.Paths(token);
                    if (item.Original && item.Line.DrawElementType != 2)
                    {
                        long extra = item.Line.DrawElementType == 3
                                         ? (long)Math.Ceiling(.05 * item.Line.ScaleFactorWidth * ConScale)
                                         : 2;
                        var r = item.Bounds;
                        remaining ??= new Paths64 { new Path64 { new Point64(r.left - extra, r.top - extra),
                                                                 new Point64(r.right + extra, r.top - extra),
                                                                 new Point64(r.right + extra, r.bottom + extra),
                                                                 new Point64(r.left - extra, r.bottom + extra) } };
                    }
                    else
                        remaining ??= item.Paths(token);
                    remaining = Cut(remaining, cover,outsideOnly:true).Outside;
                    if (remaining.Count == 0)
                        break;
                }
                if (remaining != null && remaining.Count == 0) continue;
                keep[i] = true;
                if (!item.Original || item.Line.DrawElementType == 2)
                    visible.Add(i, item.Bounds);
            }
        }
        internal static DrawingElement RecolorSource(LayerDocument doc, Func<float, Vector2> normalizedPoint, Func<int, bool> nativeOutlineHit)
        {
            var paints = VisiblePaints(doc, CancellationToken.None).ToList();
            float aspect = 0;
            Point64 point = default;
            for (int i = paints.Count - 1; i >= 0; --i)
            {
                var paint = paints[i];
                if (aspect != paint.Line.AspectRatio)
                {
                    aspect = paint.Line.AspectRatio;
                    var p = normalizedPoint(aspect);
                    point = new Point64(Math.Round(p.x * ConScale), Math.Round(p.y / (double)aspect * ConScale));
                }
                var r = paint.Bounds;
                if (point.X < r.left || point.X > r.right || point.Y < r.top || point.Y > r.bottom) continue;
                bool hit = paint.Original && paint.Line.DrawElementType <= (byte)DrawElementT.Disc
                    ? nativeOutlineHit(paint.Source) : ContainsInk(paint.Paths(CancellationToken.None), point);
                if (hit) return paint.Original ? paint.Line : null;
            }
            return null;
        }

        internal static List<DrawingElement> ReadEdges(LayerDocument doc)
        {
            var result = new List<DrawingElement>();
            foreach (var item in VisiblePaints(doc, CancellationToken.None)) {
                if (item.Original) {
                    result.Add(item.Line);
                    continue;
                }
                foreach (var ring in item.Shape) {
                    var line = Copy(item.Line);
                    line.DrawElementType = 2;
                    line.Points = ring.Select(p => FromClipPoint(p, line.AspectRatio)).ToArray();
                    result.Add(line);
                }
            }
            return result;
        }

        internal static List<Piece> Build(LayerDocument doc, CancellationToken token)
        {
            var result = new List<Piece>();
            var ordinal = new Dictionary<int, int>();
            foreach (var item in VisiblePaints(doc, token))
            {
                token.ThrowIfCancellationRequested();
                IEnumerable<DrawingPoint[]> paths =
                    item.Original ? new[] { item.Line.Points }
                                  : Contours(item.Shape, item.Line.AspectRatio, token);
                foreach (var path in paths)
                {
                    var line = Copy(item.Line);
                    line.Color = item.Color;
                    line.Points = path;
                    if (!item.Original)
                        line.DrawElementType = 2;
                    ordinal.TryGetValue(item.Source, out int part);
                    ordinal[item.Source] = part + 1;
                    result.Add(new Piece { Source = item.Source, Part = part, Line = line });
                }
            }
            int nativeLayer = 0, slot = 0;
            bool strokes = false;
            for (int i = 0; i < result.Count; ++i)
            {
                var piece = result[i];
                var line = piece.Line;
                if (line.DrawElementType == 3 && strokes)
                {
                    if (nativeLayer < 2)
                    {
                        ++nativeLayer;
                        slot = 0;
                        strokes = false;
                    }
                    else
                    {
                        var edge = Copy(line);
                        edge.DrawElementType = 0;
                        edge.BrushSize = 8;
                        edge.Points = line.Points.Concat(new[] { line.Points[0] }).ToArray();
                        line.DrawElementType = 2;
                        result.Insert(i + 1,
                                      new Piece { Source = piece.Source, Part = checked(-piece.Part - 1), Line = edge });
                    }
                }
                if (slot == ConOrderSlots)
                {
                    ++nativeLayer;
                    slot = 0;
                    strokes = false;
                }
                if (nativeLayer > 2)
                    throw new InvalidOperationException("原生图层排序容量不足");
                line.Layer = (sbyte)nativeLayer;
                line.SortingOrder = checked((short)(1 - ConOrderSlots + slot++));
                strokes |= line.DrawElementType != 3;
            }
            if (nativeLayer == 0)
                foreach (var piece in result)
                    piece.Line.Layer = 1;
            if (doc.Source == "ChainDrawModule" || doc.Source == "ComicDrawModule")
                foreach (var piece in result)
                {
                    var line = piece.Line;
                    if (WireSizeBound(line.Points.Length, line.Owner) < 63000)
                        continue;
                    var wire = DrawingGameValues.CopyForGame(line);
                    wire.Ident = int.MaxValue;
                    var message =
                        new CommonGameModeMessages.AddSingleLine { DrawId = -1, Version = uint.MaxValue, Line = wire };
                    using var stream = new MemoryStream();
                    stream.WriteByte(message.Header);
                    if (message.ToBytes(stream).Length >= 63900)
                        throw new InvalidOperationException(
                            $"图元 {piece.Source} 的 {line.Points.Length} 个点超过原生单包容量，保留原稿，请调整该笔画");
                }
            return result;
        }
        internal static long WireSizeBound(int pointCount, string owner) =>
            128L + 16L * pointCount + 4L * (owner?.Length ?? 0);

        private static DrawingPoint FromClipPoint(Point64 p, float aspect) =>
            new DrawingPoint((float)(p.X / ConScale), (float)(p.Y * (double)aspect / ConScale));

        private static IEnumerable<DrawingPoint[]> Contours(Paths64 paths, float aspect, CancellationToken token)
        {
            var tree = new PolyTree64();
            Clipper.BooleanOp(ClipType.Union, paths, null, tree, FillRule.NonZero);
            DrawingPoint Point(Point64 p) => FromClipPoint(p, aspect);
            IEnumerable<DrawingPoint[]> Walk(PolyPath64 node)
            {
                token.ThrowIfCancellationRequested();
                if (node.Count == 0)
                {
                    yield return Clipper.TrimCollinear(node.Polygon).Select(Point).ToArray();
                    yield break;
                }
                var withHoles = new Paths64 { node.Polygon };
                for (int i = 0; i < node.Count; ++i)
                    withHoles.Add(node[i].Polygon);
                if (Clipper.Triangulate(withHoles, out var triangles) != TriangulateResult.success)
                    throw new InvalidOperationException("虚拟图层孔洞无法保真输出");
                var indices = new Dictionary<(long, long), int>();
                var vertices = new List<DrawingPoint>();
                var mesh = new List<int>(triangles.Count * 3);
                foreach (var triangle in triangles)
                {
                    token.ThrowIfCancellationRequested();
                    foreach (var vertex in triangle)
                    {
                        var key = (vertex.X, vertex.Y);
                        if (!indices.TryGetValue(key, out int index))
                        {
                            index = vertices.Count;
                            indices.Add(key, index);
                            vertices.Add(Point(vertex));
                        }
                        mesh.Add(index);
                    }
                }
                var rendered = vertices.Select(p => new DrawingPoint(p.x, p.y / aspect)).ToArray();
                foreach (var contour in LayerPolygons.MergeTriangles(vertices.ToArray(), rendered, mesh, token))
                    yield return contour;
                for (int i = 0; i < node.Count; ++i)
                    for (int j = 0; j < node[i].Count; ++j)
                        foreach (var island in Walk(node[i][j]))
                            yield return island;
            }
            for (int i = 0; i < tree.Count; ++i)
                foreach (var path in Walk(tree[i]))
                {
                    token.ThrowIfCancellationRequested();
                    yield return path;
                }
        }
    }
}
