using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading.Tasks;
using Clipper2Lib;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{

    internal readonly struct RegionTransform
    {
        internal readonly Vector2 Offset;
        internal readonly float Scale,Angle;
        private readonly float _x,_y;
        internal RegionTransform(Vector2 pivot,Vector2 destination,float scale=1,float angle=0)
        {
            Scale=scale;
            Angle=angle;
            _x=scale*(float)Math.Cos(angle);
            _y=scale*(float)Math.Sin(angle);
            Offset=destination-new Vector2(_x*pivot.x-_y*pivot.y,_y*pivot.x+_x*pivot.y);
        }
        internal Vector2 Apply(Vector2 p) => Offset+new Vector2(_x*p.x-_y*p.y,_y*p.x+_x*p.y);
        internal static float Turn(Vector2 from,Vector2 to) =>
            (float)Math.Atan2(from.x*to.y-from.y*to.x,Vector2.Dot(from,to));

        internal Rect Enclose(Rect rect)
        {
            var lo=Apply(rect.min);
            var hi=lo;
            var a=Apply(rect.max);
            var b=Apply(new Vector2(rect.xMin,rect.yMax));
            var c=Apply(new Vector2(rect.xMax,rect.yMin));
            lo=Vector2.Min(Vector2.Min(lo,a),Vector2.Min(b,c));
            hi=Vector2.Max(Vector2.Max(hi,a),Vector2.Max(b,c));
            return Rect.MinMaxRect(lo.x,lo.y,hi.x,hi.y);
        }

        internal Paths64 Apply(Paths64 paths)
        {
            var result=new Paths64(paths.Count);
            foreach (var ring in paths) {
                var next=new Path64(ring.Count);
                foreach (var p in ring) {
                    var v=Apply(new Vector2((float)(p.X/PushGeometry.ConScale),(float)(p.Y/PushGeometry.ConScale)));
                    next.Add(new Point64(v.x*PushGeometry.ConScale,v.y*PushGeometry.ConScale));
                }
                result.Add(next);
            }
            return result;
        }

        internal static Paths64 LassoMask(List<Vector2> points,double unit)
        {
            const double k=PushGeometry.ConScale;
            var path=new Path64(points.Count);
            foreach (var point in points) path.Add(new Point64(point.x*k,point.y*k));
            path=Clipper.SimplifyPath(Clipper.StripDuplicates(path,true),unit*k*.6,true);
            if (path.Count<3) return new Paths64();
            var mask=Clipper.Union(new Paths64 {path},FillRule.EvenOdd);
            if (Math.Abs(Clipper.Area(mask))<9*unit*unit*k*k) mask.Clear();
            return mask;
        }

        internal static bool Hits(Paths64 paths,Rect64 box,Paths64 mask=null)
        {
            if (paths.Count==0) return false;
            var b=Clipper.GetBounds(paths);
            if (b.left>=box.right || b.right<=box.left || b.top>=box.bottom || b.bottom<=box.top) return false;
            if (mask!=null) return mask.Count!=0 && Clipper.Intersect(paths,mask,FillRule.NonZero).Count!=0;
            if (b.left>=box.left && b.right<=box.right && b.top>=box.top && b.bottom<=box.bottom) return true;
            return Clipper.Intersect(paths,new Paths64 {box.AsPath()},FillRule.NonZero).Count!=0;
        }
    }

    internal static partial class BrushPaletteBridge
    {
        private sealed partial class PushGesture
        {

            private sealed class PolygonEdit : IUndo
            {
                private readonly DrawableShape _shape;
                private readonly Matrix4x4 _world,_local;
                private readonly Vector2[] _before,_after;
                internal Rect Bounds;
                internal PolygonEdit(DrawableShape shape)
                {
                    _shape=shape;
                    var polygon=shape.Polygon;
                    _before=polygon.points.ToArray();
                    _after=new Vector2[_before.Length];
                    _world=polygon.transform.localToWorldMatrix;
                    _local=polygon.transform.worldToLocalMatrix;
                }

                internal void Compute(RegionTransform map)
                {
                    var lo=new Vector2(float.MaxValue,float.MaxValue);
                    var hi=-lo;
                    for (int i=0;i<_before.Length;i++) {
                        var p=_world.MultiplyPoint3x4(_before[i]);
                        var moved=map.Apply((Vector2)p);
                        lo=Vector2.Min(lo,moved);
                        hi=Vector2.Max(hi,moved);
                        _after[i]=_local.MultiplyPoint3x4(new Vector3(moved.x,moved.y,p.z));
                    }
                    Bounds=Rect.MinMaxRect(lo.x-.001f,lo.y-.001f,hi.x+.001f,hi.y+.001f);
                }
                private void Write(Vector2[] points)
                {
                    if (_shape==null) return;
                    var polygon=_shape.Polygon;
                    polygon.points.Clear();
                    polygon.points.AddRange(points);
                    var vertices=new Vector3[points.Length];
                    for (int i=0;i<points.Length;i++) vertices[i]=points[i];
                    if (polygon.Mesh==null || polygon.meshOutOfDate || polygon.Mesh.vertexCount!=points.Length)
                        polygon.UpdateMesh(true);
                    else polygon.Mesh.SetVertices(vertices);
                    polygon.meshOutOfDate=false;
                    polygon.UpdateMesh();
                    _shape.SetColliderPoints(points);
                    PressureBridge.ClearTintIndex();
                }
                public void Undo()=>Write(_before);
                public void Redo()=>Write(_after);
            }

            partial void PrepareVisual(Part part);
            partial void ShowReleasedPose();
            private readonly List<(Renderer Renderer,bool Hidden)> _hiddenSources=new List<(Renderer,bool)>();
            private Transform _previewRoot=null;
            private bool _selection,_copy;
            private RegionTransform _map;
            private List<BrushScene.Entry> _candidates;
            private Rect64 _window;
            private Paths64 _mask;
            private HashSet<DrawableElement> _only;
            private int _read;
            internal Rect Bounds;
            internal bool Ready,Failed;
            internal bool Empty => _changed.Count==0;
            internal bool Published => _published;

            internal void Select(Rect rect,Paths64 mask=null)
            {
                _mask=mask;
                _selection=true;
                Bounds=rect;
                const double k=PushGeometry.ConScale;
                _window=new Rect64((long)(rect.xMin*k),(long)(rect.yMin*k),(long)(rect.xMax*k),(long)(rect.yMax*k));
            }

            private static List<PressurePolygon> SnapshotMesh(DrawableShape shape)
            {
                var polygon=shape.Polygon;
                var mesh=polygon.Mesh;
                if (mesh==null || !mesh.isReadable || mesh.subMeshCount!=1 || polygon.meshOutOfDate ||
                    polygon.points.Count<3 || polygon.points.Count!=mesh.vertexCount) return null;
                var triangles=mesh.triangles;
                if (triangles.Length!=(polygon.points.Count-2)*3) return null;
                var matrix=polygon.transform.localToWorldMatrix;
                var points=new List<Vector2>(polygon.points.Count);
                foreach (var point in polygon.points) points.Add(matrix.MultiplyPoint3x4(point));
                return new List<PressurePolygon> {
                    new PressurePolygon {Points=points,Triangles=triangles,Vertices=new Vector3[points.Count]}
                };
            }

            internal void ReadSelection()
            {
                if (Ready || !_scene.Ready) return;
                long until=Stopwatch.GetTimestamp()+Stopwatch.Frequency/500;
                if (_candidates==null) {
                    _scene.Query(Bounds,_near);
                    _candidates=new List<BrushScene.Entry>(_near);
                    _candidates.Sort((a,b)=>a.Index.CompareTo(b.Index));
                }
                const double k=PushGeometry.ConScale;
                while (_read<_candidates.Count) {
                    var entry=_candidates[_read++];
                    if (_only!=null && !_only.Contains(entry.Item)) continue;
                    var paths=_scene.Read(entry);
                    if (RegionTransform.Hits(paths,_window,_mask)) {
                        var b=Clipper.GetBounds(paths);
                        var lo=new Vector2((float)(b.left/k),(float)(b.top/k));
                        var hi=new Vector2((float)(b.right/k),(float)(b.bottom/k));
                        if (!Empty) { lo=Vector2.Min(lo,Bounds.min); hi=Vector2.Max(hi,Bounds.max); }
                        Bounds=Rect.MinMaxRect(lo.x,lo.y,hi.x,hi.y);
                        var part=new Part {Source=entry,Paths=paths};
                        _changed.Add(part);
                        if (_module is SketchbookDrawModule &&
                            entry.Item is DrawableShape shape) {
                            if (shape.DrawType==DrawElementT.Shape && !shape.Polygon.UseFill &&
                                !shape.Polygon.meshOutOfDate && shape.Polygon.Mesh!=null &&
                                shape.Polygon.Mesh.vertexCount==shape.Polygon.points.Count &&
                                (shape.OutlinePolyLine==null || shape.OutlinePolyLine.Count==0))
                                part.Direct=new PolygonEdit(shape);
                            else part.Result=SnapshotMesh(shape);
                        }
                        PrepareVisual(part);
                    }
                    if (Stopwatch.GetTimestamp()>=until) return;
                }
                _near.Clear();
                _candidates=null;
                _only=null;
                _mask=null;
                Ready=true;
            }

            internal PushGesture Follow(ref BrushScene scene)
            {
                if (!_published || !DrawingEditCoordinator.Observe(_module)) return null;
                if (!scene.Current(_module)) scene=new BrushScene(_module,_scene.AllLayers);
                var items=new HashSet<DrawableElement>();
                foreach (var part in _changed) {
                    if (part.Direct!=null) items.Add(part.Source.Item);
                    foreach (var shape in part.Shapes) items.Add(shape);
                }
                var area=_map.Enclose(Bounds);
                var follow=new PushGesture(_module,scene,area.center) { _only=items };
                follow.Select(area);
                return follow;
            }

            internal void DeleteSelection()
            {
                if (!Ready || Empty || !Current()) return;
                foreach (var part in _changed) part.Direct=null;
                Publish();
            }

            internal void TransformSelection(RegionTransform map,bool copy)
            {

                if (Released) return;
                _map=map;
                _copy=copy;
                Released=true;
                if (Ready && !Empty) StartTransform();
            }

            private void StartTransform()
            {
                ShowReleasedPose();
                if (_copy) foreach (var part in _changed) {
                    if (part.Direct==null) continue;
                    part.Result=SnapshotMesh((DrawableShape)part.Source.Item);
                    part.Direct=null;
                }
                var map=_map;
                var token=_cancel.Token;
                _task=Task.Run(()=>{
                    foreach (var part in _changed) {
                        token.ThrowIfCancellationRequested();
                        if (part.Direct!=null) {
                            part.Direct.Compute(map);
                            continue;
                        }

                        var mapped=_edges.Active ? map.Apply(part.Paths) : null;
                        var clipped=_edges.Active ? _edges.Clip(mapped) : null;
                        bool cut=!ReferenceEquals(mapped,clipped);
                        if (part.Result==null && (!PressureGeometry.TrySplitRegion(cut ? clipped : part.Paths,1,out part.Result) ||
                            part.Result.Count==0)) {
                            if (cut || !PressureGeometry.TrySplitRegion(map.Apply(part.Paths),1,out part.Result) ||
                                part.Result.Count==0) {
                                Failed=true;
                                return;
                            }
                            continue;
                        }
                        if (!cut) foreach (var polygon in part.Result) {
                            for (int i=0;i<polygon.Points.Count;i++) {
                                var p=map.Apply(polygon.Points[i]);
                                polygon.Points[i]=p;
                                polygon.Vertices[i]=p;
                            }
                        }
                    }
                },token);
            }

            internal bool FinishSelection(bool wait)
            {
                if (_published || !Current()) return true;
                if (!Released) return false;
                if (!Ready) {
                    if (!_scene.Ready) _scene.Prepare(wait);
                    do { ReadSelection(); } while (wait && !Ready);
                    if (!Ready) return false;
                    if (!Empty) StartTransform();
                }
                if (Empty) return true;
                if (_task!=null) {
                    if (!wait && !_task.IsCompleted) return false;
                    _task.GetAwaiter().GetResult();
                    _task=null;
                    if (Failed) return true;
                }
                return Advance(wait);
            }
        }
    }
}
