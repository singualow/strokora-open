using System;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.UI;
using Object=UnityEngine.Object;
using Glyph=Strokora.GameBridge.PolygonGlyphs.Glyph;

namespace Strokora.GameBridge
{
    internal static partial class BrushPaletteBridge
    {
        private static PolygonTool _polygon;
        private static PolygonGlyphs _polygonGlyphs;

        static partial void ReleasePolygonIcons()
        {
            _polygonGlyphs?.Dispose();
            _polygonGlyphs=null;
        }

        private static void BrushBoundary()
        {
            _polygon?.Boundary();
            PushBoundary();
        }

        private static void ResetPolygon()
        {
            _polygon?.Dispose();
            _polygon=null;
        }

        internal static RectTransform OptionParent => _rect;
        private static int _optionTool=-1;
        private static Vector2 _optionScreen;
        private static void PositionOptions(int tool,int x,int y)
        {
            _optionTool=tool;
            _optionScreen=new Vector2(x,Screen.height-y);
        }

        internal static bool OptionOrigin(bool selection,bool region,out Vector2 origin)
        {
            origin=default;
            if (_rect==null || _optionTool!=(selection ? (_lasso ? Lasso : Selection) : region ? RegionGradient : Gradient)) return false;
            var canvas=_rect.GetComponentInParent<Canvas>()?.rootCanvas;
            var camera=canvas!=null && canvas.renderMode!=RenderMode.ScreenSpaceOverlay ? canvas.worldCamera ?? Camera.main : null;
            if (!RectTransformUtility.ScreenPointToLocalPointInRectangle(_rect,_optionScreen,camera,out origin)) return false;

            origin-=_rect.rect.center;
            origin.x+=27;
            return true;
        }

        private static void BeginSelection() => _polygon??=new PolygonTool(_rect);


        private static bool PolygonInput(DrawModule module,bool available)
        {
            if (_polygon==null) return false;
            if (_polygon.Committing) return true;
            try {
                if (!CanEdit(module) || !CanPush(module,_polygon.AllLayers) ||
                    DrawingEditCoordinator.IsBusy || !DrawingEditCoordinator.Observe(module))
                    _polygon.Clear();
                else if (!available || !_available) _polygon.PauseInput();
                else _polygon.Input();
            } catch { _polygon.Clear(); throw; }
            return true;
        }

        private sealed class PolygonTool : IDisposable
        {
            private enum Drag { None, Box, Move, Rotate, Resize }
            private readonly Camera _uiCamera;
            private readonly PolygonGlyphs _glyphs=_polygonGlyphs??=new PolygonGlyphs();
            private readonly Image _controls,_copy,_delete;
            private readonly ToolOption _single,_all;
            private readonly SelectionHint _singleHint,_allHint;

            internal int ScopeHint()
            {
                if (_singleHint==null || _allHint==null || (!_singleHint.Hovered && !_allHint.Hovered) ||
                    !NativeLayerBridge.TryGetScreenBounds(_all.Edge.rectTransform,out var rect)) return 0;
                return SelectionHint.PackHint(_singleHint.Hovered ? 0 : 1,rect.xMax,Screen.height-rect.center.y,Screen.width,Screen.height);
            }
            private readonly MarqueeGraphic _frame;
            private bool _armed,_moved,_following;
            private float _angle;
            private bool Copying => _armed && _drag==Drag.Move;
            internal bool Committing => _edit?.Released==true;
            internal bool AllLayers { get; private set; }
            private PushGesture _edit;
            private BrushScene _scene;
            private Drag _drag;
            private Vector2 _start,_pivot,_last;
            private readonly List<Vector2> _trace=new List<Vector2>();
            private readonly List<Vector2> _outline=new List<Vector2>();
            private Rect _box;
            private RegionTransform _map;
            private bool Editable => _edit?.Ready==true && !_edit.Empty && !_edit.Released;

            internal PolygonTool(RectTransform anchor)
            {
                var canvas=anchor.GetComponentInParent<Canvas>()?.rootCanvas;
                _uiCamera=canvas!=null && canvas.renderMode!=RenderMode.ScreenSpaceOverlay ? canvas.worldCamera ?? Camera.main : null;
                _controls=ImageAt(anchor,"Selection controls",45,null);
                _controls.color=Color.clear;
                _single=Option("Current layer",34,_glyphs[Glyph.Layer],()=>Scope(false));
                _all=Option("All layers",34,_glyphs[Glyph.Stack],()=>Scope(true));
                _singleHint=_single.Edge.gameObject.AddComponent<SelectionHint>();
                _allHint=_all.Edge.gameObject.AddComponent<SelectionHint>();
                _frame=Node(_controls.rectTransform,"Selection frame",0).AddComponent<MarqueeGraphic>();
                _frame.raycastTarget=false;
                _frame.gameObject.SetActive(false);
                _copy=Option("Copy",34,_glyphs[Glyph.Copy],()=>{ if (Editable) _armed=!_armed; }).Edge;
                _delete=Option("Delete",34,_glyphs[Glyph.Delete],Delete).Edge;
            }

            private static GameObject Node(RectTransform parent,string name,float size)
            {
                var go=new GameObject("Strokora "+name,typeof(RectTransform)) {
                    layer=parent.gameObject.layer,hideFlags=HideFlags.DontSave
                };
                var rect=(RectTransform)go.transform;
                rect.SetParent(parent,false);
                rect.anchorMin=rect.anchorMax=rect.pivot=new Vector2(.5f,.5f);
                rect.sizeDelta=Vector2.one*size;
                rect.anchoredPosition=Vector2.zero;
                return go;
            }

            private static Image ImageAt(RectTransform parent,string name,float size,Sprite sprite)
            {
                var image=Node(parent,name,size).AddComponent<Image>();
                image.sprite=sprite;
                image.raycastTarget=false;
                return image;
            }

            private static void Click(Image edge,Image paper,UnityEngine.Events.UnityAction action)
            {
                edge.raycastTarget=true;
                edge.gameObject.tag="DrawingTool";
                var button=edge.gameObject.AddComponent<Button>();
                button.targetGraphic=paper;
                button.navigation=new Navigation {mode=Navigation.Mode.None};
                button.onClick.AddListener(action);
            }

            private ToolOption Option(string name,float size,Sprite sprite,UnityEngine.Events.UnityAction action)
            {
                var edge=ImageAt(_controls.rectTransform,name,size,_glyphs[Glyph.Paper]);
                var paper=ImageAt(edge.rectTransform,"Paper",size-4,_glyphs[Glyph.Paper]);
                var icon=ImageAt(edge.rectTransform,"Icon",26,sprite);
                Click(edge,paper,action);
                edge.gameObject.SetActive(false);
                return new ToolOption(edge,paper,icon);
            }

            private void Scope(bool every)
            {
                if (Committing) return;
                if (AllLayers!=every) { Clear(); _scene=null; }
                AllLayers=every;
            }

            internal void PauseInput()
            {

                if (_drag!=Drag.None) Clear();
            }

            internal void Clear()
            {
                var edit=_edit;
                _edit=null;
                _drag=Drag.None;
                _trace.Clear();
                _outline.Clear();
                if (_frame!=null) _frame.Trace(null);
                _armed=_moved=_following=false;
                _angle=0;
                edit?.Dispose();
                if (_frame!=null) _frame.gameObject.SetActive(false);
                if (_copy!=null) _copy.gameObject.SetActive(false);
                if (_delete!=null) _delete.gameObject.SetActive(false);
            }

            internal void Boundary()
            {
                if (_edit?.Released!=true || !_edit.Current()) return;
                try { _edit.FinishSelection(true); }
                finally { Clear(); }
            }

            public void Dispose()
            {
                Clear();
                if (_controls!=null) { _controls.gameObject.SetActive(false); Object.Destroy(_controls.gameObject); }
            }

            private void Delete()
            {
                if (!Editable || !CanEdit(_board) || !DrawingEditCoordinator.Observe(_board)) return;
                try { _edit.DeleteSelection(); }
                finally { Clear(); }
            }

            private static void Place(Image graphic,bool visible,Vector2 position)
            {
                if (graphic.gameObject.activeSelf!=visible) graphic.gameObject.SetActive(visible);
                if (!visible) return;
                graphic.rectTransform.anchoredPosition=position;
            }

            private Vector2 Local(Vector2 screen)
            {
                RectTransformUtility.ScreenPointToLocalPointInRectangle(_controls.rectTransform,screen,_uiCamera,out var local);
                return local;
            }
            private Vector2 Project(Vector2 world) => Local(Camera.main.WorldToScreenPoint(world));

            internal void Tick()
            {
                bool show=OptionOrigin(true,false,out var origin);
                Place(_single.Edge,show,origin);
                Place(_all.Edge,show,origin+new Vector2(40,0));
                _single.Highlight(!AllLayers);
                _all.Highlight(AllLayers);
                if (!CanPush(_board,AllLayers)) { Clear(); return; }
                if (_scene==null || !_scene.Current(_board)) {
                    if (_scene!=null || _edit!=null) Clear();
                    _scene=new BrushScene(_board,AllLayers);
                }
                _scene.Prepare(false);
                if (_edit!=null) {
                    if (!_edit.Current()) { Clear(); return; }
                    if (_edit.Released) {
                        if (_edit.FinishSelection(false)) {
                            if (_edit.Failed) {
                                const string message="部分图元无法变换，已保留原画";
                                NativeLayerBridge.ReportStatus(_board,message);
                            }
                            var next=_edit.Follow(ref _scene);
                            if (!_following) _box=_edit.Bounds;
                            var box=new Rect(_map.Apply(_box.center)-_box.size*(_map.Scale*.5f),_box.size*_map.Scale);
                            float angle=_angle+_map.Angle;
                            Clear();
                            _edit=next;
                            if (next!=null) {
                                _box=box;
                                _angle=angle;
                                _following=true;
                                DrawBox();
                            }
                            return;
                        }
                    } else if (!_edit.Ready) {
                        _edit.ReadSelection();
                        if (_edit.Ready) {
                            if (_edit.Empty) { Clear(); return; }
                            if (!_following) _box=_edit.Bounds;
                        }
                    } else if (_moved) _edit.Preview(_map,Copying);
                }
                if (_lasso && _drag==Drag.Box) return;
                if (_drag!=Drag.None || _edit!=null) DrawBox();
            }

            private void DrawBox()
            {
                var center=Project(_moved ? _map.Apply(_box.center) : _box.center);
                var size=Project(_box.max)-Project(_box.min);
                if (_moved) size*=_map.Scale;
                if (!_frame.gameObject.activeSelf) _frame.gameObject.SetActive(true);
                _frame.rectTransform.anchoredPosition=center;
                _frame.Highlight(_edit?.Ready==true);
                _frame.rectTransform.sizeDelta=size;
                float angle=_angle+(_moved ? _map.Angle : 0);
                _frame.rectTransform.localRotation=Quaternion.Euler(0,0,angle*Mathf.Rad2Deg);
                var min=Local(Vector2.zero);
                var max=Local(new Vector2(Screen.width,Screen.height));
                float x=Mathf.Clamp(center.x,min.x+42,max.x-42);
                float extent=(Math.Abs(Mathf.Sin(angle))*size.x+Math.Abs(Mathf.Cos(angle))*size.y)*.5f;
                float y=center.y+extent+62;
                if (y>max.y-22) y=Mathf.Max(min.y+22,center.y-extent-62);
                bool actions=Editable && _drag==Drag.None;
                Place(_copy,actions,new Vector2(x-20,y));
                Place(_delete,actions,new Vector2(x+20,y));
                if (actions) {
                    _copy.color=_armed ? Color.black : ToolOption.Grey;
                    _delete.color=ToolOption.Grey;
                }
            }

            private bool Handle(Vector2 point)
            {
                if (_edit==null || Committing) return false;
                var local=new RegionTransform(_box.center,_box.center,1,-_angle).Apply(point);
                if (!Editable) {
                    if (!_box.Contains(local)) return false;
                    _drag=Drag.Move;
                    return true;
                }
                var delta=Project(local)-Project(_box.center);
                var half=_frame.rectTransform.sizeDelta*.5f;
                if ((delta-new Vector2(0,half.y+28)).sqrMagnitude<=144) {
                    _drag=Drag.Rotate;
                    _pivot=_box.center;
                } else if (Math.Abs(Math.Abs(delta.x)-half.x)<=10 && Math.Abs(Math.Abs(delta.y)-half.y)<=10 &&
                    (half.x>12 && half.y>12 || Math.Abs(delta.x)>half.x*.6f || Math.Abs(delta.y)>half.y*.6f)) {
                    _drag=Drag.Resize;
                    var corner=new Vector2(delta.x>0 ? _box.xMin : _box.xMax,delta.y>0 ? _box.yMin : _box.yMax);
                    _pivot=new RegionTransform(_box.center,_box.center,1,_angle).Apply(corner);
                } else if (_box.Contains(local)) _drag=Drag.Move;
                else return false;
                return true;
            }

            private void Trace(Vector2 point,bool up)
            {
                var pos=Project(point);
                int n=_outline.Count;
                if (n==0 || (pos-_outline[n-1]).sqrMagnitude>=(up ? .25f : 4f)) {

                    if (n>=2048) {
                        for (int i=1;i<n/2;i++) {
                            _trace[i]=_trace[2*i];
                            _outline[i]=_outline[2*i];
                        }
                        _trace.RemoveRange(n/2,n/2);
                        _outline.RemoveRange(n/2,n/2);
                    }
                    _trace.Add(point);
                    _outline.Add(pos);
                    _box=n==0 ? new Rect(point,Vector2.zero) :
                        Rect.MinMaxRect(Mathf.Min(_box.xMin,point.x),Mathf.Min(_box.yMin,point.y),
                            Mathf.Max(_box.xMax,point.x),Mathf.Max(_box.yMax,point.y));
                    _frame.rectTransform.anchoredPosition=Project(_box.center);
                    _frame.rectTransform.localRotation=Quaternion.identity;
                    _frame.rectTransform.sizeDelta=Project(_box.max)-Project(_box.min)+Vector2.one*4;
                    _frame.gameObject.SetActive(true);
                    _frame.Trace(_outline);
                }
                if (!up) return;
                _drag=Drag.None;
                var size=Project(_box.max)-Project(_box.min);
                if (_trace.Count<3 || size.x<3 || size.y<3) { Clear(); return; }
                float unit=_box.width/size.x;
                var mask=RegionTransform.LassoMask(_trace,unit);
                if (mask.Count==0) { Clear(); return; }
                _frame.Trace(null);
                if (_scene==null || !_scene.Current(_board)) _scene=new BrushScene(_board,AllLayers);
                _edit=new PushGesture(_board,_scene,_start);
                _edit.Select(_box,mask);
            }

            internal void Input()
            {
                if (Committing) return;
                bool located=DrawInput.PointerPositionScreen(out var screen);
                if (!located && _drag==Drag.None) return;
                Vector2 point=located ? (Vector2)Camera.main.ScreenToWorldPoint(screen) : _last;
                if (DrawInput.GetPrimaryDown() && _drag==Drag.None) {
                    if (_edit!=null && !_edit.Current()) Clear();
                    bool inside=_board.GetWorldCoordsIfOverDrawSurface(out var valid);
                    if (inside && !DrawModule.IsDirectlyOverDrawSurface()) return;
                    if (inside) point=valid;
                    if (!Handle(point)) {
                        if (!inside) return;
                        Clear();
                        if (!DrawingEditCoordinator.Observe(_board)) return;
                        _drag=Drag.Box;
                        if (_lasso) Trace(point,false);
                    }
                    if (!inside && _drag==Drag.Move) { _drag=Drag.None; return; }
                    _last=_start=point;
                }
                if (_drag==Drag.None) return;

                bool up=DrawInput.GetPrimaryUp() || !DrawInput.GetPrimary();
                if (_drag!=Drag.Box || _board.GetWorldCoordsIfOverDrawSurface(out point)) _last=point;
                point=_last;
                if (_drag==Drag.Box) {
                    if (_lasso) { Trace(point,up); return; }
                    var lo=Vector2.Min(_start,point);
                    var hi=Vector2.Max(_start,point);
                    _box=Rect.MinMaxRect(lo.x,lo.y,hi.x,hi.y);
                    if (up) {
                        _drag=Drag.None;
                        var size=Project(hi)-Project(lo);
                        if (size.x<3 || size.y<3) { Clear(); return; }
                        if (_scene==null || !_scene.Current(_board)) _scene=new BrushScene(_board,AllLayers);
                        _edit=new PushGesture(_board,_scene,_start);
                        _edit.Select(_box);
                    }
                    return;
                }
                if (_moved || (Project(point)-Project(_start)).sqrMagnitude>=9) {
                    _moved=true;
                    var a=_start-_pivot;
                    var b=point-_pivot;
                    if (_drag==Drag.Rotate)
                        _map=new RegionTransform(_pivot,_pivot,1,RegionTransform.Turn(a,b));
                    else if (_drag==Drag.Resize)
                        _map=new RegionTransform(_pivot,_pivot,Mathf.Clamp(Vector2.Dot(a,b)/Math.Max(1e-12f,a.sqrMagnitude),.02f,64));
                    else _map=new RegionTransform(_start,point);
                }
                if (!up) return;
                if (_moved) {
                    if ((_map.Apply(_box.min)-_box.min).sqrMagnitude<1e-12f &&
                        (_map.Apply(_box.max)-_box.max).sqrMagnitude<1e-12f) { Clear(); return; }
                    _edit.TransformSelection(_map,Copying);
                }
                _drag=Drag.None;
            }
        }

        private sealed partial class PushGesture
        {
            private readonly List<MeshRenderer> _sources=new List<MeshRenderer>();
            private MaterialPropertyBlock _properties;
            private bool _visible;
            private RegionTransform _displayed;

            partial void PrepareVisual(Part part)
            {
                if (_previewRoot==null) {
                    var root=new GameObject("Strokora Selection Preview") {hideFlags=HideFlags.DontSave};
                    root.SetActive(false);
                    _previewRoot=root.transform;
                    _properties=new MaterialPropertyBlock();
                }
                foreach (var source in part.Source.Item.GetComponentsInChildren<MeshRenderer>()) {
                    if (!source.enabled || !(source.GetComponent<MeshFilter>() is MeshFilter filter) ||
                        filter.sharedMesh==null || filter.sharedMesh.vertexCount==0) continue;
                    var go=new GameObject("Selection mesh") {hideFlags=HideFlags.DontSave,layer=source.gameObject.layer};
                    go.transform.SetParent(_previewRoot,false);
                    go.transform.SetPositionAndRotation(source.transform.position,source.transform.rotation);
                    go.transform.localScale=source.transform.lossyScale;
                    go.AddComponent<MeshFilter>().sharedMesh=filter.sharedMesh;
                    var view=go.AddComponent<MeshRenderer>();
                    view.sharedMaterial=source.sharedMaterial;
                    view.sortingLayerID=source.sortingLayerID;
                    view.sortingOrder=source.sortingOrder;
                    view.shadowCastingMode=source.shadowCastingMode;
                    view.receiveShadows=source.receiveShadows;
                    source.GetPropertyBlock(_properties);
                    view.SetPropertyBlock(_properties);
                    _sources.Add(source);
                }
            }

            partial void ShowReleasedPose() => Preview(_map,_copy);

            internal void Preview(RegionTransform map,bool copy)
            {
                if (_previewRoot==null || (_visible && _displayed.Offset.Equals(map.Offset) &&
                    _displayed.Scale==map.Scale && _displayed.Angle==map.Angle)) return;
                _displayed=map;
                _previewRoot.SetPositionAndRotation(map.Offset,Quaternion.Euler(0,0,map.Angle*Mathf.Rad2Deg));
                _previewRoot.localScale=new Vector3(map.Scale,map.Scale,1);
                if (_visible) return;
                if (!copy) {
                    foreach (var source in _sources) if (source!=null) {
                        _hiddenSources.Add((source,source.forceRenderingOff));
                        source.forceRenderingOff=true;
                    }
                }
                _previewRoot.gameObject.SetActive(true);
                _visible=true;
            }
        }
    }
}
