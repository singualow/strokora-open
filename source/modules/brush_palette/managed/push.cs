using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using Clipper2Lib;
using Shapes;
using UnityEngine;
using UnityEngine.InputSystem;
using Object=UnityEngine.Object;

namespace Strokora.GameBridge
{
    internal static partial class BrushPaletteBridge
    {
        private static readonly MethodInfo ImageChanged = ReflectionHelper.FindMethod(typeof(DrawModule),
            "OnImageChanged", typeof(void),Type.EmptyTypes);
        private static readonly FieldInfo SyncInk=ReflectionHelper.FindField(typeof(SyncDrawModule),
            "CurrentLines",typeof(Dictionary<int,DrawableElement>));
        private static PushGesture _push;
        private static bool Pushing => _push!=null;
        private static bool PushBindingsReady() => ImageChanged!=null && PressureBridge.LobbyInk!=null && SyncInk!=null;
        private static int Layer(DrawModule module) =>
            NativeLayerBridge.PenInputLayer(module);
        private static bool CanPush(DrawModule module,bool allLayers=false) =>
            module.SpecialMode==GameSpecialMode.Normal && !DrawingEditCoordinator.IsFaulted &&
            (allLayers || Layer(module)>0);

        private static void CancelPush()
        {
            var owner=_push;
            _push=null;
            owner?.Dispose();
        }

        private static void MaintainPush(DrawModule module,bool available)
        {
            if (BrushStyle.For(module).Kind!=BrushKind.Push || !CanPush(module) || !available ||
                (_push!=null && !_push.Current())) {
                CancelPush();
                return;
            }
            if (_push==null)
                Scene(module,false);
            else if (_push?.Released==true) AdvancePush(false);
        }

        private static void AdvancePush(bool wait)
        {
            var owner=_push;
            if (owner==null) return;
            try {
                if (!owner.Current() || owner.Advance(wait)) CancelPush();
            } catch {
                CancelPush();
                throw;
            }
        }

        private static void PushBoundary()
        {
            if (_push==null) return;
            if (_push.Released) AdvancePush(true);
            else CancelPush();
        }

        public static bool Push(DrawModule module,bool available,int gap)
        {
            if (!ReferenceEquals(module,_board)) return false;
            if (module.ActiveDrawTool==DrawModule.DrawTool.Brush) {
                if (_polygon!=null) return PolygonInput(module,available);
                if (FillBridge.UsesGradient(module)) return FillBridge.GradientInput(module,available && _available,gap);
            }
            if (BrushStyle.For(module).Kind!=BrushKind.Push) return false;
            if (!available || !_available || !CanEdit(module) || !CanPush(module) ||
                !DrawingEditCoordinator.Observe(module) || DrawingEditCoordinator.IsBusy ||
                DrawingEditCoordinator.Line.GetValue(module) is DrawableLine drawing && drawing!=null) {
                CancelPush();
                return true;
            }
            try {
                bool down=DrawInput.GetPrimaryDown(), held=DrawInput.GetPrimary(), up=DrawInput.GetPrimaryUp();
                if (_push?.Released==true) AdvancePush(down);
                if (_push==null && !down) return true;
                if (_push==null) {
                    if (!DrawModule.IsDirectlyOverDrawSurface() || !module.GetWorldCoordsIfOverDrawSurface(out var start) ||
                        !DrawingEditCoordinator.Observe(module)) return true;
                    _push=new PushGesture(module,Scene(module,true),start);
                }
                if (_push.Released) return true;
                if (!_push.Current() || (!down && !held && !up)) { CancelPush(); return true; }
                if (module.GetWorldCoordsIfOverDrawSurface(out var point)) {
                    float pressure=1;
                    if (MenuGameSettings_D.UsePenPressure.Value && Pen.current!=null && Pen.current.tip.isPressed)
                        pressure=Mathf.Clamp01(Pen.current.pressure.ReadValue());
                    _push.Append(point,pressure,up);
                }
                if (up) _push.Released=true;
                AdvancePush(false);
                return true;
            } catch {
                CancelPush();
                throw;
            }
        }

        private sealed partial class PushGesture : IDisposable
        {
            private sealed class Part
            {
                internal BrushScene.Entry Source;
                internal PolygonEdit Direct;
                internal Paths64 Paths;
                internal List<PressurePolygon> Result;
                internal readonly List<Polygon> Preview = new List<Polygon>();
                internal readonly List<DrawableShape> Shapes = new List<DrawableShape>();
                internal readonly List<(Renderer Renderer,bool Hidden)> Hidden = new List<(Renderer,bool)>();
            }

            private readonly BrushScene _scene;
            private readonly DrawModule _module;
            private readonly BrushStyle _style;
            private readonly int _layer;
            private readonly float _radius;
            private readonly ChainEdges _edges;
            private readonly Dictionary<BrushScene.Entry,Part> _parts=new Dictionary<BrushScene.Entry,Part>();
            private readonly HashSet<BrushScene.Entry> _near=new HashSet<BrushScene.Entry>();
            private readonly List<PushStep> _pending=new List<PushStep>();
            private readonly List<Part> _targets=new List<Part>();
            private readonly List<Part> _changed=new List<Part>();
            private readonly CancellationTokenSource _cancel=new CancellationTokenSource();
            private Task _task;
            private List<PushGeometry.Job> _jobs;
            private int _uploaded,_staged;
            private Vector2 _previous;
            private bool _published, _keptIndex;
            internal bool Released;

            internal PushGesture(DrawModule module,BrushScene scene,Vector2 start)
            {
                _module=module; _scene=scene; _layer=Layer(module);
                _edges=ChainEdges.For(module);
                _style=BrushStyle.Selected; _previous=start;
                _radius=DrawModule.BrushSize.Value*.005f;
            }

            internal bool Current() => _module!=null && ReferenceEquals(_module,DrawModule.DrawModuleInstance) &&
                _scene.Current(_module) && _layer==Layer(_module) && CanPush(_module,_scene.AllLayers) &&
                _module.ActiveDrawTool==DrawModule.DrawTool.Brush && !DrawingEditCoordinator.IsBusy;

            internal void Append(Vector2 point,float pressure,bool up)
            {
                var next=up ? point : Vector2.Lerp(_previous,point,1f-_style.Smoothing*.008f);
                float gain=_style.A*.01f*_style.PressureFactor(1,pressure);
                PushStep.Append(_pending,_previous,next,_radius,gain,_style.B*.01f);
                _previous=next;
            }

            private static Task Compute(List<PushGeometry.Job> jobs,CancellationToken token) =>
                Task.Run(()=> {
                    foreach (var job in jobs) { token.ThrowIfCancellationRequested(); job.Compute(token); }
                },token);

            private void Schedule()
            {
                _targets.Clear();
                _jobs=new List<PushGeometry.Job>();
                _uploaded=0;
                var bySource=new Dictionary<BrushScene.Entry,PushGeometry.Job>();
                foreach (var step in _pending) {
                    _near.Clear();
                    _scene.Query(step.Area,_near);
                    foreach (var entry in _near) {
                        if (!_parts.TryGetValue(entry,out var part)) {
                            if (entry.Item==null || entry.Item.IsMarkedAsDeleted) continue;
                            var paths=_scene.Read(entry);
                            if (paths.Count==0) continue;
                            _parts[entry]=part=new Part { Source=entry, Paths=paths };
                        }
                        if (!bySource.TryGetValue(entry,out var job)) {
                            bySource[entry]=job=new PushGeometry.Job(part.Paths,_edges);
                            _targets.Add(part); _jobs.Add(job);
                        }
                        job.Steps.Add(step);
                    }
                }
                _pending.Clear();
                if (_jobs.Count>0) _task=Compute(_jobs,_cancel.Token);
            }

            internal bool Advance(bool wait)
            {
                long until=Stopwatch.GetTimestamp()+Stopwatch.Frequency/500;
                do {
                    if (_task!=null) {
                        if (!wait && !_task.IsCompleted) return false;
                        _task.GetAwaiter().GetResult();
                        while (_uploaded<_jobs.Count) {
                            var job=_jobs[_uploaded];
                            var part=_targets[_uploaded++];
                            if (job.Polygons==null) continue;
                            if (part.Result==null) _changed.Add(part);
                            part.Paths=job.Result;
                            part.Result=job.Polygons;
                            var box=Clipper.GetBounds(job.Result);
                            _scene.Move(part.Source,Rect.MinMaxRect((float)(box.left/PushGeometry.ConScale),(float)(box.top/PushGeometry.ConScale),
                                (float)(box.right/PushGeometry.ConScale),(float)(box.bottom/PushGeometry.ConScale)));
                            Show(part);
                            if (!wait && Stopwatch.GetTimestamp()>=until) return false;
                        }
                        _task=null;
                    }
                    if (_pending.Count>0) Schedule();
                } while (wait && _task!=null);
                if (_task!=null || !Released) return false;
                if (_changed.Count==0) return true;
                if (!_selection && _staged==0) _changed.Sort((a,b)=>a.Source.Index.CompareTo(b.Source.Index));
                while (_staged<_changed.Count) {
                    var part=_changed[_staged];
                    while (part.Direct==null && part.Shapes.Count<part.Result.Count) {
                        Stage(part,part.Result[part.Shapes.Count]);
                        if (!wait && Stopwatch.GetTimestamp()>=until) return false;
                    }
                    ++_staged;
                }
                Publish();
                return true;
            }

            private void Show(Part part)
            {
                var item=part.Source.Item;
                var source=item.GetGenericRenderer();
                if (!_copy && part.Hidden.Count==0) {
                    foreach (var renderer in item.GetComponentsInChildren<Renderer>(true)) {
                        part.Hidden.Add((renderer,renderer.forceRenderingOff));
                        renderer.forceRenderingOff=true;
                    }
                }
                int used=0;
                foreach (var geometry in part.Result) {
                    if (used==part.Preview.Count) {
                        var go=new GameObject("Strokora Push Preview") {hideFlags=HideFlags.DontSave,layer=item.gameObject.layer};
                        go.transform.SetParent(item.transform.parent);
                        var p=go.transform.localPosition;
                        go.transform.localPosition=new Vector3(p.x,p.y,item.transform.localPosition.z);
                        var renderer=go.AddComponent<Polygon>();
                        part.Preview.Add(renderer);
                        renderer.SortingLayerID=source.SortingLayerID;
                        renderer.SortingOrder=source.SortingOrder;
                        renderer.BlendMode=source.BlendMode;
                        renderer.Color=source.Color;

                        renderer.UseFill=false;
                        if (_module is ComicDrawModule && item.transform.parent.GetComponentInParent<ComicPanel>() is ComicPanel panel) {
                            var material=LineMaskMaterialDictionary.GetPolygonMaterial(panel.PanelNumberFromOne,
                                LineMaskMaterialDictionary.MaskType.InsideMaskable);
                            if (material!=null) renderer.SetMaterialOverride(material);
                        }
                    }
                    var visual=part.Preview[used++];
                    PressurePolygonMesh.Prepare(visual,geometry);
                    visual.enabled=true;
                }
                for (int j=used;j<part.Preview.Count;++j) part.Preview[j].enabled=false;
            }

            private void Stage(Part part,PressurePolygon geometry)
            {
                var old=part.Source.Item;
                var renderer=old.GetGenericRenderer();
                var shape=Object.Instantiate(DrawHelpers.Instance.FilledShape);
                part.Shapes.Add(shape);
                shape.gameObject.SetActive(false);
                if (part.Source.Fill) shape.SetTypeToFill();
                shape.Init(old.BrushSize,old.RGBColor,renderer.SortingOrder,renderer.SortingLayerID,old.Owner,_module);
                shape.Layer=old.Layer;
                shape.transform.position=Vector3.zero;
                shape.transform.SetParent(old.transform.parent);
                var local=shape.transform.localPosition;
                shape.transform.localPosition=new Vector3(local.x,local.y,old.transform.localPosition.z);
                PressurePolygonMesh.Prepare(shape.Polygon,geometry);
                shape.SetColliderPoints(geometry.Points.ToArray());
                PressureBridge.FinishBrushShape(shape);

                if (part.Source.Fill) {
                    var outline=shape.OutlinePolyLine;
                    outline.Color=old.RGBColor;
                    outline.SortingOrder=renderer.SortingOrder;
                    outline.SortingLayerID=renderer.SortingLayerID;
                    outline.points=geometry.Points.ConvertAll(point=>new PolylinePoint(point));
                }
                if (_module is ComicDrawModule && old.transform.parent.GetComponentInParent<ComicPanel>() is ComicPanel panel)
                    shape.SetMaskMaterial(panel.PanelNumberFromOne, LineMaskMaterialDictionary.MaskType.InsideMaskable);
            }

            private void Publish()
            {
                if (!Current()) return;
                using var edit=DrawingEditCoordinator.TryEnter(_module);
                if (edit==null) return;
                var history=_module.UndoSystem;
                var collection=DrawingEditCoordinator.Elements(_module);
                var sync=_module is SyncDrawModule ? (Dictionary<int,DrawableElement>)SyncInk.GetValue(_module) : null;
                var lobby=_module is LobbyDrawModule ? (Dictionary<string,Dictionary<int,DrawableElement>>)PressureBridge.LobbyInk.GetValue(_module) : null;
                var group=new PressureBridge.MultiUndo();
                foreach (var part in _changed) {
                    var original=part.Source.Item;
                    if (original==null || original.IsMarkedAsDeleted) return;
                    if (_selection && (!original.gameObject.activeInHierarchy ||
                        !NativeLayerBridge.BrushLayerVisible(_module,original.Layer))) return;
                    if (part.Direct!=null) {
                        group.Events.Add(part.Direct);
                        continue;
                    }
                    if (!_copy) group.Events.Add(history.CreateUndoEraseElement(original));
                    foreach (var shape in part.Shapes) group.Events.Add(history.CreateUndoDrawElement(shape));
                }

                var committed=new PressureBridge.MultiUndo();
                int cursor=0;
                void Commit(IUndo action)
                {
                    committed.Events.Add(action);
                    if (!_published) {
                        PressureBridge.StoreIndependentUndo(history,committed);
                        _published=true;
                    }
                    action.Redo();
                }
                try {
                    foreach (var part in _changed) {
                        var original=part.Source.Item;
                        if (!_copy) {
                            Commit(group.Events[cursor++]);
                        } else {

                            var counter=_module.SortOrder;
                            int order;
                            if (counter is LayerSortOrder layers) {
                                order=layers.GetLayerStrokeCount(original.Layer,part.Source.Fill);
                                layers.SetStrokeCountForLayerIfHigher(original.Layer,order+1,part.Source.Fill);
                            } else {
                                order=counter.StrokeCount(part.Source.Fill);
                                counter.IncreaseStrokeCount(part.Source.Fill);
                            }
                            foreach (var copy in part.Shapes) {
                                copy.Polygon.SortingOrder=order;
                                copy.OutlinePolyLine.SortingOrder=order;
                            }
                        }
                        foreach (var shape in part.Shapes) {
                            var draw=group.Events[cursor++];
                            collection.Add(shape);
                            if (sync!=null) sync[shape.Ident]=shape;
                            if (lobby!=null) {
                                if (!lobby.TryGetValue(shape.Owner,out var mine))
                                    lobby.Add(shape.Owner,mine=new Dictionary<int,DrawableElement>());
                                mine[shape.Ident]=shape;
                            }
                            Commit(draw);
                            shape.FreezeShape();
                        }
                        if (!_copy && part.Shapes.Count>0) PressureBridge.GroupReplacement(original,part.Shapes);
                    }
                    ImageChanged.Invoke(_module,null);
                    _hub.SetUndoButtons();
                    _hub.SetEraseButtons(!_selection || _module.HasOwnLines);
                    DrawingEditCoordinator.Touch(_module);
                    if (_scene.CommitPush(cursor-(_copy ? 0 : _changed.Count))) {
                        if (!_copy) foreach (var part in _changed) {
                            if (part.Direct==null) _scene.Retire(part.Source);
                            else {
                                part.Source.Outline=null;
                                _scene.Move(part.Source,part.Direct.Bounds);
                            }
                        }
                        _keptIndex=true;
                    }
                } catch {
                    if (_published) DrawingEditCoordinator.Fault(_module);
                    throw;
                }
            }

            public void Dispose()
            {
                _cancel.Cancel();
                try { _task?.GetAwaiter().GetResult(); } catch (OperationCanceledException) { }
                catch (Exception error) { UnityEngine.Debug.LogError("[Strokora] 液化计算失败 "+error); }
                _cancel.Dispose();
                foreach (var part in _changed) {
                    foreach (var v in part.Preview) if (v!=null) {
                        v.gameObject.SetActive(false); Object.Destroy(v.gameObject);
                    }
                    foreach (var v in part.Hidden)
                        if (v.Renderer!=null) v.Renderer.forceRenderingOff=v.Hidden;
                    foreach (var shape in part.Shapes)
                        if (shape!=null && !_published) Object.Destroy(shape.gameObject);
                }
                if (_previewRoot!=null) {
                    _previewRoot.gameObject.SetActive(false);
                    Object.Destroy(_previewRoot.gameObject);
                }
                foreach (var v in _hiddenSources)
                    if (v.Renderer!=null) v.Renderer.forceRenderingOff=v.Hidden;
                if (!_selection && !_keptIndex && _changed.Count!=0) ReleaseIndex();
            }
        }
    }

    internal static partial class PressureBridge
    {
        internal static void FinishBrushShape(DrawableShape shape)
        {
            ShapeFinishedField.SetValue(shape.ShapeCreator,true);
            shape.ShapeCreator.enabled=false;
        }

        internal static void GroupReplacement(DrawableElement source,List<DrawableShape> shapes)
        {
            if (!PolygonGroups.TryGetValue(source,out int id)) {
                if (shapes.Count==1) return;
                id=++_nextGroupId;
                GroupPolygons[id]=new List<DrawableElement>();
            }
            foreach (var shape in shapes) {
                PolygonGroups[shape]=id;
                GroupPolygons[id].Add(shape);
            }
        }
    }
}
