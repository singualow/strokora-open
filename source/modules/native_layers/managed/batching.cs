using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class NativeCanvasBatching
    {
        private sealed class Source
        {
            internal DrawableShape Shape;
            internal Polygon Polygon;
            internal MeshRenderer Renderer;
            internal Polyline Outline;
            internal bool RendererWasSuppressed;
            internal bool OutlineWasEnabled;
        }

        private sealed class Batch
        {
            internal GameObject Object;
            internal Mesh Mesh;
        }

        private sealed class Entry
        {
            internal Source Source;
            internal int Band;
            internal int Order;
            internal int Index;
            internal int Group;
        }

        private sealed class DisjointRuns
        {
            private const int Limit = 256;
            private readonly Dictionary<Color, int> _heads = new Dictionary<Color, int>();
            private readonly Bounds[] _bounds = new Bounds[Limit];
            private readonly int[] _groups = new int[Limit];

            internal void Clear() => _heads.Clear();

            internal int Place(int index, Color color, Bounds bounds)
            {
                var minimum = bounds.min;
                var maximum = bounds.max;
                if (!(minimum.x < maximum.x && minimum.y < maximum.y &&
                    minimum.x >= float.MinValue && minimum.y >= float.MinValue &&
                    maximum.x <= float.MaxValue && maximum.y <= float.MaxValue))
                {
                    Clear();
                    return index;
                }
                _bounds[index] = bounds;
                int first = index;
                if (_heads.TryGetValue(color, out int previous))
                {
                    first = previous;
                    const float gap = 0.0001f;
                    for (int current = index - 1; current > previous; --current)
                    {
                        if (_groups[current] == previous) continue;
                        var other = _bounds[current];
                        if (other.max.x < minimum.x - gap || other.min.x > maximum.x + gap ||
                            other.max.y < minimum.y - gap || other.min.y > maximum.y + gap) continue;
                        first = index;
                        break;
                    }
                }
                _heads[color] = _groups[index] = first;
                return first;
            }
        }

        private static readonly List<Source> Sources = new List<Source>();
        private static readonly List<Batch> Batches = new List<Batch>();
        private static ObservableCollection<DrawableElement> _elements;
        private static SketchbookDrawModule _owner;
        private static long _revision = -1;
        private static bool _building;

        internal static void Tick(DrawModule module)
        {
            if (!(module is SketchbookDrawModule sketch) || sketch.SpecialMode != GameSpecialMode.Normal ||
                !DrawingEditCoordinator.IsActive(module) || module.ActiveDrawTool != DrawModule.DrawTool.Brush ||
                (DrawingEditCoordinator.Elements(module)?.Count ?? 0) < 1024)
            {
                Release();
                return;
            }
            var elements = DrawingEditCoordinator.Elements(module);
            if (!ReferenceEquals(_owner, sketch) || !ReferenceEquals(_elements, elements))
            {
                Release();
                _owner = sketch;
                _elements = elements;
                if (_elements == null) return;
                _elements.CollectionChanged += Changed;
                _revision = -1;
            }
            if (_revision == DrawingEditCoordinator.DrawableRevision) return;
            Rebuild();
            _revision = DrawingEditCoordinator.DrawableRevision;
        }

        private static void Changed(object sender, NotifyCollectionChangedEventArgs args)
        {
            if (ReferenceEquals(sender, _elements)) _revision = -1;
        }

        private static void Rebuild()
        {
            if (_building) return;
            _building = true;
            try
            {
                ReleaseBatches();
                RestoreSources();
                Sources.Clear();
                var entries = new List<Entry>();
                int index = 0;
                foreach (var item in _elements)
                {
                    var renderer = item == null ? null : item.GetGenericRenderer();
                    if (renderer != null)
                        entries.Add(new Entry { Source = CreateSource(item), Band = renderer.SortingLayerID,
                            Order = renderer.SortingOrder, Index = index, Group = index });
                    ++index;
                }
                entries.Sort((left, right) => {
                    int band = left.Band.CompareTo(right.Band);
                    if (band != 0) return band;
                    int order = left.Order.CompareTo(right.Order);
                    return order != 0 ? order : left.Index.CompareTo(right.Index);
                });
                for (int entryIndex = 0; entryIndex < entries.Count; ++entryIndex)
                    entries[entryIndex].Group = entryIndex;
                BlockAmbiguousTies(entries);
                PlanGroups(entries);
                entries.Sort((left, right) => {
                    int band = left.Band.CompareTo(right.Band);
                    if (band != 0) return band;
                    int group = left.Group.CompareTo(right.Group);
                    return group != 0 ? group : left.Order.CompareTo(right.Order);
                });
                var run = new List<Source>();
                int currentGroup = -1;
                foreach (var entry in entries)
                {
                    if (entry.Source == null || entry.Group != currentGroup)
                    {
                        Flush(run);
                        currentGroup = entry.Group;
                    }
                    if (entry.Source != null)
                    {
                        if (run.Count != 0 && !Compatible(run, entry.Source)) Flush(run);
                        run.Add(entry.Source);
                    }
                }
                Flush(run);
            }
            finally { _building = false; }
        }

        private static Source CreateSource(DrawableElement drawable)
        {
            if (!(drawable is DrawableShape shape) || shape.IsMarkedAsDeleted || shape.DrawType != DrawElementT.Shape ||
                !shape.gameObject.activeInHierarchy || shape.Polygon == null) return null;
            var polygon = shape.Polygon;
            var renderer = polygon.GetComponent<MeshRenderer>();
            if (!polygon.enabled || polygon.meshOutOfDate || polygon.UseFill || polygon.Mesh == null ||
                polygon.Mesh.subMeshCount != 1 || polygon.Mesh.vertexCount < 3 || polygon.Mesh.vertexCount > 60000 ||
                renderer == null || !renderer.enabled || renderer.sharedMaterial == null || polygon.Color.a != 1f) return null;
            return new Source { Shape = shape, Polygon = polygon, Renderer = renderer, Outline = shape.OutlinePolyLine,
                RendererWasSuppressed = renderer.forceRenderingOff,
                OutlineWasEnabled = shape.OutlinePolyLine != null && shape.OutlinePolyLine.enabled };
        }

        private static void BlockAmbiguousTies(List<Entry> entries)
        {
            for (int start = 0; start < entries.Count;)
            {
                int end = start + 1;
                while (end < entries.Count && entries[end].Band == entries[start].Band && entries[end].Order == entries[start].Order) ++end;
                bool ambiguous = false;
                Color? color = null;
                for (int index = start; index < end; ++index)
                {
                    var source = entries[index].Source;
                    if (source == null) { ambiguous = true; break; }
                    if (color.HasValue && !color.Value.Equals(source.Polygon.Color)) { ambiguous = true; break; }
                    color = source.Polygon.Color;
                }
                if (ambiguous)
                    for (int index = start; index < end; ++index) entries[index].Source = null;
                start = end;
            }
        }

        private static void PlanGroups(List<Entry> entries)
        {
            for (int start = 0; start < entries.Count;)
            {
                var first = entries[start];
                if (first.Source == null) { ++start; continue; }
                int end = start + 1;
                while (end < entries.Count && entries[end].Source != null && entries[end].Band == first.Band &&
                    entries[end].Source.Shape.Layer == first.Source.Shape.Layer) ++end;
                for (int chunkStart = start; chunkStart < end; chunkStart += DisjointRunsLimit)
                {
                    var plan = new DisjointRuns();
                    int plannedEnd = Math.Min(end, chunkStart + DisjointRunsLimit);
                    for (int index = chunkStart; index < plannedEnd; ++index)
                    {
                        var entry = entries[index];
                        entry.Group = chunkStart + plan.Place(index - chunkStart, entry.Source.Polygon.Color, entry.Source.Renderer.bounds);
                    }
                    entries.Sort(chunkStart, plannedEnd - chunkStart, Comparer<Entry>.Create((left, right) => {
                        int group = left.Group.CompareTo(right.Group);
                        return group != 0 ? group : left.Order.CompareTo(right.Order);
                    }));
                }
                start = end;
            }
        }

        private const int DisjointRunsLimit = 256;

        private static bool Compatible(List<Source> run, Source next)
        {
            var first = run[0];
            int vertices = next.Polygon.Mesh.vertexCount;
            foreach (var source in run) vertices += source.Polygon.Mesh.vertexCount;
            return vertices <= 60000 &&
                first.Shape.Layer == next.Shape.Layer && first.Renderer.sortingLayerID == next.Renderer.sortingLayerID &&
                ReferenceEquals(first.Renderer.sharedMaterial, next.Renderer.sharedMaterial) &&
                first.Polygon.Color.Equals(next.Polygon.Color) && ReferenceEquals(first.Shape.transform.parent, next.Shape.transform.parent);
        }

        private static void Flush(List<Source> run)
        {
            if (run.Count < 3) { run.Clear(); return; }
            var first = run[0];
            var parts = new CombineInstance[run.Count];
            for (int i = 0; i < run.Count; ++i)
            {
                var source = run[i];
                parts[i] = new CombineInstance { mesh = source.Polygon.Mesh, transform = first.Shape.transform.parent.worldToLocalMatrix * source.Renderer.localToWorldMatrix };
                source.Polygon.enabled = false;
                source.Renderer.forceRenderingOff = true;
                if (source.OutlineWasEnabled && source.Outline.points != null && source.Outline.points.Count == 0) source.Outline.enabled = false;
                Sources.Add(source);
            }
            var mesh = new Mesh { name = "Strokora Native Canvas Batch" };
            mesh.CombineMeshes(parts, true, true);
            var obj = new GameObject("Strokora Native Canvas Batch", typeof(MeshFilter), typeof(MeshRenderer));
            obj.transform.SetParent(first.Shape.transform.parent, false);
            obj.layer = first.Renderer.gameObject.layer;
            obj.GetComponent<MeshFilter>().sharedMesh = mesh;
            var renderer = obj.GetComponent<MeshRenderer>();
            renderer.sharedMaterial = first.Renderer.sharedMaterial;
            renderer.sortingLayerID = first.Renderer.sortingLayerID;
            renderer.sortingOrder = first.Renderer.sortingOrder;
            renderer.shadowCastingMode = first.Renderer.shadowCastingMode;
            renderer.receiveShadows = first.Renderer.receiveShadows;
            Batches.Add(new Batch { Object = obj, Mesh = mesh });
            run.Clear();
        }

        private static void ReleaseBatches()
        {
            foreach (var batch in Batches)
            {
                if (batch.Object != null) UnityEngine.Object.Destroy(batch.Object);
                if (batch.Mesh != null) UnityEngine.Object.Destroy(batch.Mesh);
            }
            Batches.Clear();
        }

        private static void RestoreSources()
        {
            foreach (var source in Sources)
            {
                if (source.Polygon != null) source.Polygon.enabled = true;
                if (source.Renderer != null) source.Renderer.forceRenderingOff = source.RendererWasSuppressed;
                if (source.Outline != null && source.OutlineWasEnabled) source.Outline.enabled = true;
            }
        }

        internal static void Release()
        {
            if (_elements != null) _elements.CollectionChanged -= Changed;
            ReleaseBatches();
            RestoreSources();
            Sources.Clear();
            _elements = null;
            _owner = null;
            _revision = -1;
        }
    }
}
