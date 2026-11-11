using System;
using System.Globalization;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class CanvasTransformBridge
    {
        private const int ConMaximumCoordinate = ushort.MaxValue;

        private static readonly FieldInfo LobbyDrawingUiField =
            ReflectionHelper.FindField(typeof(LobbyDrawModule), "DrawingUI", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo ComicOverviewToggle = ReflectionHelper.FindField(
            typeof(ComicDrawModule), "FocusOverviewToggle", typeof(ToggleClick));
        private static RectTransform _comicBottomTools, _comicCornerTools;
        private static readonly Vector3[] SurfaceCorners = new Vector3[4];

        private static DrawModule _module;
        private static RectTransform _surface;
        private static float _zoom = CanvasTransformPolicy.ConMinimumZoom;
        private static Vector2 _screenOffset;
        private static Matrix4x4 _worldToSourceMatrix = Matrix4x4.identity;
        private static readonly CanvasFillSelection FillSelection = new CanvasFillSelection();
        private static readonly CanvasContentRenderer Content = new CanvasContentRenderer();
        private static float _nativeBrushZoom;
        private static float? _appliedBrushZoom;
        private static Camera _comicCamera;
        private static Vector3 _comicOrigin, _appliedPosition;
        private static float _comicSize, _appliedSize;
        private static Rect _comicFrame;
        private static int _comicWidth, _comicHeight;

        private static bool OwnsCameraView() => _comicCamera != null &&
            _comicCamera.transform.position == _appliedPosition &&
            Mathf.Approximately(_comicCamera.orthographicSize, _appliedSize);

        private static void ReleaseComicView()
        {
            if (OwnsCameraView()) {
                _comicCamera.transform.position = _comicOrigin;
                _comicCamera.orthographicSize = _comicSize;
            }
            _comicCamera = null;
        }

        public static int IsSupported()
        {
            return CanvasFillSelection.BindingsReady && CanvasContentRenderer.BindingsReady
                ? 1
                : 0;
        }

        public static string Tick(
            DrawModule drawModule,
            bool shouldKeepTransform,
            int wheelSteps,
            int navigationLeft,
            int navigationTop,
            int dragDeltaX,
            int dragDeltaY,
            int cursorX,
            int cursorY,
            int clientWidth,
            int clientHeight)
        {
            try
            {
                drawModule = ResolveActiveModule(drawModule);
                if (!EnsureModule(drawModule))
                {
                    Reset();
                    return string.Empty;
                }

                bool comic = drawModule is ComicDrawModule;
                if (comic && _comicCamera != null &&
                    (!OwnsCameraView() || _comicWidth != clientWidth || _comicHeight != clientHeight))
                    ResetViewState();
                Rect renderRect;
                drawModule.DrawSurface.ForceInit();
                if (clientWidth <= 0 || clientHeight <= 0 ||
                    !TryGetClientRect(_surface, out renderRect, comic))
                {
                    ResetViewState();
                    return string.Empty;
                }

                Rect presentation = CanvasRenderPolicy.Presentation(Screen.width, Screen.height, clientWidth, clientHeight);
                Rect canvasRect = CanvasRenderPolicy.ToClient(renderRect, presentation, Screen.width, Screen.height);
                if (comic && _comicCamera != null) canvasRect = _comicFrame;
                Rect mapRect = CanvasRenderPolicy.MiniMap(canvasRect, drawModule is SketchbookDrawModule);

                bool pointerAvailable =
                    CanvasTransformPolicy.IsClientPointerAvailable(
                        cursorX, cursorY, clientWidth, clientHeight);
                Vector2 pointer = new Vector2(cursorX, cursorY);
                bool pointerOver = pointerAvailable && (comic
                    ? renderRect.Contains(new Vector2((cursorX - presentation.x) * Screen.width / presentation.width,
                        (cursorY - presentation.y) * Screen.height / presentation.height))
                    : canvasRect.Contains(pointer));

                if (!shouldKeepTransform)
                {
                    ResetViewState();
                }
                else
                {
                    if (pointerOver && wheelSteps != 0 && (comic ? ComicDrawModule.IsDirectlyOverActiveDrawSurface()
                        : DrawModule.IsDirectlyOverDrawSurface())) {
                        ApplyZoom(canvasRect, wheelSteps, pointer);
                    }
                    if (navigationLeft >= 0 && navigationTop >= 0)
                        ApplyNavigation(
                            canvasRect, navigationLeft, navigationTop);
                    if (dragDeltaX != 0 || dragDeltaY != 0)
                    {
                        _screenOffset = CanvasTransformPolicy.DragOffset(
                            canvasRect,
                            _zoom,
                            _screenOffset,
                            new Vector2(dragDeltaX, dragDeltaY));
                    }
                }

                Rect view = CanvasTransformPolicy.CalculateSourceView(
                    canvasRect, _zoom, _screenOffset);
                if (comic && _zoom > CanvasTransformPolicy.ConMinimumZoom)
                {
                    var controller = ComicCameraController.Instance;
                    var camera = Camera.main;
                    if (controller == null || camera == null || !camera.orthographic) { Reset(); return string.Empty; }
                    if (_comicCamera == null) {
                        _comicCamera = camera;
                        _comicOrigin = camera.transform.position;
                        _comicSize = camera.orthographicSize;
                        _comicWidth = clientWidth;
                        _comicHeight = clientHeight;
                        _comicFrame = canvasRect;
                    }
                    Vector2 center = canvasRect.center;
                    float scale = 2f * _comicSize / presentation.height;
                    Vector2 offset = (center - presentation.center) * (1f - 1f / _zoom) - _screenOffset / _zoom;
                    var position = new Vector2(_comicOrigin.x + offset.x * scale, _comicOrigin.y - offset.y * scale);
                    if (!OwnsCameraView() || camera.transform.position.x != position.x ||
                        camera.transform.position.y != position.y || !Mathf.Approximately(camera.orthographicSize,_comicSize / _zoom))
                        controller.FocusCameraOnPosition(position, _comicSize / _zoom);
                    _appliedPosition = camera.transform.position;
                    _appliedSize = camera.orthographicSize;
                    if (!TryGetClientRect(_surface, out var fullPanelPixels, true)) { Reset(); return string.Empty; }
                    mapRect = PositionComicMap((ComicDrawModule)drawModule, mapRect, presentation);
                    Content.Update(drawModule, _surface, fullPanelPixels, view, presentation, mapRect, comicMapOnly: true);
                }
                else if (_zoom > CanvasTransformPolicy.ConMinimumZoom)
                {
                    if (!ConfigureMapping(view))
                    {
                        ResetViewState();
                        return string.Empty;
                    }
                    Content.Update(drawModule, _surface, renderRect, view, canvasRect, mapRect);
                }
                else
                {
                    ReleaseComicView();
                    _worldToSourceMatrix = Matrix4x4.identity;
                    Content.Reset();
                }
                UpdateBrushCursorZoom(_zoom, comic);
                FillSelection.Update(drawModule, !comic && _zoom > CanvasTransformPolicy.ConMinimumZoom);

                return string.Join(",", new[]
                {
                    "1",
                    Normalize(mapRect.x, clientWidth),
                    Normalize(mapRect.y, clientHeight),
                    Normalize(mapRect.width, clientWidth),
                    Normalize(mapRect.height, clientHeight),
                    ((int)Math.Round(_zoom * 100.0f)).ToString(
                        CultureInfo.InvariantCulture),
                    Normalize(canvasRect.x, clientWidth),
                    Normalize(canvasRect.y, clientHeight),
                    Normalize(canvasRect.width, clientWidth),
                    Normalize(canvasRect.height, clientHeight),
                    Normalize(view.x, 1.0f),
                    Normalize(view.y, 1.0f),
                    Normalize(view.width, 1.0f),
                    Normalize(view.height, 1.0f),
                    FormatFloat(_worldToSourceMatrix.m00),
                    FormatFloat(_worldToSourceMatrix.m01),
                    FormatFloat(_worldToSourceMatrix.m03),
                    FormatFloat(_worldToSourceMatrix.m10),
                    FormatFloat(_worldToSourceMatrix.m11),
                    FormatFloat(_worldToSourceMatrix.m13)
                });
            }
            catch
            {
                Reset();
                return string.Empty;
            }
        }

        public static void Reset()
        {
            _module = null;
            _comicBottomTools = _comicCornerTools = null;
            _surface = null;
            ResetViewState();
        }

        internal static void UpdateBrushCursorZoom(float canvasZoom, bool comic)
        {
            if (!comic && canvasZoom > CanvasTransformPolicy.ConMinimumZoom) {
                float current = BrushCursor.Zoom;
                if (!_appliedBrushZoom.HasValue || current != _appliedBrushZoom.Value)
                    _nativeBrushZoom = current;
                float target = _nativeBrushZoom * canvasZoom;
                if (current != target) BrushCursor.Zoom = target;
                _appliedBrushZoom = target;
            } else if (_appliedBrushZoom.HasValue) {
                if (BrushCursor.Zoom == _appliedBrushZoom.Value) BrushCursor.Zoom = _nativeBrushZoom;
                _appliedBrushZoom = null;
            }
        }

        public static Vector2 MapDisplayToSource(DrawModule module, Vector2 displayPoint)
        {
            return ReferenceEquals(_module, module) &&
                _zoom > CanvasTransformPolicy.ConMinimumZoom
                ? (Vector2)_worldToSourceMatrix.MultiplyPoint3x4(displayPoint)
                : displayPoint;
        }

        private static DrawModule ResolveActiveModule(DrawModule requested)
        {
            if (IsSupportedModule(requested))
                return requested;
            LobbyDrawModule lobby = LobbyDrawModule.Instance;
            if (IsSupportedModule(lobby))
                return lobby;
            DrawModule singleton = DrawModule.DrawModuleInstance;
            return IsSupportedModule(singleton) ? singleton : null;
        }

        private static bool IsSupportedModule(DrawModule drawModule)
        {
            if (drawModule == null || drawModule.gameObject == null ||
                !drawModule.gameObject.activeInHierarchy)
            {
                return false;
            }
            if (!IsSupportedModuleType(drawModule.GetType(), drawModule.SpecialMode))
                return false;
            if (drawModule is ComicDrawModule comic) return comic.IsActive && comic.CanDraw();
            LobbyDrawModule lobby = drawModule as LobbyDrawModule;
            if (lobby == null) return true;
            if (LobbyDrawingUiField == null) return false;
            try
            {
                GameObject drawingUi =
                    LobbyDrawingUiField.GetValue(lobby) as GameObject;
                return drawingUi != null && drawingUi.activeInHierarchy;
            }
            catch
            {
                return false;
            }
        }

        internal static bool IsSupportedModuleType(Type type, GameSpecialMode mode) => type != null &&
            (typeof(ChainDrawModule).IsAssignableFrom(type) || typeof(LobbyDrawModule).IsAssignableFrom(type) ||
                mode != GameSpecialMode.PixelArt && (typeof(SketchbookDrawModule).IsAssignableFrom(type) ||
                    typeof(SyncDrawModule).IsAssignableFrom(type) || typeof(ComicDrawModule).IsAssignableFrom(type)));

        private static bool EnsureModule(DrawModule drawModule)
        {
            if (drawModule == null || drawModule.DrawSurface == null ||
                drawModule.HasSubmitted)
            {
                return false;
            }
            RectTransform surface =
                drawModule.DrawSurface.transform as RectTransform;
            if (surface == null)
                return false;
            if (ReferenceEquals(_module, drawModule) &&
                ReferenceEquals(_surface, surface))
            {
                return true;
            }
            _module = drawModule;
            _comicBottomTools = _comicCornerTools = null;
            _surface = surface;
            ResetViewState();
            return true;
        }

        private static Rect PositionComicMap(ComicDrawModule comic, Rect map, Rect presentation)
        {
            if (_comicBottomTools == null || _comicCornerTools == null) {
                var toggle = ComicOverviewToggle?.GetValue(comic) as ToggleClick;
                _comicBottomTools = toggle == null ? null : toggle.transform.parent as RectTransform;
                _comicCornerTools = _comicBottomTools?.parent?.Find("CornerButtons") as RectTransform;
            }
            if (_comicBottomTools == null || _comicCornerTools == null) return map;
            var canvas = _comicBottomTools.GetComponentInParent<Canvas>()?.rootCanvas;
            if (canvas == null || !(canvas.transform is RectTransform root) ||
                root.rect.width <= 0f || root.rect.height <= 0f) return map;
            Rect pixels = canvas.pixelRect;
            Rect bottom = ToolbarRect(_comicBottomTools, root, pixels);
            Rect corner = ToolbarRect(_comicCornerTools, root, pixels);

            bottom = CanvasRenderPolicy.ToClient(bottom, presentation, Screen.width, Screen.height);
            corner = CanvasRenderPolicy.ToClient(corner, presentation, Screen.width, Screen.height);
            return CanvasRenderPolicy.ComicMiniMap(map, bottom, corner);
        }

        private static Rect ToolbarRect(RectTransform toolbar, RectTransform root, Rect pixels)
        {
            toolbar.GetWorldCorners(SurfaceCorners);
            return CanvasRenderPolicy.ToolbarScreenRect(SurfaceCorners, root.worldToLocalMatrix,
                root.rect, pixels, Screen.height);
        }

        private static bool ConfigureMapping(Rect sourceView)
        {
            if (_surface == null)
                return false;
            _surface.GetWorldCorners(SurfaceCorners);
            Vector2 bottomLeft = SurfaceCorners[0];
            Vector2 topLeft = SurfaceCorners[1];
            Vector2 topRight = SurfaceCorners[2];
            _worldToSourceMatrix =
                CanvasTransformPolicy.CalculateWorldToSource(
                    topLeft, topRight, bottomLeft, sourceView);
            return CanvasTransformPolicy.IsFinite(_worldToSourceMatrix);
        }

        private static void ApplyZoom(
            Rect canvasRect,
            int wheelSteps,
            Vector2 pointer)
        {
            float oldZoom = _zoom;
            _zoom = CanvasTransformPolicy.ApplyWheel(oldZoom, wheelSteps);
            if (!Mathf.Approximately(oldZoom, _zoom))
            {
                _screenOffset = CanvasTransformPolicy.AnchorOffset(
                    canvasRect,
                    oldZoom,
                    _zoom,
                    _screenOffset,
                    pointer);
            }
        }

        private static void ApplyNavigation(
            Rect canvasRect,
            int normalizedLeft,
            int normalizedTop)
        {
            _screenOffset = CanvasTransformPolicy.OffsetForSourceView(
                canvasRect,
                _zoom,
                Mathf.Clamp01(normalizedLeft / (float)ConMaximumCoordinate),
                Mathf.Clamp01(normalizedTop / (float)ConMaximumCoordinate));
        }

        private static void ResetViewState()
        {
            UpdateBrushCursorZoom(CanvasTransformPolicy.ConMinimumZoom, false);
            ReleaseComicView();
            FillSelection.Reset();
            Content.Reset();
            _zoom = CanvasTransformPolicy.ConMinimumZoom;
            _screenOffset = Vector2.zero;
            _worldToSourceMatrix = Matrix4x4.identity;
        }

        internal static float DisplayedLongSidePixels(DrawModule module, int clientWidth, int clientHeight)
        {
            module = ResolveActiveModule(module);
            if (module == null || !module.isActiveAndEnabled || module.HasSubmitted || module.IsPixelArt ||
                module.DrawSurface == null || clientWidth <= 0 || clientHeight <= 0)
                return 0;
            var surface = module.DrawSurface.transform as RectTransform;
            if (!TryGetClientRect(surface, out Rect renderRect, module is ComicDrawModule)) return 0;
            Rect presentation = CanvasRenderPolicy.Presentation(Screen.width, Screen.height, clientWidth, clientHeight);
            Rect canvas = CanvasRenderPolicy.ToClient(renderRect, presentation, Screen.width, Screen.height);
            float zoom = ReferenceEquals(module, _module) && !(module is ComicDrawModule) ? _zoom : CanvasTransformPolicy.ConMinimumZoom;
            return Math.Max(canvas.width, canvas.height) * zoom;
        }

        private static bool TryGetClientRect(
            RectTransform transform,
            out Rect rect, bool comic = false)
        {
            rect = default(Rect);
            if (transform == null || Screen.width <= 0 || Screen.height <= 0)
                return false;
            transform.GetWorldCorners(SurfaceCorners);
            Camera camera = comic ? Camera.main : EventCamera(transform);
            float left = float.MaxValue;
            float right = float.MinValue;
            float bottom = float.MaxValue;
            float top = float.MinValue;
            for (int index = 0; index < SurfaceCorners.Length; ++index)
            {
                Vector2 point = RectTransformUtility.WorldToScreenPoint(
                    camera, SurfaceCorners[index]);
                left = Math.Min(left, point.x);
                right = Math.Max(right, point.x);
                bottom = Math.Min(bottom, point.y);
                top = Math.Max(top, point.y);
            }
            if (right <= left || top <= bottom)
                return false;
            rect = new Rect(
                left,
                Screen.height - top,
                right - left,
                top - bottom);
            return true;
        }

        private static Camera EventCamera(RectTransform transform)
        {
            Canvas canvas = transform == null
                ? null
                : transform.GetComponentInParent<Canvas>();
            if (canvas == null ||
                canvas.renderMode == RenderMode.ScreenSpaceOverlay)
            {
                return null;
            }
            return canvas.worldCamera == null ? Camera.main : canvas.worldCamera;
        }

        private static string Normalize(float value, float extent)
        {
            if (extent <= 0f)
                return "0";
            return Mathf.Clamp(
                    Mathf.RoundToInt(value / extent * ConMaximumCoordinate),
                    0,
                    ConMaximumCoordinate)
                .ToString(CultureInfo.InvariantCulture);
        }

        private static string FormatFloat(float value)
        {
            return value.ToString("R", CultureInfo.InvariantCulture);
        }
    }

    internal static class CanvasTransformPolicy
    {
        internal const float ConMinimumZoom = 1.0f;
        internal const float ConMaximumZoom = 8.0f;
        private const float ConZoomStep = 1.125f;

        internal static bool IsClientPointerAvailable(
            int cursorX,
            int cursorY,
            int clientWidth,
            int clientHeight)
        {
            return clientWidth > 0 && clientHeight > 0 &&
                cursorX >= 0 && cursorY >= 0 &&
                cursorX < clientWidth && cursorY < clientHeight;
        }

        internal static float ApplyWheel(float currentZoom, int wheelSteps)
        {
            float current = Mathf.Clamp(
                currentZoom, ConMinimumZoom, ConMaximumZoom);
            return Mathf.Clamp(
                current * (float)Math.Pow(ConZoomStep, wheelSteps),
                ConMinimumZoom,
                ConMaximumZoom);
        }

        internal static Vector2 AnchorOffset(
            Rect canvasRect,
            float oldZoom,
            float newZoom,
            Vector2 currentOffset,
            Vector2 pointer)
        {
            float oldValue = Mathf.Clamp(
                oldZoom, ConMinimumZoom, ConMaximumZoom);
            float newValue = Mathf.Clamp(
                newZoom, ConMinimumZoom, ConMaximumZoom);
            Vector2 center = canvasRect.center;
            float ratio = newValue / oldValue;
            return ClampOffset(
                canvasRect,
                newValue,
                pointer - center -
                    ratio * (pointer - center - currentOffset));
        }

        internal static Vector2 ClampOffset(
            Rect canvasRect,
            float zoom,
            Vector2 offset)
        {
            float value = Mathf.Clamp(zoom, ConMinimumZoom, ConMaximumZoom);
            float maximumX = Math.Max(
                0f, canvasRect.width * (value - 1f) * 0.5f);
            float maximumY = Math.Max(
                0f, canvasRect.height * (value - 1f) * 0.5f);
            return new Vector2(
                Mathf.Clamp(offset.x, -maximumX, maximumX),
                Mathf.Clamp(offset.y, -maximumY, maximumY));
        }

        internal static Vector2 DragOffset(
            Rect canvasRect,
            float zoom,
            Vector2 currentOffset,
            Vector2 pointerDelta)
        {
            return ClampOffset(
                canvasRect, zoom, currentOffset + pointerDelta);
        }

        internal static Rect CalculateSourceView(
            Rect canvasRect,
            float zoom,
            Vector2 offset)
        {
            float value = Mathf.Clamp(zoom, ConMinimumZoom, ConMaximumZoom);
            if (value <= ConMinimumZoom ||
                canvasRect.width <= 0f || canvasRect.height <= 0f)
            {
                return new Rect(0f, 0f, 1f, 1f);
            }
            Vector2 safeOffset = ClampOffset(canvasRect, value, offset);
            float width = 1f / value;
            float height = 1f / value;
            float left = 0.5f - width * 0.5f -
                safeOffset.x / (canvasRect.width * value);
            float top = 0.5f - height * 0.5f -
                safeOffset.y / (canvasRect.height * value);
            return new Rect(
                Mathf.Clamp(left, 0f, 1f - width),
                Mathf.Clamp(top, 0f, 1f - height),
                width,
                height);
        }

        internal static Vector2 OffsetForSourceView(
            Rect canvasRect,
            float zoom,
            float left,
            float top)
        {
            float value = Mathf.Clamp(zoom, ConMinimumZoom, ConMaximumZoom);
            float width = 1f / value;
            float height = 1f / value;
            float safeLeft = Mathf.Clamp(left, 0f, 1f - width);
            float safeTop = Mathf.Clamp(top, 0f, 1f - height);
            return ClampOffset(
                canvasRect,
                value,
                new Vector2(
                    (0.5f - width * 0.5f - safeLeft) *
                        canvasRect.width * value,
                    (0.5f - height * 0.5f - safeTop) *
                        canvasRect.height * value));
        }

        internal static Matrix4x4 CalculateWorldToSource(
            Vector2 topLeft,
            Vector2 topRight,
            Vector2 bottomLeft,
            Rect sourceView)
        {
            Vector2 right = topRight - topLeft;
            Vector2 down = bottomLeft - topLeft;
            float determinant = right.x * down.y - down.x * right.y;
            if (Math.Abs(determinant) < 0.000001f)
            {
                Matrix4x4 invalid = Matrix4x4.identity;
                invalid.m00 = float.NaN;
                return invalid;
            }
            Matrix4x4 result = Matrix4x4.identity;
            result.m00 =
                (right.x * sourceView.width * down.y -
                 down.x * sourceView.height * right.y) / determinant;
            result.m01 =
                right.x * down.x *
                (sourceView.height - sourceView.width) / determinant;
            result.m10 =
                right.y * down.y *
                (sourceView.width - sourceView.height) / determinant;
            result.m11 =
                (-right.y * sourceView.width * down.x +
                 down.y * sourceView.height * right.x) / determinant;
            Vector2 sourceOrigin = topLeft +
                right * sourceView.x + down * sourceView.y;
            result.m03 = sourceOrigin.x -
                result.m00 * topLeft.x - result.m01 * topLeft.y;
            result.m13 = sourceOrigin.y -
                result.m10 * topLeft.x - result.m11 * topLeft.y;
            return result;
        }

        internal static bool IsFinite(Matrix4x4 value)
        {
            return !float.IsNaN(value.m00) &&
                !float.IsInfinity(value.m00) &&
                !float.IsNaN(value.m01) &&
                !float.IsInfinity(value.m01) &&
                !float.IsNaN(value.m03) &&
                !float.IsInfinity(value.m03) &&
                !float.IsNaN(value.m10) &&
                !float.IsInfinity(value.m10) &&
                !float.IsNaN(value.m11) &&
                !float.IsInfinity(value.m11) &&
                !float.IsNaN(value.m13) &&
                !float.IsInfinity(value.m13);
        }
    }
}
