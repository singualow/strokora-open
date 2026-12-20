using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Strokora.GameBridge
{

    internal sealed class BrushToolClick : MonoBehaviour, IPointerDownHandler, IPointerClickHandler
    {
        internal DrawModule Board;
        internal bool Clicked;
        private bool _pressedOnBrush;

        public void OnPointerDown(PointerEventData data)
        {
            if (data.button == PointerEventData.InputButton.Left)
                _pressedOnBrush = Board != null && Board.ActiveDrawTool == DrawModule.DrawTool.Brush;
        }

        public void OnPointerClick(PointerEventData data)
        {
            if (data.button != PointerEventData.InputButton.Left) return;
            if (_pressedOnBrush && data.eligibleForClick) Clicked = true;
            _pressedOnBrush = false;
        }
    }

    internal static partial class BrushPaletteBridge
    {
        private static readonly FieldInfo Toggle = ReflectionHelper.FindField(typeof(DrawingToolHub),
            "BrushToggle", typeof(ToggleClick));
        private static readonly FieldInfo ToolsOwner = ReflectionHelper.FindField(typeof(DrawingToolHub),
            "DrawModule", typeof(DrawModule));
        private static readonly FieldInfo Thickness = ReflectionHelper.FindField(typeof(DrawingToolHub),
            "BrushThicknessSelector", typeof(GameObject));
        private static readonly FieldInfo ScaleTargets = ReflectionHelper.FindField(typeof(LineWeightTool),
            "ScaleTargets", typeof(Transform[]));
        private static readonly FieldInfo WidthSlider = ReflectionHelper.FindField(typeof(LineWeightTool),
            "Slider", typeof(Slider));
        private static readonly List<Image> ThicknessOverlays = new List<Image>();
        private static readonly FieldInfo Palette = ReflectionHelper.FindField(typeof(DrawModule),
            "PaletteManager", typeof(PaletteManager));
        private static readonly FieldInfo ExtendedPalette = ReflectionHelper.FindField(typeof(PaletteManager),
            "ExtendedPaletteHost", typeof(Transform));
        private static readonly FieldInfo ExitPrompt = ReflectionHelper.FindField(typeof(SketchbookDrawModule),
            "ExitPrompt", typeof(GameObject));
        private static readonly FieldInfo[] Controls = {
            ReflectionHelper.FindField(typeof(DrawingToolHub), "EraserToggle", typeof(ToggleClick)),
            ReflectionHelper.FindField(typeof(DrawingToolHub), "FillToggle", typeof(ToggleClick)),
            ReflectionHelper.FindField(typeof(DrawingToolHub), "ShapeToggle", typeof(ToggleClick)),
            ReflectionHelper.FindField(typeof(DrawingToolHub), "DropperToggle", typeof(ToggleClick)),
            ReflectionHelper.FindField(typeof(DrawingToolHub), "RGBSelectorButton", typeof(Button)),
            ReflectionHelper.FindField(typeof(DrawingToolHub), "NormalCornerButtonsHolder", typeof(GameObject))
        };
        private static readonly int[] Frame = new int[15];
        private static readonly List<RectTransform> Rails = new List<RectTransform>();
        private static DrawModule _board;
        private static DrawingToolHub _hub;
        private static BrushToolClick _click;
        private static Button _button;
        private static Image _icon, _underline, _selectionBorder, _shade;
        private static CanvasRenderer _whiteUnderlay;
        private static float _originalWhiteAlpha;
        private static Sprite _originalIcon;
        private static bool _underlineEnabled, _shadeEnabled;
        private static Vector2 _iconSize;
        private static Texture2D _atlas;

        private static IntPtr _atlasBytes;
        private static int _atlasSize;
        private static readonly Sprite[] Icons = new Sprite[Lasso+1];
        private const int SketchIconPixels=54;

        private static void BindIcon()
        {
            if (_rect == null) return;
            var icon = _rect.Find("Icon")?.GetComponent<Image>();
            var line = _rect.Find("Line")?.GetComponent<Image>();
            if (icon == null || line == null) return;
            if (_atlas == null) {
                if (_atlasBytes == IntPtr.Zero) return;
                var png = new byte[_atlasSize];
                System.Runtime.InteropServices.Marshal.Copy(_atlasBytes, png, 0, png.Length);
                var texture = new Texture2D(2,2,TextureFormat.RGBA32,true) { hideFlags=HideFlags.DontSave };
                if (!ImageConversion.LoadImage(texture,png,true) ||
                    texture.width!=384 || texture.height!=640) {
                    UnityEngine.Object.Destroy(texture);
                    return;
                }
                _atlas=texture;

                var centers = new (float x,float y)[] { (67,68.5f),(67.5f,69),(63,68),(70,65),(65,64),
                    (61.5f,64.5f),(63.5f,64),(59.5f,66),(61,63.5f),(64,64),(64,64),(64,64),(64,64) };
                for (int i=0;i<Icons.Length;i++) {
                    float x=128*(i%3)+centers[i].x, y=128*(i/3)+centers[i].y;
                    Icons[i]=Sprite.Create(texture,new Rect(x-55.5f,texture.height-y-55.5f,111,111),
                        new Vector2(.5f,.5f),100f,0,SpriteMeshType.FullRect);
                    Icons[i].hideFlags=HideFlags.DontSave;
                }
            }
            _icon=icon;
            _underline=line;
            _originalIcon=icon.sprite;
            _underlineEnabled=line.enabled;
            icon.sprite=Icons[(int)BrushStyle.Selected.Kind];
            line.enabled=false;

            if (_board is SketchbookDrawModule && _rect.Find("White")?.GetComponent<Image>() is Image white) {
                _whiteUnderlay=white.canvasRenderer;
                _originalWhiteAlpha=_whiteUnderlay.GetAlpha();
                _whiteUnderlay.SetAlpha(0f);
            }
            var selected=_rect.Find("Selected");
            _selectionBorder=selected?.GetComponent<Image>();
            if (_selectionBorder!=null) {
                var frame=_selectionBorder.rectTransform;
                _iconSize=icon.rectTransform.sizeDelta;
                if (frame.anchorMin==Vector2.zero && frame.anchorMax==Vector2.one) {
                    bool sketch=_board is SketchbookDrawModule;
                    if (icon.rectTransform.anchorMin==Vector2.zero && icon.rectTransform.anchorMax==Vector2.one)
                        icon.rectTransform.sizeDelta=((sketch ? SketchIconPixels : 56)-60)*.75f*Vector2.one;
                }
                _shade=selected.Find("Shade")?.GetComponent<Image>();
                if (_shade!=null) {
                    _shadeEnabled=_shade.enabled;
                    _shade.enabled=false;
                }
            }
        }
        private static RectTransform _rect, _palette, _round, _bottomBar, _widthDialog;
        private static long _generation;
        private static int _serial;
        private static int _baseSize;
        private static bool _available;
        private static UnityEngine.Object _sourceButton;

        public static bool BindingsReady(IntPtr atlasBytes, int atlasSize)
        {
            if (atlasBytes == IntPtr.Zero || atlasSize <= 0 || Toggle == null || ToolsOwner == null ||
                DrawingEditCoordinator.ToolHub == null || DrawingEditCoordinator.Line == null ||
                DrawingEditCoordinator.Shape == null || !PressureBridge.BindingsReady() || !PushBindingsReady())
                return false;
            _atlasBytes = atlasBytes;
            _atlasSize = atlasSize;
            return true;
        }

        private static bool CanEdit(DrawModule module) =>
            module != null && NativeLayerBridge.IsSupported(module) && DrawingEditCoordinator.IsActive(module) &&
            !GlobalVars.IsMobile && module.Prepared && module.CanDraw() && !GamePause.Paused &&
            !ReconnectDrawingBridge.BlocksDrawingInput(module) &&
            !(module is SketchbookDrawModule && ExitPrompt?.GetValue(module) is GameObject exit && exit.activeInHierarchy);

        private static void Bind(DrawModule module, DrawingToolHub hub, ToggleClick toggle)
        {
            Detach();
            _board = module;

            PressureBridge.BeforeBrushBoundary=BrushBoundary;
            _generation = DrawingEditCoordinator.Generation;
            _hub = hub;
            _sourceButton = toggle;
            _button = toggle.GetComponent<Button>() ?? toggle.GetComponentInParent<Button>();
            var target = _button != null ? _button.gameObject : toggle.gameObject;
            _rect = target.transform as RectTransform;
            BindIcon();
            _click = target.AddComponent<BrushToolClick>();
            _click.Board = module;
            _click.hideFlags = HideFlags.DontSave;

            if (Thickness?.GetValue(hub) is GameObject host && host!=null &&
                host.GetComponent<LineWeightTool>() is LineWeightTool tool &&
                ScaleTargets?.GetValue(tool) is Transform[] samples) {
                if (WidthSlider?.GetValue(tool) is Slider slider && slider!=null) {
                    _widthDialog = slider.transform.parent as RectTransform;
                    _width = new NativeWidth(slider,samples);
                }
                foreach (var sample in samples) {
                    if (sample==null || !(sample.GetComponent<Image>() is Image image) || !image.raycastTarget) continue;
                    ThicknessOverlays.Add(image);
                    image.raycastTarget=false;
                }
            }
            Rails.Clear();
            foreach (var field in Controls)
            {
                object obj = field?.GetValue(hub);
                var transform = obj is Component c && c != null ? c.transform :
                    obj is GameObject o && o != null ? o.transform : null;
                if (transform is RectTransform r) Rails.Add(r);
            }
            var manager = Palette?.GetValue(module) as PaletteManager;
            if (manager != null) _palette = ExtendedPalette?.GetValue(manager) as RectTransform;
            if (Controls[5]?.GetValue(hub) is GameObject bar && bar!=null) _bottomBar=bar.transform as RectTransform;
            if ((module is ChainDrawModule || module is ComicDrawModule) && RoundInfoDisplay.Instance!=null)
                _round=RoundInfoDisplay.Instance.transform as RectTransform;
            _baseSize = DrawModule.BrushSize.Value;
            if (++_serial <= 0) _serial = 1;

            Frame[0] = _serial;
            Frame[1] = module is SketchbookDrawModule ? 1 : module is LobbyDrawModule ? 2 :
                module is ComicDrawModule ? 3 : module is SyncDrawModule ? 4 : 5;
        }

        static partial void ReleasePolygonIcons();

        private static void Detach()
        {
            _width?.Dispose();
            _width=null;
            if (_icon!=null) {
                _icon.sprite=_originalIcon;
                if (!ReferenceEquals(_selectionBorder,null)) _icon.rectTransform.sizeDelta=_iconSize;
            }
            if (_underline!=null) _underline.enabled=_underlineEnabled;
            if (_whiteUnderlay!=null) _whiteUnderlay.SetAlpha(_originalWhiteAlpha);
            _whiteUnderlay=null;
            if (_shade!=null) _shade.enabled=_shadeEnabled;
            _icon=_underline=_selectionBorder=_shade=null;
            _originalIcon=null;
            PositionOptions(-1,0,0);
            LeaveTool();
            ReleasePolygonIcons();
            CancelPush();
            ReleaseIndex();
            PressureBridge.ClearTintIndex();
            BrushStyle.Selected = default;

            PressureBridge.BeforeBrushBoundary=null;
            if (_click != null) {
                _click.enabled = false;
                UnityEngine.Object.Destroy(_click);
            }
            foreach (var image in ThicknessOverlays)
                if (image!=null) image.raycastTarget=true;
            ThicknessOverlays.Clear();
            _click = null;
            _button = null;
            _sourceButton = null;
            _rect = _palette = _round = _bottomBar = _widthDialog = null;
            _hub = null;
            _board = null;
            Rails.Clear();
            _generation = 0;
        }

        public static int[] Tick(bool available, bool expanded, int tool=-1, int x=0, int y=0)
        {
            DrawingEditCoordinator.CheckThread();
            _available = available && Application.isFocused && !InputFocusManager.AnyInputFieldSelected;
            var module = DrawModule.DrawModuleInstance;
            if (module == null || !NativeLayerBridge.IsSupported(module) || !DrawingEditCoordinator.IsActive(module)) {
                if (!ReferenceEquals(_board, null)) Detach();
                return null;
            }
            if (module is SketchbookDrawModule sketch && sketch.IsCroppingModeEnabled ||
                !CanEdit(module) || !DrawingEditCoordinator.Observe(module)) return Hidden();
            var hub = DrawingEditCoordinator.ToolHub.GetValue(module) as DrawingToolHub;
            if (hub == null || !ReferenceEquals(ToolsOwner.GetValue(hub), module)) return Hidden();
            var toggle = Toggle.GetValue(hub) as ToggleClick;
            if (toggle == null) return Hidden();
            if (_click == null || !ReferenceEquals(module, _board) || !ReferenceEquals(hub, _hub) ||
                !ReferenceEquals(toggle, _sourceButton) || _generation != DrawingEditCoordinator.Generation)
                Bind(module,hub,toggle);

            bool clicked = _click.Clicked;
            _click.Clicked = false;
            PositionOptions(expanded ? tool : -1,x,y);
            TickPolygon();
            int hint=FillBridge.TickGradient(module, _available);
            Frame[14]=expanded ? (_polygon?.ScopeHint() ?? hint) : 0;
            int active=_polygon!=null ? 64 | (_lasso ? 2048 : 0) : FillBridge.GradientFlags(module);
            if (_icon!=null) {
                int index=(active&64)!=0 ? (_lasso ? Lasso : Selection) : active==0 ? (int)BrushStyle.Selected.Kind :
                    (active&1024)!=0 ? RegionGradient : Gradient;
                if (_icon.sprite!=Icons[index]) _icon.sprite=Icons[index];
            }
            MaintainPush(module, _available && active==0);

            if (!clicked && !expanded) {
                Frame[2] = Frame[3] = 0;
                Frame[11] = DrawModule.BrushSize.Value;
                Frame[13] = (active==0 && module.ActiveDrawTool == DrawModule.DrawTool.Brush ? 1 : 0) |
                    (Busy(module) ? 4 : 0) | (CanPush(module) ? 16 : 0) | (BrushBridge.Extended ? 32 : 0) |
                    active;
                return Frame;
            }

            if (!Application.isFocused || !hub.isActiveAndEnabled || (_button != null && !_button.IsInteractable()) ||
                !NativeLayerBridge.TryGetScreenBounds(_rect, out var brush) || brush.width < 4 || brush.height < 4)
                return Hidden();
            int width = Screen.width, height = Screen.height;
            if (width < 1 || height < 1 || brush.xMax <= 0 || brush.yMax <= 0 ||
                brush.xMin >= width || brush.yMin >= height) return Hidden();
            int mode = Frame[1];

            float rail = brush.xMax;
            float top = 0, bottom = height;
            foreach (var control in Rails) {
                if (!NativeLayerBridge.TryGetScreenBounds(control, out var bounds)) continue;
                if (bounds.width < brush.width * 2.3f && Mathf.Abs(bounds.center.x-brush.center.x) < brush.width*.6f)
                    rail = Mathf.Max(rail, bounds.xMax);
                else if (bounds.xMin < rail + brush.width*1.6f && bounds.xMax > rail && bounds.height < height*.28f) {
                    if (bounds.yMax < brush.yMin) bottom = Mathf.Min(bottom, height-bounds.yMax);
                    if (bounds.yMin > brush.yMax) top = Mathf.Max(top, height-bounds.yMin);
                }
            }
            bool belowWidth = NativeLayerBridge.TryGetScreenBounds(_widthDialog,out var dialog) &&
                dialog.height < height*.3f && dialog.xMax > rail && dialog.xMin < rail+brush.width*2;
            if (belowWidth) top=Mathf.Max(top,height-dialog.yMin);
            if (NativeLayerBridge.TryGetScreenBounds(_palette, out var palette) &&
                palette.xMin < rail + brush.width*1.7f && palette.xMax > rail &&
                palette.yMax > 0 && palette.yMax < height*.35f)
                bottom = Mathf.Min(bottom, height-palette.yMax);

            if (mode==2) {

                top=Mathf.Max(top,height-brush.yMax-brush.height*2.85f);
                if (NativeLayerBridge.TryGetScreenBounds(module.DrawSurface.transform as RectTransform,out var lobbyPaper) &&
                    lobbyPaper.height>height*.4f) {
                    top=Mathf.Max(top,height-lobbyPaper.yMax+brush.height*.7f);
                    bottom=Mathf.Min(bottom,height-lobbyPaper.yMin);
                }
            }
            if (mode==1 || mode==2) bottom=Mathf.Min(bottom,height-brush.height*1.42f);
            if (mode==5 || mode==3) {
                if (NativeLayerBridge.TryGetScreenBounds(_round,out var clock) &&
                    clock.xMin < rail+brush.width*3f && clock.yMin>height*.65f)
                    top=Mathf.Max(top,height-clock.yMin);
                else top=Mathf.Max(top,height-brush.yMax-brush.height*2f);
            }
            if (mode==3) bottom=Mathf.Min(bottom,height-brush.height*2.85f);
            if (mode==4) {

                if (NativeLayerBridge.TryGetScreenBounds(module.DrawSurface.transform as RectTransform,out var paper)) {
                    top=Mathf.Max(top,height-paper.yMax);
                    bottom=Mathf.Min(bottom,height-paper.yMin);
                    if (paper.xMin>rail && paper.xMin<rail+brush.width*2f) rail=paper.xMin;
                }
            }
            if (NativeLayerBridge.TryGetScreenBounds(_bottomBar,out var buttons) &&
                buttons.yMax>0 && buttons.yMax<height*.28f) bottom=Mathf.Min(bottom,height-buttons.yMax);

            Frame[2] = width; Frame[3] = height;
            Frame[4] = Mathf.RoundToInt(brush.xMin); Frame[5] = Mathf.RoundToInt(height-brush.yMax);
            Frame[6] = Mathf.RoundToInt(brush.xMax); Frame[7] = Mathf.RoundToInt(height-brush.yMin);
            Frame[8] = Mathf.RoundToInt(rail); Frame[9] = Mathf.RoundToInt(top); Frame[10] = Mathf.RoundToInt(bottom);
            Frame[11] = DrawModule.BrushSize.Value;
            Color32 rgb = module.GetActiveColorToUse();
            Frame[12] = rgb.r << 16 | rgb.g << 8 | rgb.b;
            Frame[13] = (active==0 && module.ActiveDrawTool == DrawModule.DrawTool.Brush ? 1 : 0) |
                (clicked ? 2 : 0) | (Busy(module) ? 4 : 0) | (belowWidth ? 8 : 0) |
                (CanPush(module) ? 16 : 0) | (BrushBridge.Extended ? 32 : 0) |
                active | ToolFlags();
            return Frame;
        }

        private static bool Busy(DrawModule module) => DrawingEditCoordinator.IsBusy ||
            DrawingEditCoordinator.Line.GetValue(module) is DrawableLine line && line != null || Pushing;

        private static int[] Hidden()
        {
            PositionOptions(-1,0,0);
            LeaveTool();
            CancelPush();
            if (_click != null) _click.Clicked = false;
            if (_board == null) return null;
            Array.Clear(Frame, 2, Frame.Length-2);
            return Frame;
        }

        private const int Gradient=(int)BrushKind.Push+1, RegionGradient=Gradient+1, Selection=Gradient+2, Lasso=Gradient+3;
        private static bool _lasso;

        private static void TickPolygon()
        {
            if (_polygon==null) return;

            if (_board.ActiveDrawTool!=DrawModule.DrawTool.Brush || !Application.isFocused ||
                _board.SpecialMode!=GameSpecialMode.Normal || !_hub.isActiveAndEnabled) {
                ResetPolygon();
                return;
            }
            try { _polygon.Tick(); }
            catch { ResetPolygon(); throw; }
        }

        private static int ToolFlags() =>
            (FillBridge.CanPickGradient(_board) ? 128 : 0) |
            (_board.SpecialMode==GameSpecialMode.Normal ? 256 : 0);

        private static void LeaveTool()
        {
            ResetPolygon();
            if (!ReferenceEquals(_board,null)) FillBridge.LeaveBrushGradient(_board);
        }

        private static bool PickTool(int kind)
        {
            if ((ToolFlags() & (kind>=Selection ? 256 : 128))==0) return false;
            if (_board.ActiveDrawTool!=DrawModule.DrawTool.Brush) _board.ActivateTool(DrawModule.DrawTool.Brush);
            if (_board.ActiveDrawTool!=DrawModule.DrawTool.Brush) return false;
            if (kind>=Selection) {
                FillBridge.LeaveBrushGradient(_board);
                if (_lasso!=(kind==Lasso)) {
                    ResetPolygon();
                    _lasso=kind==Lasso;
                }
                BeginSelection();
            } else {
                if (!FillBridge.PickGradient(_board,kind==RegionGradient)) return false;
                ResetPolygon();
            }
            return true;
        }

        public static bool Configure(int serial, int kind, int width, int pressure, int smoothing,
            int first, int second, int third, int fourth, bool activate)
        {
            if (serial != _serial || (uint)kind > Lasso || _board == null ||
                !ReferenceEquals(_board, DrawModule.DrawModuleInstance) || !CanEdit(_board) || Busy(_board)) return false;
            if (kind>=Gradient) return activate && PickTool(kind);
            if (!BrushStyle.AllowedOn(_board, (BrushKind)kind) ||
                (kind == (int)BrushKind.Push && !CanPush(_board))) return false;
            if (activate) LeaveTool();
            if (activate && _board.ActiveDrawTool != DrawModule.DrawTool.Brush)
                _board.ActivateTool(DrawModule.DrawTool.Brush);
            if (_board.ActiveDrawTool != DrawModule.DrawTool.Brush) return false;
            if (BrushStyle.Selected.Kind == BrushKind.Ordinary && kind != 0)
                _baseSize = DrawModule.BrushSize.Value;
            if (kind != (int)BrushStyle.Selected.Kind) {
                ReleaseIndex();
            }
            if (width == 0 && kind == 0 && activate) width = _baseSize;
            if (width > 0 && width != DrawModule.BrushSize.Value)
                _hub.ForwardLineWeight((byte)Mathf.Clamp(width, 1, 99));
            BrushStyle.Selected = new BrushStyle((BrushKind)kind,pressure,smoothing,first,second,third,fourth);
            if (_icon!=null) _icon.sprite=Icons[kind];
            return true;
        }

        public static void Start(DrawModule module)
        {
            var style = BrushStyle.For(module);
            if (!ReferenceEquals(module,_board) || !style.CanStamp || PressureBridge.IsActive(module) ||
                !(DrawingEditCoordinator.Line.GetValue(module) is DrawableLine line))
                return;
            if (StraightLineBridge.OwnsStroke(line)) return;

            if (PressureBridge.BeginStroke(module,line.BrushSize,false,false,false,false))
                PressureBridge.UseFixedWidth();
        }

        public static void Stop()
        {
            if (_board != null && BrushStyle.Selected.Kind != BrushKind.Ordinary) {
                if (PressureBridge.IsActive(_board)) PressureBridge.FinishEnhancedStroke();
                if (_hub != null && _baseSize > 0) _hub.ForwardLineWeight((byte)_baseSize);
            }
            Detach();
            for (int i=0;i<Icons.Length;i++) {
                if (Icons[i]!=null) UnityEngine.Object.Destroy(Icons[i]);
                Icons[i]=null;
            }
            if (_atlas!=null) UnityEngine.Object.Destroy(_atlas);
            _atlas=null;
        }
    }
}
