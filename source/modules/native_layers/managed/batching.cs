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
                var run = new List<Source>();
                foreach (var item in _elements)
                {
                    var shape = item as DrawableShape;
                    if (shape == null || shape.IsMarkedAsDeleted || shape.DrawType != DrawElementT.Shape ||
                        !shape.gameObject.activeInHierarchy || shape.Polygon == null)
                    {
                        Flush(run);
                        continue;
                    }
                    var polygon = shape.Polygon;
                    var renderer = polygon.GetComponent<MeshRenderer>();
                    if (!polygon.enabled || polygon.meshOutOfDate || polygon.UseFill || polygon.Mesh == null ||
                        polygon.Mesh.subMeshCount != 1 || polygon.Mesh.vertexCount < 3 || polygon.Mesh.vertexCount > 60000 ||
                        renderer == null || !renderer.enabled || renderer.sharedMaterial == null || polygon.Color.a != 1f)
                    {
                        Flush(run);
                        continue;
                    }
                    var source = new Source { Shape = shape, Polygon = polygon, Renderer = renderer, Outline = shape.OutlinePolyLine,
                        RendererWasSuppressed = renderer.forceRenderingOff,
                        OutlineWasEnabled = shape.OutlinePolyLine != null && shape.OutlinePolyLine.enabled };
                    if (run.Count != 0 && !Compatible(run, source)) Flush(run);
                    run.Add(source);
                }
                Flush(run);
            }
            finally { _building = false; }
        }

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
