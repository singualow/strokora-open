using System;
using System.Reflection;
using AdvancedColorPicker;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.InputSystem;
using UnityEngine.InputSystem.UI;
using UnityEngine.UI;
using Object = UnityEngine.Object;

namespace Strokora.GameBridge
{
    internal sealed class SwatchDrag : MonoBehaviour, IBeginDragHandler, IDragHandler, IEndDragHandler,
        IPointerUpHandler, ICancelHandler
    {
        internal FillToolbar Owner;
        internal int Index;
        private int? _pointer;
        private Pen _pen;
        public void OnBeginDrag(PointerEventData e)
        {
            if (e.button!=PointerEventData.InputButton.Left) return;

            e.eligibleForClick=false;
            if (!Owner.BeginDrag(Index)) return;
            _pointer=e.pointerId;
            _pen=(e as ExtendedPointerEventData)?.device as Pen;
        }
        public void OnDrag(PointerEventData e) { }
        public void OnPointerUp(PointerEventData e) => OnEndDrag(e);
        public void OnEndDrag(PointerEventData e)
        {
            if (!_pointer.HasValue || e.button!=PointerEventData.InputButton.Left ||
                !PaletteFillDragBridge.IsPointerIdentityMatch(_pointer.Value,e.pointerId,
                    _pen!=null && ReferenceEquals(_pen,(e as ExtendedPointerEventData)?.device))) return;
            e.eligibleForClick=false;
            _pointer=null;
            _pen=null;
            Owner.EndDrag(e.position.x>=0 && e.position.x<Screen.width && e.position.y>=0 && e.position.y<Screen.height);
        }
        public void OnCancel(BaseEventData e) => Cancel();
        private void OnDisable() => Cancel();
        private void Cancel()
        {
            if (!_pointer.HasValue) return;
            _pointer=null;
            _pen=null;
            Owner.EndDrag(false);
        }
    }

    internal sealed class FillToolbar
    {
        private static readonly FieldInfo Brush=ReflectionHelper.FindField(typeof(DrawingToolHub),"BrushToggle",typeof(ToggleClick));
        private static readonly FieldInfo Picker=ReflectionHelper.FindField(typeof(DrawingToolHub),"RGBSelector",typeof(ColorPicker));
        internal static bool BindingsReady => Brush!=null && Picker!=null && QuickPaletteBridge.IsSupported()==1;
        private DrawModule _board;
        private DrawingToolHub _hub;
        private FillChoice _choice;
        private Button _nativeButton;
        private RectTransform _root;
        private ToolOption _left,_right;
        private Image _a,_b;
        private Sprite _round;
        private Texture2D _ring;
        private GameCursors.DGCursor? _replacedCursor;
        private ColorPicker _picker;
        private ToggleClick _toggle;
        private RectTransform _popup;
        private Vector3 _position;
        private bool _opened,_visible;
        private readonly SelectionHint[] _hints=new SelectionHint[5];
        internal int ReadHint()
        {
            if (!_visible || _choice.PickerOpen || _choice.Dragging) return 0;
            for (int i=3;i<5;i++)
            {
                if (_hints[i]==null || !_hints[i].Hovered) continue;
                var edge=_right.Edge;
                if (!NativeLayerBridge.TryGetScreenBounds(edge.rectTransform,out var rect)) return 0;
                int hint=_choice.Editing==i-3 ? 5 : i;
                return SelectionHint.PackHint(hint,rect.xMax,Screen.height-rect.center.y,Screen.width,Screen.height);
            }
            return 0;
        }
        internal void Hide(DrawModule board)
        {
            if (!ReferenceEquals(board,_board) || _root==null) { Reset(); return; }
            if (!_visible) return;
            Close();
            _left.Edge.gameObject.SetActive(false); _right.Edge.gameObject.SetActive(false);
            _visible=false;
        }

        internal bool Update(DrawModule board,FillChoice choice)
        {
            if (!ReferenceEquals(_board,board) || _nativeButton==null || _root==null || _hub==null ||
                _picker==null || !ReferenceEquals(DrawingEditCoordinator.ToolHub.GetValue(board),_hub))
            {
                Reset();
                if (!Bind(board,choice)) return false;
            }
            if (!(_nativeButton.isActiveAndEnabled && _nativeButton.IsInteractable() && board.ActiveDrawTool==DrawModule.DrawTool.Brush))
            {
                Hide(board);
                return false;
            }
            if (!BrushPaletteBridge.OptionOrigin(false,choice.Selection,out var origin))
            {
                Hide(board);
                return true;
            }
            _root.anchoredPosition=origin;
            _visible=true;
            if (_choice.PickerDismissed(_toggle!=null && _toggle.Toggled && _popup!=null && _popup.gameObject.activeInHierarchy)) Close();
            if (_choice.Dragging) ShowRing();
            Show();
            return true;
        }

        private bool Bind(DrawModule board,FillChoice choice)
        {
            var hub=DrawingEditCoordinator.ToolHub.GetValue(board) as DrawingToolHub;
            if (hub==null || !(Brush?.GetValue(hub) is ToggleClick brush) || brush==null ||
                !(Picker?.GetValue(hub) is ColorPicker picker) || picker==null) return false;
            var anchor=BrushPaletteBridge.OptionParent;
            if (anchor==null || brush.GetComponent<Button>()==null) return false;
            _board=board; _choice=choice; _hub=hub; _picker=picker;
            _nativeButton=brush.GetComponent<Button>();
            _root=Rect(anchor,"Gradient options",0,0);
            _round=Paper();
            _left=Option(3,"起始色",0,34,()=>Open(0));
            _right=Option(4,"终点色",40,34,()=>Open(1));
            _left.Edge.gameObject.SetActive(false);
            _right.Edge.gameObject.SetActive(false);
            _a=ImageAt(_left.Edge.rectTransform,"Start",0,24,_round);
            _b=ImageAt(_right.Edge.rectTransform,"End",0,24,_round);
            return true;
        }
        private static RectTransform Rect(RectTransform parent,string name,float x,float size)
        {
            var go=new GameObject(name,typeof(RectTransform)) {layer=parent.gameObject.layer,hideFlags=HideFlags.DontSave};
            var rt=(RectTransform)go.transform;
            rt.SetParent(parent,false);
            rt.anchorMin=rt.anchorMax=rt.pivot=new Vector2(.5f,.5f);
            rt.sizeDelta=Vector2.one*size;
            rt.anchoredPosition=new Vector2(x,0);
            return rt;
        }
        private static Image ImageAt(RectTransform parent,string name,float x,float size,Sprite sprite)
        {
            var image=Rect(parent,name,x,size).gameObject.AddComponent<Image>();
            image.raycastTarget=false; image.sprite=sprite;
            return image;
        }
        private ToolOption Option(int index,string name,float x,float size,UnityEngine.Events.UnityAction action)
        {
            var edge=ImageAt(_root,name,x,size,_round);
            edge.gameObject.tag="DrawingTool";
            edge.raycastTarget=true;
            var inner=ImageAt(edge.rectTransform,"Paper",0,size-4,_round);
            var button=edge.gameObject.AddComponent<Button>();
            button.targetGraphic=inner;
            button.navigation=new Navigation {mode=Navigation.Mode.None};
            button.onClick.AddListener(action);
            var drag=edge.gameObject.AddComponent<SwatchDrag>();
            drag.Owner=this;
            drag.Index=index-3;
            _hints[index]=edge.gameObject.AddComponent<SelectionHint>();
            return new ToolOption(edge,inner);
        }
        private void Show()
        {
            _left.Edge.gameObject.SetActive(true); _right.Edge.gameObject.SetActive(true);
            _left.Highlight(_choice.HighlightedStop==0);
            _right.Highlight(_choice.HighlightedStop==1);
            _a.color=_choice.Start; _b.color=_choice.End;
        }
        internal static Color RingPixel(int x,int y)
        {

            float dx=x-16f,dy=y-16f;
            float r=(float)Math.Sqrt(dx*dx+dy*dy);

            var color=Color.Lerp(Color.white,Color.black,Mathf.Clamp01(r-5f));
            color.a=Mathf.Clamp01(Math.Min(r-3.5f,8f-r));
            return color;
        }
        private void ShowRing()
        {
            if (_replacedCursor==GameCursors.Current) return;
            if (_ring==null)
            {
                _ring=new Texture2D(32,32,TextureFormat.RGBA32,false) {hideFlags=HideFlags.HideAndDontSave};
                var pixels=new Color32[32*32];
                for (int i=0;i<pixels.Length;i++) pixels[i]=RingPixel(i%32,i/32);
                _ring.SetPixels32(pixels);
                _ring.Apply(false,false);
            }
            _replacedCursor=GameCursors.Current;
            Cursor.SetCursor(_ring,new Vector2(16,16),CursorMode.Auto);
        }
        internal bool BeginDrag(int index)
        {
            if (!_visible || _board==null || _board.ActiveDrawTool!=DrawModule.DrawTool.Brush ||
                !_choice.BeginDrag(index)) return false;
            try
            {
                EndPicker();
                ShowRing();
                Show();
                return true;
            }
            catch
            {
                EndDrag(false);
                throw;
            }
        }
        internal void EndDrag(bool released)
        {
            Color? sample=null;
            try
            {
                if (released && _visible && _choice.Dragging && Application.isFocused && _board!=null && !_board.HasSubmitted &&
                    _board.ActiveDrawTool==DrawModule.DrawTool.Brush && DrawingEditCoordinator.IsActive(_board) &&
                    !ReconnectDrawingBridge.BlocksDrawingInput(_board)) {
                    int rgb=DropperBridge.TryPickDrawableColor(_board,0);
                    if (rgb>=0) sample=new Color32((byte)(rgb>>16),(byte)(rgb>>8),(byte)rgb,255);
                }
            }
            finally
            {
                _choice?.EndDrag(sample);
                if (_replacedCursor.HasValue)
                {
                    _replacedCursor=null;
                    GameCursors.SetCursor(GameCursors.Current,true);

                }
            }
        }
        private void Open(int index)
        {
            if (!_visible || _choice.Dragging || _board==null || _board.ActiveDrawTool!=DrawModule.DrawTool.Brush || _picker==null) return;
            if (_choice.PickerOpen && _choice.Editing==index) { Close(); Show(); return; }
            EndPicker();
            _choice.Edit(index);
            if (!_choice.PickerOpen)
            {
                Show();
                return;
            }
            if (!QuickPaletteBridge.TryResolvePalette(_board,out var toggle,out var popup)) { Close(); return; }
            _toggle=toggle; _popup=popup;
            _position=_popup.anchoredPosition3D;
            _opened=!_toggle.Toggled && !_popup.gameObject.activeSelf;
            if (_opened) _toggle.ForceToggleOn();
            if (!_toggle.Toggled || !_popup.gameObject.activeInHierarchy) { Close(); return; }
            Canvas.ForceUpdateCanvases();
            var right=_right.Edge.rectTransform;
            var target=right.TransformPoint(new Vector3(right.rect.xMax+14,0,0));
            _popup.position+=target-_popup.TransformPoint(new Vector3(_popup.rect.xMin,_popup.rect.center.y,0));
            _hub.ExternalFirstPick();

            _hub.ForwardColorChoice(index==0 ? _choice.Start : _choice.End);
            _picker.OnColorChanged.AddListener(Pick);
            Show();
        }
        private void Pick(Color color)
        {
            if (_board!=null && _board.ActiveDrawTool==DrawModule.DrawTool.Brush && _popup!=null && _popup.gameObject.activeInHierarchy)
                _choice.Changed(color);
        }
        private void EndPicker()
        {
            if (ReferenceEquals(_popup,null)) return;
            if (_picker!=null) _picker.OnColorChanged.RemoveListener(Pick);
            if (_popup!=null) _popup.anchoredPosition3D=_position;
            if (_opened && _toggle!=null && _toggle.Toggled) _toggle.UnToggle();
            if (_hub!=null && _picker!=null && _board!=null && !_board.HasSubmitted)
                _hub.ForwardColorChoice(_board.GetActiveColorToUse());
            _toggle=null; _popup=null; _opened=false;
        }
        internal void Close() { EndDrag(false); EndPicker(); _choice?.Close(); }
        internal void Reset()
        {
            Close();
            if (_root!=null) { _root.gameObject.SetActive(false); Object.Destroy(_root.gameObject); }
            Release(_round);
            if (_ring!=null) Object.Destroy(_ring);
            _ring=null;
            _round=null; _board=null; _hub=null; _choice=null; _nativeButton=null; _root=null;
            _picker=null; _left=_right=null; _a=_b=null;
            _visible=false;
            Array.Clear(_hints,0,_hints.Length);
        }
        private static void Release(Sprite sprite)
        {
            if (sprite==null) return;
            Object.Destroy(sprite.texture); Object.Destroy(sprite);
        }

        private static Sprite Paper()
        {
            var texture=new Texture2D(80,80,TextureFormat.RGBA32,false) {hideFlags=HideFlags.DontSave,wrapMode=TextureWrapMode.Clamp};
            var pixels=new Color32[80*80];
            for (int y=0;y<80;y++) for (int x=0;x<80;x++)
            {
                float dx=Math.Max(0,Math.Abs(x-39.5f)-23),dy=Math.Max(0,Math.Abs(y-39.5f)-23);
                pixels[y*80+x]=new Color(1,1,1,Mathf.Clamp01(16.5f-Mathf.Sqrt(dx*dx+dy*dy)));
            }
            texture.SetPixels32(pixels);
            texture.Apply(false,false);
            var sprite=Sprite.Create(texture,new UnityEngine.Rect(0,0,80,80),new Vector2(.5f,.5f),100,0,SpriteMeshType.FullRect);
            sprite.hideFlags=HideFlags.DontSave;
            return sprite;
        }
    }
}
