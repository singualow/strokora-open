using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal sealed class CanvasContentRenderer
    {
        private static readonly FieldInfo Layers = ReflectionHelper.FindField(
            typeof(LayerDrawModule), "Layers", typeof(global::UnityEngine.RectTransform[]));
        private static readonly FieldInfo Tools = ReflectionHelper.FindField(
            typeof(DrawModule), "DrawingToolHub", typeof(global::DrawingToolHub));
        private static readonly FieldInfo EraserLine = ReflectionHelper.FindField(
            typeof(LineMultiEraser), "lineRenderer", typeof(global::UnityEngine.LineRenderer));
        private static readonly FieldInfo Background = ReflectionHelper.FindField(
            typeof(DrawModule), "BGAndTipExColor", typeof(global::UnityEngine.Color));
        private static readonly PropertyInfo OpaqueLayers = ReflectionHelper.FindProperty(
            typeof(UniversalRenderer), "opaqueLayerMask", typeof(LayerMask));
        private static readonly PropertyInfo TransparentLayers = ReflectionHelper.FindProperty(
            typeof(UniversalRenderer), "transparentLayerMask", typeof(LayerMask));
        private static readonly PropertyInfo PrepassLayers = ReflectionHelper.FindProperty(
            typeof(UniversalRenderer), "prepassLayerMask", typeof(LayerMask));
        internal static bool BindingsReady => Layers != null && Tools != null && EraserLine != null && Background != null &&
            OpaqueLayers != null && TransparentLayers != null && PrepassLayers != null;

        private struct Entry
        {
            internal Renderer Renderer;
            internal bool WasHidden;
            internal int Layer;
        }
        private readonly List<Entry> _entries = new List<Entry>();
        private readonly HashSet<Renderer> _seen = new HashSet<Renderer>();
        private readonly List<(GameObject obj, int layer)> _comicUi = new List<(GameObject, int)>();
        private readonly List<CanvasRenderer> _comicGraphics = new List<CanvasRenderer>();
        private readonly HashSet<GameObject> _worldObjects = new HashSet<GameObject>();
        private ComicPanel _panel;
        private Canvas _mapCanvas;
        private DrawModule _module;
        private Camera _source, _camera;
        private RenderPipelineAsset _pipeline;
        private UniversalAdditionalCameraData _cameraData;
        private CanvasRenderCallbacks _callbacks;
        private readonly UniversalRenderPipeline.SingleCameraRequest _request =
            new UniversalRenderPipeline.SingleCameraRequest();
        private RawImage _image, _map;
        private RenderTexture _texture, _mapTexture;
        private Rect _canvas, _view;
        private Color _background;
        private bool _rendering;
        private int _hiddenCount;

        internal void Update(DrawModule module, RectTransform surface, Rect canvas,
            Rect view, Rect clientCanvas, Rect mapFrame, bool comicMapOnly = false)
        {
            Camera source = Camera.main;
            if (source == null) throw new InvalidOperationException("Canvas camera is unavailable.");
            RenderPipelineAsset pipeline = GraphicsSettings.currentRenderPipeline;
            if (pipeline != null && !(pipeline is UniversalRenderPipelineAsset))
                throw new InvalidOperationException("Canvas content rendering requires URP or the built-in pipeline.");
            var panel = comicMapOnly ? surface.GetComponentInParent<ComicPanel>() : null;
            if (comicMapOnly && (panel == null || !ReferenceEquals(panel.DrawableSurface, module.DrawSurface)))
                throw new InvalidOperationException("Active comic panel is unavailable.");
            if (_module != module || _source != source || _pipeline != pipeline || _panel != panel || _map == null)
            {
                Reset();
                _module = module;
                _panel = panel;
                _source = source;
                _pipeline = pipeline;
                _camera = new GameObject("咕咕插件 Canvas Camera", typeof(Camera)).GetComponent<Camera>();
                _camera.enabled = false;
                if (pipeline != null)
                {
                    var data = _cameraData = _camera.gameObject.AddComponent<UniversalAdditionalCameraData>();
                    data.renderType = CameraRenderType.Base;
                    data.renderPostProcessing = false;
                    data.renderShadows = false;
                    data.allowXRRendering = false;
                    data.requiresColorOption = CameraOverrideOption.Off;
                    data.requiresDepthOption = CameraOverrideOption.Off;
                }
                if (comicMapOnly) {
                    _mapCanvas = new GameObject("咕咕插件 Comic Map Overlay", typeof(RectTransform), typeof(Canvas)).GetComponent<Canvas>();
                    _mapCanvas.renderMode = RenderMode.ScreenSpaceOverlay;
                    _mapCanvas.sortingOrder = short.MaxValue;
                    _map = CreateImage((RectTransform)_mapCanvas.transform, "咕咕插件 Comic Map");
                } else {
                    _image = CreateImage(surface, "咕咕插件 Canvas View");
                    _map = CreateImage(surface, "咕咕插件 Canvas Map");
                }
                _callbacks = new CanvasRenderCallbacks(pipeline != null, BeforeCamera, AfterCamera);
            }
            _canvas = canvas;
            _view = view;
            _background = (Color)Background.GetValue(module);
            _background.a = 1f;
            int samples = source.allowMSAA ? Math.Max(1, QualitySettings.antiAliasing) : 1;
            if (!comicMapOnly) {
                Resize(ref _texture, Mathf.CeilToInt(canvas.width), Mathf.CeilToInt(canvas.height), samples);
                _image.texture = _texture;
            }
            Rect map = new Rect(mapFrame.x + 4f, mapFrame.y + 4f, mapFrame.width - 8f, mapFrame.height - 8f);
            Resize(ref _mapTexture, Mathf.CeilToInt(map.width), Mathf.CeilToInt(map.height), samples);
            _map.texture = _mapTexture;
            _map.rectTransform.anchorMin = new Vector2(
                (map.xMin - clientCanvas.xMin) / clientCanvas.width,
                (clientCanvas.yMax - map.yMax) / clientCanvas.height);
            _map.rectTransform.anchorMax = new Vector2(
                (map.xMax - clientCanvas.xMin) / clientCanvas.width,
                (clientCanvas.yMax - map.yMin) / clientCanvas.height);
        }

        private static RawImage CreateImage(RectTransform surface, string name)
        {
            var image = new GameObject(name, typeof(RectTransform), typeof(CanvasRenderer), typeof(RawImage))
                .GetComponent<RawImage>();
            image.transform.SetParent(surface, false);
            image.rectTransform.anchorMin = Vector2.zero;
            image.rectTransform.anchorMax = Vector2.one;
            image.rectTransform.offsetMin = image.rectTransform.offsetMax = Vector2.zero;
            image.raycastTarget = false;
            image.enabled = false;
            return image;
        }

        private static void Resize(ref RenderTexture texture, int width, int height, int samples)
        {
            width = Math.Max(1, width); height = Math.Max(1, height);
            samples = Math.Max(1, SystemInfo.GetRenderTextureSupportedMSAASampleCount(
                new RenderTextureDescriptor(width, height, RenderTextureFormat.ARGB32, 24) { msaaSamples = samples }));
            if (texture != null && texture.width == width && texture.height == height &&
                texture.antiAliasing == samples && texture.IsCreated()) return;
            Release(ref texture);
            texture = new RenderTexture(width, height, 24, RenderTextureFormat.ARGB32)
            { name = "咕咕插件 Canvas Content", antiAliasing = samples, filterMode = FilterMode.Bilinear };
            if (!texture.Create()) throw new InvalidOperationException("Canvas texture creation failed.");
        }

        private void Add(Transform root)
        {
            if (root == null) return;
            foreach (Renderer renderer in root.GetComponentsInChildren<Renderer>(false)) Add(renderer);
        }

        private void Add(Renderer renderer)
        {
            if (renderer == null || !renderer.enabled || !renderer.gameObject.activeInHierarchy || !_seen.Add(renderer)) return;
            _entries.Add(new Entry { Renderer = renderer, WasHidden = _panel == null && renderer.forceRenderingOff,
                Layer = renderer.gameObject.layer });
        }

        private void BeforeCamera(Camera camera)
        {
            if (_rendering || camera != _source) return;
            Restore();
            if (_module == null || !_module.gameObject.activeInHierarchy || _module.HasSubmitted)
            { CanvasTransformBridge.Reset(); return; }
            if (_mapCanvas != null && (_panel == null || !_panel.gameObject.activeInHierarchy ||
                !ReferenceEquals(_panel.DrawableSurface, _module.DrawSurface))) {
                _map.enabled = false;
                return;
            }
            _rendering = true;
            try
            {
                if (_panel != null) {
                    Add(_panel.transform);
                    _comicGraphics.Clear();
                    _comicUi.Clear();
                    _worldObjects.Clear();
                    foreach (var entry in _entries) _worldObjects.Add(entry.Renderer.gameObject);
                    _panel.GetComponentsInChildren(false, _comicGraphics);
                    foreach (var graphic in _comicGraphics) {
                        var obj = graphic.gameObject;
                        if (_worldObjects.Add(obj)) _comicUi.Add((obj, obj.layer));
                    }
                }
                else if (_module is LayerDrawModule)
                {
                    var roots = Layers.GetValue(_module) as RectTransform[];
                    if (roots == null || roots.Length == 0) throw new InvalidOperationException("Canvas layers are unavailable.");
                    foreach (var root in roots) Add(root);
                }
                else Add(_module.GetLineParent());
                if (_panel == null) {
                    var hub = Tools.GetValue(_module) as DrawingToolHub;
                    if (hub != null && hub.LineMultiEraser != null)
                        Add(EraserLine.GetValue(hub.LineMultiEraser) as Renderer);
                }

                uint occupied = 0;
                foreach (Renderer renderer in UnityEngine.Object.FindObjectsByType<Renderer>(FindObjectsSortMode.None))
                    occupied |= 1u << renderer.gameObject.layer;
                foreach (CanvasRenderer renderer in UnityEngine.Object.FindObjectsByType<CanvasRenderer>(FindObjectsSortMode.None))
                    occupied |= 1u << renderer.gameObject.layer;
                uint allowed = uint.MaxValue;
                if (_pipeline != null)
                {
                    var renderer = _cameraData?.scriptableRenderer as UniversalRenderer;
                    if (renderer == null || !BindingsReady)
                        throw new InvalidOperationException("Canvas renderer layer filters are unavailable.");
                    allowed = CanvasRenderPolicy.AllowedLayers(
                        ((LayerMask)OpaqueLayers.GetValue(renderer)).value,
                        ((LayerMask)TransparentLayers.GetValue(renderer)).value,
                        ((LayerMask)PrepassLayers.GetValue(renderer)).value);
                }
                int layer = CanvasRenderPolicy.UnusedLayer(occupied, allowed);
                if (layer < 0)
                    throw new InvalidOperationException("No unused layer is admitted by the canvas renderer passes.");
                try
                {
                    foreach (var entry in _entries)
                        if (entry.Renderer != null) entry.Renderer.gameObject.layer = layer;
                    foreach (var entry in _comicUi)
                        if (entry.obj != null) entry.obj.layer = layer;
                    if (_image != null) Render(_texture, _view, layer);
                    Render(_mapTexture, new Rect(0, 0, 1, 1), layer);
                }
                finally
                {
                    foreach (var entry in _entries)
                        if (entry.Renderer != null) entry.Renderer.gameObject.layer = entry.Layer;
                    foreach (var entry in _comicUi)
                        if (entry.obj != null) entry.obj.layer = entry.layer;
                }
                _map.enabled = true;
                if (_panel != null) return;
                _image.enabled = true;
                Canvas.ForceUpdateCanvases();
                for (; _hiddenCount < _entries.Count; ++_hiddenCount) {
                    var entry = _entries[_hiddenCount];
                    if (entry.Renderer != null && !entry.WasHidden) entry.Renderer.forceRenderingOff = true;
                }
            }
            catch (Exception exception)
            {
                Debug.LogWarning("[咕咕插件] Canvas content rendering stopped: " + exception.Message);
                CanvasTransformBridge.Reset();
            }
            finally { _rendering = false; }
        }

        private void Render(RenderTexture texture, Rect view, int layer)
        {
            RenderTexture previous = RenderTexture.active;
            try
            {
                Matrix4x4 projection = CanvasRenderPolicy.CropProjection(
                    _source.projectionMatrix, _source.pixelRect, _canvas, view, Screen.height);
                _camera.CopyFrom(_source);
                _camera.transform.SetPositionAndRotation(_source.transform.position, _source.transform.rotation);
                _camera.enabled = false;
                _camera.targetTexture = texture;
                _camera.rect = new Rect(0, 0, 1, 1);
                _camera.cullingMask = 1 << layer;
                _camera.clearFlags = CameraClearFlags.SolidColor;
                _camera.backgroundColor = _background;
                _camera.allowHDR = false;
                _camera.allowMSAA = texture.antiAliasing > 1;
                _camera.useOcclusionCulling = false;
                _camera.worldToCameraMatrix = _source.worldToCameraMatrix;
                _camera.projectionMatrix = projection;
                _camera.cullingMatrix = projection * _source.worldToCameraMatrix;
                if (_pipeline == null)
                {
                    _camera.Render();
                }
                else
                {
                    _request.destination = texture;
                    if (!RenderPipeline.SupportsRenderRequest(_camera, _request))
                        throw new InvalidOperationException("The active pipeline cannot render canvas content.");
                    RenderPipeline.SubmitRenderRequest(_camera, _request);
                }
            }
            finally
            {
                if (_camera != null) _camera.targetTexture = null;
                _request.destination = null;
                RenderTexture.active = previous;
            }
        }

        private void AfterCamera(Camera camera) { if (!_rendering && camera == _source) Restore(); }

        private void Restore()
        {
            for (int i = 0; i < _hiddenCount; ++i) {
                var entry = _entries[i];
                if (entry.Renderer != null && !entry.WasHidden) entry.Renderer.forceRenderingOff = false;
            }
            _hiddenCount = 0;
            _entries.Clear(); _seen.Clear();
            _comicUi.Clear(); _comicGraphics.Clear(); _worldObjects.Clear();
        }

        internal void Reset()
        {
            _callbacks?.Dispose();
            _callbacks = null;
            Restore();
            if (_image != null) { _image.enabled = false; UnityEngine.Object.Destroy(_image.gameObject); }
            if (_map != null) _map.enabled = false;
            if (_mapCanvas != null) { _mapCanvas.enabled = false; UnityEngine.Object.Destroy(_mapCanvas.gameObject); }
            else if (_map != null) UnityEngine.Object.Destroy(_map.gameObject);
            if (_camera != null) { _camera.targetTexture = null; UnityEngine.Object.Destroy(_camera.gameObject); }
            Release(ref _texture); Release(ref _mapTexture);
            _image = _map = null; _source = _camera = null; _module = null;
            _cameraData = null;
            _pipeline = null;
            _panel = null; _mapCanvas = null;
        }

        private static void Release(ref RenderTexture texture)
        {
            if (texture != null) { texture.Release(); UnityEngine.Object.Destroy(texture); }
            texture = null;
        }
    }

    internal sealed class CanvasRenderCallbacks : IDisposable
    {
        private readonly bool _scriptable;
        private readonly Action<Camera> _before, _after;
        private bool _disposed;

        internal CanvasRenderCallbacks(bool scriptable, Action<Camera> before, Action<Camera> after)
        {
            _scriptable = scriptable;
            _before = before;
            _after = after;
            if (scriptable)
            {
                RenderPipelineManager.beginCameraRendering += BeforeScriptable;
                RenderPipelineManager.endCameraRendering += AfterScriptable;
            }
            else
            {
                Camera.onPreCull += BeforeBuiltIn;
                Camera.onPostRender += AfterBuiltIn;
            }
        }

        private void BeforeScriptable(ScriptableRenderContext context, Camera camera) => _before(camera);
        private void AfterScriptable(ScriptableRenderContext context, Camera camera) => _after(camera);
        private void BeforeBuiltIn(Camera camera) => _before(camera);
        private void AfterBuiltIn(Camera camera) => _after(camera);

        public void Dispose()
        {
            if (_disposed) return;
            _disposed = true;
            if (_scriptable)
            {
                RenderPipelineManager.beginCameraRendering -= BeforeScriptable;
                RenderPipelineManager.endCameraRendering -= AfterScriptable;
            }
            else
            {
                Camera.onPreCull -= BeforeBuiltIn;
                Camera.onPostRender -= AfterBuiltIn;
            }
        }
    }

    internal static class CanvasRenderPolicy
    {
        internal static uint AllowedLayers(int opaque, int transparent, int prepass) =>
            unchecked((uint)(opaque & transparent & prepass));

        internal static int UnusedLayer(uint occupied, uint allowed)
        {
            for (int layer = 31; layer >= 8; --layer)
                if (((allowed & ~occupied) & (1u << layer)) != 0) return layer;
            return -1;
        }

        internal static Rect Presentation(int renderWidth, int renderHeight, int clientWidth, int clientHeight)
        {
            float scale = Math.Min(clientWidth / (float)renderWidth, clientHeight / (float)renderHeight);
            float width = renderWidth * scale, height = renderHeight * scale;
            return new Rect((clientWidth - width) * .5f, (clientHeight - height) * .5f, width, height);
        }

        internal static Rect ToClient(Rect rect, Rect presentation, int renderWidth, int renderHeight) =>
            new Rect(presentation.x + rect.x * presentation.width / renderWidth,
                presentation.y + rect.y * presentation.height / renderHeight,
                rect.width * presentation.width / renderWidth, rect.height * presentation.height / renderHeight);

        internal static Rect MiniMap(Rect canvas, bool isSketchbook = false)
        {
            float scale = Math.Min(Math.Min(260f, canvas.width * .22f) / canvas.width,
                Math.Min(170f, canvas.height * .22f) / canvas.height);
            float width = canvas.width * scale, height = canvas.height * scale;
            float gap = Math.Max(20f, height * .20f);
            float insetX = isSketchbook ? canvas.width * .055f : 0f;
            float insetY = isSketchbook ? canvas.height * .016f : 0f;
            return new Rect(
                canvas.xMin + gap + insetX,
                canvas.yMax - height - gap - insetY,
                width, height);
        }

        internal static Rect ToolbarScreenRect(Vector3[] corners, Matrix4x4 worldToRoot,
            Rect root, Rect pixels, float screenHeight)
        {
            Vector2 min = new Vector2(float.PositiveInfinity, float.PositiveInfinity);
            Vector2 max = new Vector2(float.NegativeInfinity, float.NegativeInfinity);
            foreach (var corner in corners) {
                Vector3 local = worldToRoot.MultiplyPoint3x4(corner);
                var screen = new Vector2(pixels.x + (local.x - root.xMin) * pixels.width / root.width,
                    screenHeight - pixels.y - (local.y - root.yMin) * pixels.height / root.height);
                min = Vector2.Min(min, screen);
                max = Vector2.Max(max, screen);
            }
            return Rect.MinMaxRect(min.x, min.y, max.x, max.y);
        }

        internal static Rect ComicMiniMap(Rect map, Rect bottom, Rect corner)
        {
            float gap = corner.xMin - bottom.xMax;
            if (gap <= 0f) return map;
            float scale = Math.Min(1f, gap / map.width);
            if (Math.Min(map.width, map.height) * scale <= 8f) return map;
            map.size *= scale;
            map.center = new Vector2((bottom.xMax + corner.xMin) * .5f,
                (bottom.center.y + corner.center.y) * .5f);
            return map;
        }

        internal static Matrix4x4 CropProjection(Matrix4x4 projection, Rect pixels, Rect canvas, Rect view, int screenHeight)
        {
            float x = (canvas.x + view.x * canvas.width - pixels.x) / pixels.width;
            float y = (screenHeight - canvas.y - (view.y + view.height) * canvas.height - pixels.y) / pixels.height;
            float width = canvas.width * view.width / pixels.width;
            float height = canvas.height * view.height / pixels.height;
            Matrix4x4 crop = Matrix4x4.identity;
            crop.m00 = 1f / width; crop.m11 = 1f / height;
            crop.m03 = (1f - 2f * x - width) / width;
            crop.m13 = (1f - 2f * y - height) / height;
            return crop * projection;
        }
    }
}
