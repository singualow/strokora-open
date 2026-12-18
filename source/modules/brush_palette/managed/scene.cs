using System;
using System.Collections.Generic;
using System.Diagnostics;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{

    internal sealed class BrushScene
    {
        internal sealed class Entry
        {
            internal DrawableElement Item;
            internal int Index;
            internal Rect Bounds;
            internal Paths64 Outline;
            internal bool Fill => Item.DrawType == DrawElementT.Fill;
        }

        private readonly DrawModule _module;
        private readonly IList<DrawableElement> _items;
        private readonly Dictionary<(int X,int Y),List<Entry>> _cells = new Dictionary<(int,int),List<Entry>>();
        private readonly List<Entry> _wide = new List<Entry>();
        private readonly float _step;
        private readonly int _layer;
        private readonly long _generation;
        private int _count;
        private long _revision;
        private int _next;
        internal bool Ready => _next == _count;

        internal readonly bool AllLayers;

        internal BrushScene(DrawModule module,bool allLayers=false)
        {
            AllLayers=allLayers;
            _module = module;
            _generation = DrawingEditCoordinator.Generation;
            _revision = DrawingEditCoordinator.ContentRevision;
            _layer = module.SelectedLayer;
            _items = DrawingEditCoordinator.Elements(module);
            _count = _items.Count;
            var surface = module.DrawSurface;
            _step = Math.Max(.1f,Math.Max(surface.MaxX-surface.MinX,surface.MaxY-surface.MinY)/32f);
        }

        internal bool Current(DrawModule module) =>
            ReferenceEquals(module,_module) && _layer==module.SelectedLayer &&
            _generation==DrawingEditCoordinator.Generation && _revision==DrawingEditCoordinator.ContentRevision;

        internal void Prepare(bool wait)
        {
            if (Ready) return;
            long until = Stopwatch.GetTimestamp()+Stopwatch.Frequency/1000;
            var live = DrawingEditCoordinator.Line.GetValue(_module);
            var shape = DrawingEditCoordinator.Shape.GetValue(_module) as DrawableShape;
            if (shape!=null && shape.ShapeCreator!=null && shape.ShapeCreator.Finished) shape=null;
            while (_next<_count) {
                if (_next>=_items.Count) throw new InvalidOperationException("笔刷预备期间画板已改变");
                var d = _items[_next++];
                if (d != null && !ReferenceEquals(d,live) && !ReferenceEquals(d,shape) && !d.IsMarkedAsDeleted &&
                    (d is DrawableShape || d is DrawableLine || d is DrawableDisc))
                    Add(d,_next);
                if (!wait && (_next&31)==0 && Stopwatch.GetTimestamp()>=until) return;
            }
        }

        private void Add(DrawableElement d,int index)
        {
            var renderer=d.GetGenericRenderer();
            if (renderer==null) return;
            if ((!AllLayers && d.Layer!=_layer) || !d.gameObject.activeInHierarchy ||
                !NativeLayerBridge.BrushLayerVisible(_module,d.Layer)) return;
            var mesh = renderer.GetComponent<MeshRenderer>();
            if (!renderer.enabled) return;
            var entry=new Entry { Item=d, Index=index };
            var box = mesh != null ? mesh.bounds : renderer.GetWorldBounds();
            if (box.size.sqrMagnitude < 1e-12f) box=renderer.GetWorldBounds();
            float pad=d.DrawType==DrawElementT.Fill ? .02f : .001f;
            entry.Bounds=Rect.MinMaxRect(box.min.x-pad,box.min.y-pad,box.max.x+pad,box.max.y+pad);
            Insert(entry,entry.Bounds);
        }

        private int Cell(float value) => Mathf.FloorToInt(value/_step);
        internal void Move(Entry entry, Rect next)
        {
            Rect old=entry.Bounds;
            entry.Bounds=next;
            int left=Cell(old.xMin),right=Cell(old.xMax),top=Cell(old.yMin),bottom=Cell(old.yMax);
            if (left==Cell(next.xMin) && right==Cell(next.xMax) && top==Cell(next.yMin) && bottom==Cell(next.yMax)) return;
            Unlink(entry,left,right,top,bottom);
            Insert(entry,next);
        }

        private void Unlink(Entry entry,int left,int right,int top,int bottom)
        {
            if (((long)right-left+1)*((long)bottom-top+1)>128) { _wide.Remove(entry); return; }
            for (int j=top;j<=bottom;++j) for (int i=left;i<=right;++i) {
                if (!_cells.TryGetValue((i,j),out var items)) continue;
                items.Remove(entry);
                if (items.Count==0) _cells.Remove((i,j));
            }
        }

        internal bool CommitPush(int appended)
        {
            if (!Ready || _items.Count!=_count+appended ||
                !DrawingEditCoordinator.Observe(_module) || _generation!=DrawingEditCoordinator.Generation ||
                _layer!=_module.SelectedLayer || !ReferenceEquals(_items,DrawingEditCoordinator.Elements(_module)))
                return false;
            _count=_items.Count;
            _revision=DrawingEditCoordinator.ContentRevision;
            return true;
        }

        internal void Retire(Entry entry)
        {
            var box=entry.Bounds;
            Unlink(entry,Cell(box.xMin),Cell(box.xMax),Cell(box.yMin),Cell(box.yMax));
        }

        internal void Insert(Entry entry, Rect bounds)
        {
            int left=Cell(bounds.xMin), right=Cell(bounds.xMax), top=Cell(bounds.yMin), bottom=Cell(bounds.yMax);
            if (((long)right-left+1)*((long)bottom-top+1)>128) { _wide.Add(entry); return; }
            for (int j=top;j<=bottom;++j)
                for (int i=left;i<=right;++i) {
                    if (!_cells.TryGetValue((i,j),out var items)) _cells[(i,j)]=items=new List<Entry>();
                    items.Add(entry);
                }
        }

        internal void Query(Rect bounds,HashSet<Entry> results)
        {
            int left=Cell(bounds.xMin), right=Cell(bounds.xMax), top=Cell(bounds.yMin), bottom=Cell(bounds.yMax);
            foreach (var d in _wide) if (bounds.Overlaps(d.Bounds)) results.Add(d);

            if (((long)right-left+1)*((long)bottom-top+1)>4096) {
                foreach (var cell in _cells.Values)
                    foreach (var d in cell) if (bounds.Overlaps(d.Bounds)) results.Add(d);
                return;
            }
            for (int j=top;j<=bottom;++j)
                for (int i=left;i<=right;++i)
                    if (_cells.TryGetValue((i,j),out var items))
                        foreach (var d in items) if (bounds.Overlaps(d.Bounds)) results.Add(d);
        }

        internal Paths64 Read(Entry entry)
        {
            if (entry.Outline != null) return entry.Outline;
            return entry.Outline = ReadOutline(_module, entry.Item);
        }

        internal static Paths64 ReadOutline(DrawModule module, DrawableElement d)
        {
            var surface=module.DrawSurface;
            var points=FillBridge.ReadFillBoundary(d,surface)?.Points;
            if (points==null || points.Length==0) return new Paths64();
            var path=new Path64(points.Length);
            foreach (var point in points)
                path.Add(new Point64(point.x*PushGeometry.ConScale,point.y*PushGeometry.ConScale));
            if (d is DrawableLine line) {
                double radius=Math.Max(1,line.PolylineRenderer.Thickness*.5*PushGeometry.ConScale);
                return Clipper.InflatePaths(new Paths64 { path },radius,JoinType.Round,EndType.Round,2,Math.Max(1,radius*.01));
            }
            if (path.Count<3) return new Paths64();
            if (!Clipper.IsPositive(path)) path.Reverse();
            return new Paths64 { path };
        }
    }

    internal static partial class BrushPaletteBridge
    {
        private static BrushScene _index;
        private static BrushScene Scene(DrawModule module,bool wait)
        {
            if (_index==null || !_index.Current(module))
                _index=new BrushScene(module);
            _index.Prepare(wait);
            return _index;
        }
        private static void ReleaseIndex() => _index=null;
    }
}
