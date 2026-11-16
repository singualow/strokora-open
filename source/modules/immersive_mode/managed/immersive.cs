using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal static class ChainImmersionBridge
    {
        private sealed class GameObjectActiveState
        {
            public GameObject Target;
        }

        private sealed class ChatBlockState
        {
            public IngameChat Chat;
            public bool WasActive;
            public bool WasInputShown;
        }

        private sealed class CanvasGroupState
        {
            public GameObject Target;
            public CanvasGroup Group;
            public bool WasCreated;
            public float WasAlpha;
            public bool WasInteractable;
            public bool WasBlocksRaycasts;
            public bool WasIgnoreParentGroups;
        }

        private sealed class ParticleRendererState
        {
            public Renderer Renderer;
            public bool WasEnabled;
        }

        private const string ConRoundInfoParticlePath =
            "Loader/Particle System";
        private const string ConExtendPalettePath = "ExtendPalette";
        private const int ConMaximumCoordinate = ushort.MaxValue;
        private const int ConCompactCoordinateMaximum = 0x0fff;
        private const int ConMaximumTimerSeconds = 0x7fff;

        private static readonly object Gate = new object();
        private static readonly List<CanvasGroupState>
            HiddenCanvasGroupStates =
                new List<CanvasGroupState>();
        private static readonly List<GameObject> HiddenGameObjectRoots =
            new List<GameObject>();
        private static readonly List<GameObjectActiveState>
            HiddenGameObjectStates =
                new List<GameObjectActiveState>();
        private static readonly List<ParticleRendererState>
            HiddenParticleRendererStates =
                new List<ParticleRendererState>();
        private static readonly Vector3[] CanvasCorners = new Vector3[4];
        private static readonly FieldInfo GetReadyPromptField =
            ReflectionHelper.FindField(
                typeof(ChainDrawModule), "GetReadyPrompt", typeof(global::GetReady));
        private static readonly FieldInfo TimerField =
            ReflectionHelper.FindField(
                typeof(ChainDrawModule), "timer", typeof(global::Timer));
        private static readonly FieldInfo ComicTimer = ReflectionHelper.FindField(typeof(ComicDrawModule), "timer", typeof(global::Timer));
        private static readonly FieldInfo ComicRoundInfo = ReflectionHelper.FindField(typeof(ComicDGPlayer), "RoundInfoDisplay", typeof(global::RoundInfoDisplay));
        private static readonly FieldInfo ComicSubmit = ReflectionHelper.FindField(typeof(ComicDrawModule), "SubmitButtonController", typeof(DGButtonInactive));
        private static readonly FieldInfo DrawingToolHubField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "DrawingToolHub", typeof(global::DrawingToolHub));
        private static readonly FieldInfo PaletteManagerField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "PaletteManager", typeof(global::PaletteManager));
        private static readonly FieldInfo RoundInfoDisplayField =
            ReflectionHelper.FindField(
                typeof(ChainDGPlayer), "RoundInfoDisplay", typeof(global::RoundInfoDisplay));
        private static readonly FieldInfo PauseButtonWrapperField =
            ReflectionHelper.FindField(
                typeof(GamePause), "ButtonWrapper", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo PauseButtonField =
            ReflectionHelper.FindField(
                typeof(GamePause), "PauseButton", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo PlayButtonField =
            ReflectionHelper.FindField(
                typeof(GamePause), "PlayButton", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo SubmitButtonField =
            ReflectionHelper.FindField(
                typeof(IngameDrawModule), "SubmitButton", typeof(global::ProgressButton));
        private static readonly FieldInfo ClearButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "ClearButton", typeof(global::ActivatableButton));
        private static readonly FieldInfo UndoButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "UndoButton", typeof(global::ActivatableButton));
        private static readonly FieldInfo RedoButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "RedoButton", typeof(global::ActivatableButton));
        private static readonly FieldInfo ClearProgressButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "ClearProgressButton", typeof(global::ProgressButton));
        private static readonly FieldInfo NormalCornerButtonsField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub),
                "NormalCornerButtonsHolder", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo PixelCornerButtonsField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub),
                "PixelArtCornerButtonsHolder", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo NormalExitButtonsField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub),
                "NormalExitButtonsHolder", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo PixelExitButtonsField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub),
                "PixelArtExitButtonsHolder", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo PixelUndoButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "PixelArtUndoButton", typeof(global::ActivatableButton));
        private static readonly FieldInfo PixelRedoButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "PixelArtRedoButton", typeof(global::ActivatableButton));
        private static readonly FieldInfo BrushThicknessSelectorField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "BrushThicknessSelector", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo RgbSelectorButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "RGBSelectorButton", typeof(global::UnityEngine.UI.Button));
        private static readonly FieldInfo BrushToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "BrushToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo EraserToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "EraserToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo MultiEraserToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "MultiEraserToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo DropperToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "DropperToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo ShapeToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "ShapeToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo FillToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "FillToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo TipExToggleField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "TipExToggle", typeof(global::ToggleClick));
        private static readonly FieldInfo HostedPaletteButtonsField =
            ReflectionHelper.FindField(
                typeof(PaletteManager), "HostedButtons", typeof(global::System.Collections.Generic.List<PaletteButton>));
        private static readonly FieldInfo AddColorButtonField =
            ReflectionHelper.FindField(
                typeof(PaletteManager), "AddColorButton", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo[] DrawingToolbarControlFields =
        {
            BrushThicknessSelectorField,
            RgbSelectorButtonField,
            BrushToggleField,
            EraserToggleField,
            MultiEraserToggleField,
            DropperToggleField,
            ShapeToggleField,
            FillToggleField,
            TipExToggleField
        };

        private static IngameDrawModule _sessionModule;
        private static ChatBlockState _chatBlockState;
        private static GameObject _drawingToolsBlocker;
        private static bool _isHidden;
        private static bool _blockChat = true;
        private static bool _keepDrawingTools = true;
        private static string _anchorDiagnostics =
            "anchor unavailable";

        public static int IsSupported()
        {
            return GetReadyPromptField != null &&
                   TimerField != null && ComicTimer != null && ComicRoundInfo != null && ComicSubmit != null &&
                   DrawingToolHubField != null &&
                   PaletteManagerField != null &&
                   RoundInfoDisplayField != null &&
                   HostedPaletteButtonsField != null
                ? 1
                : 0;
        }

        public static string GetAnchorDiagnostics()
        {
            lock (Gate)
            {
                return _anchorDiagnostics;
            }
        }

        public static long Tick(bool collectDiagnostics)
        {
            lock (Gate)
            {
                try
                {
                    IngameDrawModule module = CurrentModule();
                    if (!CanUse(module))
                    {
                        RestoreLocked();
                        return 0L;
                    }

                    if (_isHidden)
                    {
                        if (!ReferenceEquals(_sessionModule, module))
                        {
                            RestoreLocked();
                        }
                        else
                        {
                            EnforceHiddenTargetsLocked(module);
                        }
                    }

                    int normalizedCenterX;
                    int normalizedToggleTop;
                    int normalizedTimerTop;
                    bool hasAnchor = TryGetToolbarInsertionAnchor(
                        module, collectDiagnostics,
                        out normalizedCenterX,
                        out normalizedToggleTop,
                        out normalizedTimerTop, out Rect toolbarBounds);
                    if (_isHidden)
                        ApplyDrawingToolsAvailabilityLocked(module, toolbarBounds);
                    int remainingSeconds;
                    bool hasTimer = TryGetRemainingSeconds(
                        module, out remainingSeconds) && hasAnchor;
                    return PackSnapshot(
                        isHidden: _isHidden,
                        hasAnchor: hasAnchor,
                        normalizedX: normalizedCenterX,
                        normalizedY: normalizedToggleTop,
                        hasTimer: hasTimer,
                        remainingSeconds: remainingSeconds,
                        normalizedTimerTop: normalizedTimerTop);
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Chain immersion tick failed: " +
                        exception);
                    RestoreLocked();
                    return 0L;
                }
            }
        }

        public static long GetViewportSize()
        {
            uint width = (uint)Mathf.Max(0, Screen.width);
            uint height = (uint)Mathf.Max(0, Screen.height);
            return unchecked((long)(width | ((ulong)height << 32)));
        }

        public static int SetHidden(int hidden)
        {
            lock (Gate)
            {
                try
                {
                    if (hidden == 0)
                    {
                        _isHidden = false;
                        RestoreChatLocked();
                        RemoveDrawingToolsBlockerLocked();
                        RestoreLocked();
                        return 1;
                    }

                    IngameDrawModule module = CurrentModule();
                    if (!CanUse(module))
                    {
                        RestoreLocked();
                        return 0;
                    }

                    if (_isHidden &&
                        !ReferenceEquals(_sessionModule, module))
                    {
                        RestoreLocked();
                    }

                    bool isNewSession =
                        !_isHidden;
                    _sessionModule = module;
                    _isHidden = true;
                    if (isNewSession)
                    {
                        HiddenCanvasGroupStates.Clear();
                        HiddenGameObjectRoots.Clear();
                        HiddenGameObjectStates.Clear();
                        HiddenParticleRendererStates.Clear();
                    }
                    EnforceHiddenTargetsLocked(module);
                    ApplyDrawingToolsAvailabilityLocked(module);
                    return 1;
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not change Chain immersion: " +
                        exception);
                    RestoreLocked();
                    return 0;
                }
            }
        }

        public static int SetOptions(
            int blockChat,
            int keepDrawingTools)
        {
            lock (Gate)
            {
                try
                {
                    _blockChat = blockChat != 0;
                    _keepDrawingTools = keepDrawingTools != 0;
                    if (!_blockChat)
                        RestoreChatLocked();

                    IngameDrawModule module = CurrentModule();
                    if (_isHidden && CanUse(module) &&
                        ReferenceEquals(_sessionModule, module))
                    {
                        ApplyChatBlockingLocked();
                        CapturePreciseHiddenTargetsLocked(module);
                        EnforceCanvasGroupsLocked();
                        EnforceParticleRenderersLocked();
                        EnforceHiddenGameObjectsLocked();
                        ApplyDrawingToolsAvailabilityLocked(module);
                    }
                    return 1;
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not update Chain immersion " +
                        "options: " + exception);
                    RestoreLocked();
                    return 0;
                }
            }
        }

        public static void Reset()
        {
            lock (Gate)
            {
                RestoreLocked();
            }
        }

        private static IngameDrawModule CurrentModule()
        {
            var module = DrawModule.DrawModuleInstance;
            return module is ChainDrawModule || module is ComicDrawModule ? (IngameDrawModule)module : null;
        }

        private static bool CanUse(IngameDrawModule module)
        {
            if (module == null ||
                module.gameObject == null ||
                !module.gameObject.activeInHierarchy ||
                !module.IsActive ||
                module.HasSubmitted ||
                GetReadyPromptField == null)
            {
                return false;
            }

            if (module is ComicDrawModule) return DrawingEditCoordinator.TryComicDrawing(module, out _);
            GetReady prompt =
                GetReadyPromptField.GetValue(module) as GetReady;
            return prompt != null && !prompt.IsActive;
        }

        private static void EnforceCanvasGroupsLocked()
        {
            for (int index = HiddenCanvasGroupStates.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState state =
                    HiddenCanvasGroupStates[index];
                if (state == null ||
                    state.Target == null ||
                    state.Group == null)
                {
                    HiddenCanvasGroupStates.RemoveAt(index);
                    continue;
                }
                EnforceCanvasGroupStateLocked(state);
            }
        }

        private static void EnforceHiddenTargetsLocked(
            IngameDrawModule module)
        {
            if (_isHidden)
                ApplyChatBlockingLocked();
            CapturePreciseHiddenTargetsLocked(module);
            EnforceCanvasGroupsLocked();
            EnforceParticleRenderersLocked();
            EnforceHiddenGameObjectsLocked();
        }

        private static void EnforceCanvasGroupStateLocked(
            CanvasGroupState state)
        {
            if (state == null || state.Group == null)
                return;
            if (state.Group.alpha != 0.0f)
                state.Group.alpha = 0.0f;
            if (state.Group.interactable)
                state.Group.interactable = false;
            if (state.Group.blocksRaycasts)
                state.Group.blocksRaycasts = false;
        }

        private static void EnforceParticleRenderersLocked()
        {
            for (int index = HiddenParticleRendererStates.Count - 1;
                 index >= 0;
                 --index)
            {
                ParticleRendererState state =
                    HiddenParticleRendererStates[index];
                if (state == null || state.Renderer == null)
                {
                    HiddenParticleRendererStates.RemoveAt(index);
                    continue;
                }
                EnforceParticleRendererLocked(state);
            }
        }

        private static void EnforceParticleRendererLocked(
            ParticleRendererState state)
        {
            if (state != null &&
                state.Renderer != null &&
                state.Renderer.enabled)
            {
                state.Renderer.enabled = false;
            }
        }

        private static void CapturePreciseHiddenTargetsLocked(
            IngameDrawModule module)
        {
            if (module == null)
                return;

            ChainDGPlayer localPlayer = module is ChainDrawModule ? ChainDGPlayer.ChainLocalPlayer : null;
            RoundInfoDisplay roundInfo = null;
            if (localPlayer != null)
            {
                CaptureCanvasGroupLocked(
                    localPlayer.ChainHeader != null
                        ? localPlayer.ChainHeader.gameObject
                        : null);
                roundInfo = RoundInfoDisplayField != null
                    ? RoundInfoDisplayField.GetValue(localPlayer)
                        as RoundInfoDisplay
                    : null;
                CaptureCanvasGroupLocked(
                    roundInfo != null ? roundInfo.gameObject : null);
                CaptureRoundInfoParticleRendererLocked(roundInfo);
            }

            if (module is ComicDrawModule && ComicDGPlayer.ComicLocalPlayer != null) {
                roundInfo = ComicRoundInfo.GetValue(ComicDGPlayer.ComicLocalPlayer) as RoundInfoDisplay;
                if (roundInfo != null) {
                    CaptureCanvasGroupLocked(roundInfo.gameObject);
                    CaptureRoundInfoParticleRendererLocked(roundInfo);
                }
            }

            Timer timer = TimerField != null
                ? (module is ComicDrawModule ? ComicTimer : TimerField).GetValue(module) as Timer
                : null;
            if (timer != null &&
                (roundInfo == null ||
                 (!ReferenceEquals(timer.transform, roundInfo.transform) &&
                  !timer.transform.IsChildOf(roundInfo.transform))))
            {
                CaptureCanvasGroupLocked(timer.gameObject);
            }

            AddPauseControls();

            DrawingToolHub toolHub = DrawingToolHubField != null
                ? DrawingToolHubField.GetValue(module)
                    as DrawingToolHub
                : null;
            if (toolHub != null)
            {
                GameObject normalCornerHolder = FieldGameObject(
                    NormalCornerButtonsField, toolHub);
                GameObject pixelCornerHolder = FieldGameObject(
                    PixelCornerButtonsField, toolHub);
                AddHiddenControl(normalCornerHolder);
                AddHiddenControl(pixelCornerHolder);
                if (normalCornerHolder == null)
                {
                    AddCommonControlGroup(
                        FieldGameObject(ClearButtonField, toolHub),
                        FieldGameObject(UndoButtonField, toolHub),
                        FieldGameObject(RedoButtonField, toolHub),
                        FieldGameObject(
                            ClearProgressButtonField, toolHub));
                }
                if (pixelCornerHolder == null)
                {
                    AddCommonControlGroup(
                        FieldGameObject(PixelUndoButtonField, toolHub),
                        FieldGameObject(PixelRedoButtonField, toolHub));
                }
                AddHiddenControl(FieldGameObject(
                    NormalExitButtonsField, toolHub));
                AddHiddenControl(FieldGameObject(
                    PixelExitButtonsField, toolHub));
            }

            Component submit = (module is ComicDrawModule ? ComicSubmit : SubmitButtonField)?.GetValue(module) as Component;
            AddHiddenControl(submit != null ? submit.gameObject : null);
        }

        private static void CaptureCanvasGroupLocked(GameObject target)
        {
            if (target == null ||
                !target.scene.IsValid() ||
                !target.scene.isLoaded)
            {
                return;
            }

            for (int index = HiddenCanvasGroupStates.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState existing =
                    HiddenCanvasGroupStates[index];
                if (existing == null ||
                    existing.Target == null ||
                    existing.Group == null)
                {
                    HiddenCanvasGroupStates.RemoveAt(index);
                    continue;
                }
                if (ReferenceEquals(existing.Target, target))
                    return;
            }

            CanvasGroup group = target.GetComponent<CanvasGroup>();
            bool wasCreated = group == null;
            if (wasCreated)
                group = target.AddComponent<CanvasGroup>();
            if (group == null)
                return;

            CanvasGroupState state = new CanvasGroupState
            {
                Target = target,
                Group = group,
                WasCreated = wasCreated,
                WasAlpha = group.alpha,
                WasInteractable = group.interactable,
                WasBlocksRaycasts = group.blocksRaycasts,
                WasIgnoreParentGroups = group.ignoreParentGroups
            };
            HiddenCanvasGroupStates.Add(state);
            EnforceCanvasGroupStateLocked(state);
        }

        private static void CaptureRoundInfoParticleRendererLocked(
            RoundInfoDisplay roundInfo)
        {
            if (roundInfo == null || roundInfo.transform == null)
                return;

            Transform particleTransform =
                roundInfo.transform.Find(ConRoundInfoParticlePath);
            Renderer renderer = particleTransform != null
                ? particleTransform.GetComponent<Renderer>()
                : null;
            if (renderer == null ||
                renderer.GetType().FullName !=
                    "UnityEngine.ParticleSystemRenderer")
            {
                return;
            }

            foreach (ParticleRendererState existing in
                     HiddenParticleRendererStates)
            {
                if (existing != null &&
                    ReferenceEquals(existing.Renderer, renderer))
                {
                    return;
                }
            }

            ParticleRendererState state = new ParticleRendererState
            {
                Renderer = renderer,
                WasEnabled = renderer.enabled
            };
            HiddenParticleRendererStates.Add(state);
            EnforceParticleRendererLocked(state);
        }

        private static void AddPauseControls()
        {
            GamePause pause = GamePause.Instance;
            if (pause == null ||
                pause.gameObject == null ||
                !pause.gameObject.scene.IsValid() ||
                !pause.gameObject.scene.isLoaded)
            {
                return;
            }

            GameObject wrapper = FieldGameObject(
                PauseButtonWrapperField, pause);
            if (wrapper != null)
            {
                AddHiddenControl(wrapper);
                return;
            }

            AddCommonControlGroup(
                FieldGameObject(PauseButtonField, pause),
                FieldGameObject(PlayButtonField, pause));
        }

        private static void EnforceHiddenGameObjectsLocked()
        {
            foreach (GameObject target in HiddenGameObjectRoots)
            {
                if (target == null)
                    continue;

                GameObjectActiveState state = null;
                foreach (GameObjectActiveState existing in
                         HiddenGameObjectStates)
                {
                    if (existing != null &&
                        ReferenceEquals(existing.Target, target))
                    {
                        state = existing;
                        break;
                    }
                }

                if (state == null)
                {
                    if (!target.activeSelf)
                        continue;
                    state = new GameObjectActiveState
                    {
                        Target = target
                    };
                    HiddenGameObjectStates.Add(state);
                }

                if (target.activeSelf)
                    target.SetActive(false);
            }
        }

        private static void ApplyDrawingToolsAvailabilityLocked(
            IngameDrawModule module, Rect? measuredBounds = null)
        {
            if (_keepDrawingTools)
            {
                RemoveDrawingToolsBlockerLocked();
                return;
            }

            CollapseExtendedPaletteLocked(module);
            if (module == null || module.DrawSurface == null ||
                Screen.width <= 0 || Screen.height <= 0)
            {
                RemoveDrawingToolsBlockerLocked();
                return;
            }

            Rect bounds;
            if (module is ComicDrawModule)
            {
                if (measuredBounds.HasValue) bounds = measuredBounds.Value;
                else TryGetToolbarInsertionAnchor(module, false, out _, out _, out _, out bounds);
            }
            else if (TryGetScreenBounds(module.DrawSurface.transform as RectTransform,
                out float left, out float bottom, out _, out float top))
                bounds = Rect.MinMaxRect(0f, bottom, left, top);
            else bounds = default;
            if (bounds.width <= 0f || bounds.height <= 0f)
            {
                RemoveDrawingToolsBlockerLocked();
                return;
            }

            Image blockerImage = EnsureDrawingToolsBlockerLocked();
            if (blockerImage == null)
                return;

            RectTransform blocker = blockerImage.rectTransform;
            blocker.anchorMin = new Vector2(
                Mathf.Clamp01(bounds.xMin / Screen.width),
                Mathf.Clamp01(bounds.yMin / Screen.height));
            blocker.anchorMax = new Vector2(
                Mathf.Clamp01(bounds.xMax / Screen.width),
                Mathf.Clamp01(bounds.yMax / Screen.height));
            blocker.offsetMin = Vector2.zero;
            blocker.offsetMax = Vector2.zero;
            blocker.SetAsLastSibling();
        }

        private static void CollapseExtendedPaletteLocked(
            IngameDrawModule module)
        {
            PaletteManager paletteManager =
                module != null && PaletteManagerField != null
                    ? PaletteManagerField.GetValue(module)
                        as PaletteManager
                    : null;
            Transform extendPalette = paletteManager != null
                ? paletteManager.transform.Find(ConExtendPalettePath)
                : null;
            ToggleClick toggle = extendPalette != null
                ? extendPalette.GetComponent<ToggleClick>()
                : null;
            if (toggle != null && toggle.Toggled)
                toggle.UnToggle();
        }

        private static Image EnsureDrawingToolsBlockerLocked()
        {
            if (_drawingToolsBlocker != null)
                return _drawingToolsBlocker.GetComponentInChildren<Image>();

            GameObject root = new GameObject(
                "StrokoraImmersiveDrawingToolsBlocker",
                typeof(RectTransform),
                typeof(Canvas),
                typeof(GraphicRaycaster),
                typeof(PreventShortcutsWhileEnabled));
            Canvas canvas = root.GetComponent<Canvas>();
            canvas.renderMode = RenderMode.ScreenSpaceOverlay;
            canvas.overrideSorting = true;
            canvas.sortingOrder = 32760;

            GameObject shade = new GameObject(
                "Shade",
                typeof(RectTransform),
                typeof(CanvasRenderer),
                typeof(Image));
            shade.transform.SetParent(root.transform, false);
            Image image = shade.GetComponent<Image>();
            image.color = new Color(0.42f, 0.42f, 0.42f, 0.68f);
            image.raycastTarget = true;
            _drawingToolsBlocker = root;
            return image;
        }

        private static void RemoveDrawingToolsBlockerLocked()
        {
            if (_drawingToolsBlocker == null)
                return;

            GameObject blocker = _drawingToolsBlocker;
            _drawingToolsBlocker = null;
            blocker.SetActive(false);
            UnityEngine.Object.Destroy(blocker);
        }

        private static void AddCommonControlGroup(
            params GameObject[] controls)
        {
            if (controls == null)
                return;

            Transform first = null;
            foreach (GameObject control in controls)
            {
                if (control != null)
                {
                    first = control.transform;
                    break;
                }
            }
            if (first == null)
                return;

            Transform candidate = first;
            while (candidate != null)
            {
                bool containsAll = true;
                foreach (GameObject control in controls)
                {
                    if (control == null)
                        continue;
                    Transform transform = control.transform;
                    if (!ReferenceEquals(transform, candidate) &&
                        !transform.IsChildOf(candidate))
                    {
                        containsAll = false;
                        break;
                    }
                }
                if (containsAll)
                {
                    AddHiddenControl(candidate.gameObject);
                    return;
                }
                candidate = candidate.parent;
            }
        }

        private static GameObject FieldGameObject(
            FieldInfo field,
            object target)
        {
            if (field == null || target == null)
                return null;
            object value = field.GetValue(target);
            GameObject gameObject = value as GameObject;
            if (gameObject != null)
                return gameObject;
            Component component = value as Component;
            return component != null ? component.gameObject : null;
        }

        private static void AddHiddenControl(GameObject target)
        {
            if (target == null)
                return;
            foreach (GameObject existing in HiddenGameObjectRoots)
            {
                if (ReferenceEquals(existing, target))
                    return;
            }
            HiddenGameObjectRoots.Add(target);
        }

        private static void ApplyChatBlockingLocked()
        {
            if (!_blockChat)
            {
                RestoreChatLocked();
                return;
            }

            IngameChat chat = IngameChat.Instance;
            if (chat == null || chat.gameObject == null)
                return;
            if (_chatBlockState == null ||
                !ReferenceEquals(_chatBlockState.Chat, chat))
            {
                RestoreChatLocked();
                _chatBlockState = new ChatBlockState
                {
                    Chat = chat,
                    WasActive = chat.gameObject.activeSelf,
                    WasInputShown = chat.ChatInputIsShown
                };
            }

            if (chat.ChatInputIsShown)
                chat.SetInputActive(active: false);
            if (chat.gameObject.activeSelf)
                chat.gameObject.SetActive(value: false);
        }

        private static void RestoreChatLocked()
        {
            ChatBlockState state = _chatBlockState;
            _chatBlockState = null;
            if (state == null ||
                state.Chat == null ||
                state.Chat.gameObject == null)
            {
                return;
            }

            try
            {
                if (state.Chat.gameObject.activeSelf != state.WasActive)
                    state.Chat.gameObject.SetActive(state.WasActive);
                if (state.WasActive)
                    state.Chat.SetInputActive(state.WasInputShown);
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not restore Chain chat: " +
                    exception);
            }
        }

        private static bool TryGetRemainingSeconds(
            IngameDrawModule module,
            out int remainingSeconds)
        {
            remainingSeconds = 0;
            if (module == null || TimerField == null)
                return false;

            Timer timer = (module is ComicDrawModule ? ComicTimer : TimerField).GetValue(module) as Timer;
            if (timer == null || !timer.IsActive)
                return false;

            remainingSeconds = Mathf.Clamp(
                Mathf.CeilToInt(timer.TimeRemainingInSecF),
                0,
                ushort.MaxValue);
            return true;
        }

        private static bool TryGetToolbarInsertionAnchor(
            IngameDrawModule module,
            bool collectDiagnostics,
            out int normalizedCenterX,
            out int normalizedToggleTop,
            out int normalizedTimerTop, out Rect bounds)
        {
            bounds = default;
            normalizedCenterX = 0;
            normalizedToggleTop = 0;
            normalizedTimerTop = 0;
            if (module == null || module.DrawSurface == null)
                return false;

            RectTransform surface =
                module.DrawSurface.transform as RectTransform;
            RectTransform viewport = module.transform as RectTransform;
            if (surface == null ||
                viewport == null ||
                !surface.gameObject.activeInHierarchy ||
                !viewport.gameObject.activeInHierarchy ||
                Screen.width <= 0 ||
                Screen.height <= 0)
            {
                return false;
            }

            if (!TryGetToolbarArea(module is ComicDrawModule, surface, viewport,
                    Screen.width, Screen.height, out var toolbarArea))
                return false;
            float toolbarRight = toolbarArea.xMax;
            float left = float.PositiveInfinity, right = float.NegativeInfinity;

            float bestBottomFromTop = float.NegativeInfinity;
            float topmostTopFromTop = float.PositiveInfinity;
            float bestCenterX = 0.0f;
            string bestPath = null;
            string bestSource = null;
            string bestType = null;
            bool bestActiveSelf = false;
            bool bestActiveInHierarchy = false;
            float bestMinimumX = 0.0f;
            float bestMinimumY = 0.0f;
            float bestMaximumX = 0.0f;
            float bestMaximumY = 0.0f;
            DrawingToolHub toolHub = DrawingToolHubField != null
                ? DrawingToolHubField.GetValue(module)
                    as DrawingToolHub
                : null;
            PaletteManager paletteManager = PaletteManagerField != null
                ? PaletteManagerField.GetValue(module)
                    as PaletteManager
                : null;
            if (toolHub == null || paletteManager == null)
                return false;

            foreach (FieldInfo field in DrawingToolbarControlFields)
            {
                ConsiderToolbarControl(
                    FieldGameObject(field, toolHub),
                    collectDiagnostics ? "DrawingToolHub." + (field?.Name ?? "<missing>") : null,
                    toolbarRight, ref left, ref right,
                    ref bestBottomFromTop,
                    ref topmostTopFromTop,
                    ref bestCenterX,
                    ref bestPath,
                    ref bestSource,
                    ref bestType,
                    ref bestActiveSelf,
                    ref bestActiveInHierarchy,
                    ref bestMinimumX,
                    ref bestMinimumY,
                    ref bestMaximumX,
                    ref bestMaximumY);
            }

            List<PaletteButton> hostedButtons =
                HostedPaletteButtonsField.GetValue(paletteManager)
                    as List<PaletteButton>;
            if (hostedButtons != null)
            {
                for (int index = 0; index < hostedButtons.Count; ++index)
                {
                    PaletteButton button = hostedButtons[index];
                    ConsiderToolbarControl(
                        button != null ? button.gameObject : null,
                        collectDiagnostics ? "PaletteManager.HostedButtons[" + index + "]" : null,
                        toolbarRight, ref left, ref right,
                        ref bestBottomFromTop,
                        ref topmostTopFromTop,
                        ref bestCenterX,
                        ref bestPath,
                        ref bestSource,
                        ref bestType,
                        ref bestActiveSelf,
                        ref bestActiveInHierarchy,
                        ref bestMinimumX,
                        ref bestMinimumY,
                        ref bestMaximumX,
                        ref bestMaximumY);
                }
            }

            ConsiderToolbarControl(
                FieldGameObject(AddColorButtonField, paletteManager),
                collectDiagnostics ? "PaletteManager.AddColorButton" : null,
                toolbarRight, ref left, ref right,
                ref bestBottomFromTop,
                ref topmostTopFromTop,
                ref bestCenterX,
                ref bestPath,
                ref bestSource,
                ref bestType,
                ref bestActiveSelf,
                ref bestActiveInHierarchy,
                ref bestMinimumX,
                ref bestMinimumY,
                ref bestMaximumX,
                ref bestMaximumY);
            Transform extendPalette =
                paletteManager.transform.Find(ConExtendPalettePath);
            ConsiderToolbarControl(
                extendPalette != null
                    ? extendPalette.gameObject
                    : null,
                collectDiagnostics ? "PaletteManager/" + ConExtendPalettePath : null,
                toolbarRight, ref left, ref right,
                ref bestBottomFromTop,
                ref topmostTopFromTop,
                ref bestCenterX,
                ref bestPath,
                ref bestSource,
                ref bestType,
                ref bestActiveSelf,
                ref bestActiveInHierarchy,
                ref bestMinimumX,
                ref bestMinimumY,
                ref bestMaximumX,
                ref bestMaximumY);

            if (float.IsNegativeInfinity(bestBottomFromTop) ||
                float.IsPositiveInfinity(topmostTopFromTop))
                return false;

            bounds = Rect.MinMaxRect(left, Screen.height - bestBottomFromTop, right, Screen.height - topmostTopFromTop);
            float viewportTopFromTop =
                Screen.height - toolbarArea.yMax;
            float viewportBottomFromTop =
                Screen.height - toolbarArea.yMin;
            float scale = Mathf.Clamp(
                Screen.height / 1440.0f, 0.5f, 3.0f);
            float toggleSize = 28.0f * scale;
            float timerHeight = 26.0f * scale;
            float edge = 6.0f * scale;
            float availableTopGap =
                topmostTopFromTop - viewportTopFromTop;
            float availableBottomGap =
                viewportBottomFromTop - bestBottomFromTop;
            float timerTopFromTop = viewportTopFromTop +
                (availableTopGap - timerHeight) * 0.5f;
            float toggleTopFromTop = bestBottomFromTop +
                (availableBottomGap - toggleSize) * 0.5f;

            toggleTopFromTop = Mathf.Clamp(
                toggleTopFromTop,
                edge,
                Mathf.Max(edge, Screen.height - toggleSize - edge));
            timerTopFromTop = Mathf.Clamp(
                timerTopFromTop,
                edge,
                Mathf.Max(edge, Screen.height - timerHeight - edge));

            normalizedCenterX = Mathf.RoundToInt(
                Mathf.Clamp01(bestCenterX / Screen.width) * ConMaximumCoordinate);
            normalizedToggleTop = Mathf.RoundToInt(
                Mathf.Clamp01(toggleTopFromTop / Screen.height) * ConMaximumCoordinate);
            normalizedTimerTop = Mathf.RoundToInt(
                Mathf.Clamp01(timerTopFromTop / Screen.height) * ConCompactCoordinateMaximum);
            if (!collectDiagnostics)
                return true;

            _anchorDiagnostics =
                "source=" + (bestSource ?? "<unknown>") +
                " type=" + (bestType ?? "<unknown>") +
                " path=" + (bestPath ?? "<unknown>") +
                " activeSelf=" + bestActiveSelf.ToString() +
                " activeInHierarchy=" +
                    bestActiveInHierarchy.ToString() +
                " bounds=(" + bestMinimumX.ToString("F1") +
                "," + bestMinimumY.ToString("F1") +
                ")-(" + bestMaximumX.ToString("F1") +
                "," + bestMaximumY.ToString("F1") + ")" +
                " toolbarRightLimit=" + toolbarRight.ToString("F1") +
                " toolbarTop=" + topmostTopFromTop.ToString("F1") +
                " toolbarBottom=" + bestBottomFromTop.ToString("F1") +
                " viewportPath=" + GetHierarchyPath(viewport) +
                " viewportTop=" + viewportTopFromTop.ToString("F1") +
                " viewportBottom=" +
                    viewportBottomFromTop.ToString("F1") +
                " placement=split-gaps" +
                " timerTop=" + timerTopFromTop.ToString("F1") +
                " toggleTop=" + toggleTopFromTop.ToString("F1");

            return true;
        }

        internal static bool TryGetToolbarArea(bool comic, RectTransform surface, RectTransform viewport,
            int screenWidth, int screenHeight, out Rect area)
        {
            area = new Rect(0f, 0f, screenWidth, screenHeight);
            if (screenWidth <= 0 || screenHeight <= 0) return false;
            if (comic) return true;
            if (!TryGetScreenBounds(surface, out float left, out _, out _, out _) ||
                !TryGetScreenBounds(viewport, out _, out float bottom, out _, out float top)) return false;
            area = Rect.MinMaxRect(0f, bottom, left, top);
            return true;
        }

        private static void ConsiderToolbarControl(
            GameObject target,
            string source,
            float toolbarRight, ref float left, ref float right,
            ref float bestBottomFromTop,
            ref float topmostTopFromTop,
            ref float bestCenterX,
            ref string bestPath,
            ref string bestSource,
            ref string bestType,
            ref bool bestActiveSelf,
            ref bool bestActiveInHierarchy,
            ref float bestMinimumX,
            ref float bestMinimumY,
            ref float bestMaximumX,
            ref float bestMaximumY)
        {
            if (target == null)
                return;

            Selectable control = target.GetComponent<Selectable>();
            if (control == null ||
                control.gameObject == null ||
                !control.gameObject.activeInHierarchy ||
                !control.gameObject.scene.IsValid() ||
                !control.gameObject.scene.isLoaded)
            {
                return;
            }

            RectTransform controlTransform =
                control.transform as RectTransform;
            float minimumX;
            float minimumY;
            float maximumX;
            float maximumY;
            if (controlTransform == null ||
                !TryGetScreenBounds(
                    controlTransform,
                    out minimumX,
                    out minimumY,
                    out maximumX,
                    out maximumY))
            {
                return;
            }

            float width = maximumX - minimumX;
            float height = maximumY - minimumY;
            if (width < 8.0f || height < 8.0f ||
                minimumX < -1.0f ||
                maximumX > toolbarRight + 1.0f ||
                maximumX <= 0.0f ||
                minimumY >= Screen.height ||
                maximumY <= 0.0f)
            {
                return;
            }

            left = Mathf.Min(left, minimumX);
            right = Mathf.Max(right, maximumX);
            float bottomFromTop = Screen.height - minimumY;
            float topFromTop = Screen.height - maximumY;
            topmostTopFromTop = Mathf.Min(
                topmostTopFromTop, topFromTop);
            if (bottomFromTop <= bestBottomFromTop)
                return;
            bestBottomFromTop = bottomFromTop;
            bestCenterX = (minimumX + maximumX) * 0.5f;
            if (source == null)
                return;
            bestPath = GetHierarchyPath(control.transform);
            bestSource = source;
            bestType = control.GetType().FullName;
            bestActiveSelf = control.gameObject.activeSelf;
            bestActiveInHierarchy =
                control.gameObject.activeInHierarchy;
            bestMinimumX = minimumX;
            bestMinimumY = minimumY;
            bestMaximumX = maximumX;
            bestMaximumY = maximumY;
        }

        private static string GetHierarchyPath(Transform transform)
        {
            string path = String.Empty;
            int depth = 0;
            while (transform != null && depth < 32)
            {
                path = String.IsNullOrEmpty(path)
                    ? transform.name
                    : transform.name + "/" + path;
                transform = transform.parent;
                ++depth;
            }
            return path;
        }

        private static bool TryGetScreenBounds(
            RectTransform transform,
            out float minimumX,
            out float minimumY,
            out float maximumX,
            out float maximumY)
        {
            minimumX = float.PositiveInfinity;
            minimumY = float.PositiveInfinity;
            maximumX = float.NegativeInfinity;
            maximumY = float.NegativeInfinity;
            if (transform == null)
                return false;

            Canvas canvas = transform.GetComponentInParent<Canvas>();
            Camera camera = canvas != null &&
                            canvas.renderMode !=
                                RenderMode.ScreenSpaceOverlay
                ? canvas.worldCamera ?? Camera.main
                : null;
            transform.GetWorldCorners(CanvasCorners);
            foreach (Vector3 corner in CanvasCorners)
            {
                Vector2 screen =
                    RectTransformUtility.WorldToScreenPoint(
                        camera, corner);
                minimumX = Mathf.Min(minimumX, screen.x);
                minimumY = Mathf.Min(minimumY, screen.y);
                maximumX = Mathf.Max(maximumX, screen.x);
                maximumY = Mathf.Max(maximumY, screen.y);
            }

            return !float.IsNaN(minimumX) &&
                   !float.IsInfinity(minimumX) &&
                   !float.IsNaN(minimumY) &&
                   !float.IsInfinity(minimumY) &&
                   !float.IsNaN(maximumX) &&
                   !float.IsInfinity(maximumX) &&
                   !float.IsNaN(maximumY) &&
                   !float.IsInfinity(maximumY) &&
                   maximumX > minimumX &&
                   maximumY > minimumY;
        }

        private static long PackSnapshot(
            bool isHidden,
            bool hasAnchor,
            int normalizedX,
            int normalizedY,
            bool hasTimer,
            int remainingSeconds,
            int normalizedTimerTop)
        {
            long result = 1L;
            if (isHidden)
                result |= 1L << 1;
            if (hasAnchor)
                result |= 1L << 2;
            result |= (long)(normalizedX & ConMaximumCoordinate) << 3;
            result |= (long)(normalizedY & ConMaximumCoordinate) << 19;
            int packedTimer = Mathf.Clamp(
                remainingSeconds, 0, ConMaximumTimerSeconds);
            result |= (long)packedTimer << 35;
            if (hasTimer)
                result |= 1L << 51;
            result |= (long)(
                normalizedTimerTop & ConCompactCoordinateMaximum) << 52;
            return result;
        }

        private static void RestoreLocked()
        {
            RestoreChatLocked();
            RemoveDrawingToolsBlockerLocked();
            for (int index = HiddenCanvasGroupStates.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState state =
                    HiddenCanvasGroupStates[index];
                if (state == null || state.Group == null)
                    continue;
                try
                {
                    state.Group.alpha = state.WasAlpha;
                    state.Group.interactable = state.WasInteractable;
                    state.Group.blocksRaycasts =
                        state.WasBlocksRaycasts;
                    state.Group.ignoreParentGroups =
                        state.WasIgnoreParentGroups;
                    if (state.WasCreated)
                        UnityEngine.Object.Destroy(state.Group);
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not restore hidden UI group: " +
                        exception);
                }
            }

            for (int index = HiddenGameObjectStates.Count - 1;
                 index >= 0;
                 --index)
            {
                GameObjectActiveState state =
                    HiddenGameObjectStates[index];
                if (state == null || state.Target == null)
                    continue;
                try
                {
                    if (!state.Target.activeSelf)
                        state.Target.SetActive(true);
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not restore hidden UI root: " +
                        exception);
                }
            }

            for (int index = HiddenParticleRendererStates.Count - 1;
                 index >= 0;
                 --index)
            {
                ParticleRendererState state =
                    HiddenParticleRendererStates[index];
                if (state == null || state.Renderer == null)
                    continue;
                try
                {
                    state.Renderer.enabled = state.WasEnabled;
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not restore hidden timer " +
                        "particle renderer: " + exception);
                }
            }

            HiddenCanvasGroupStates.Clear();
            HiddenGameObjectRoots.Clear();
            HiddenGameObjectStates.Clear();
            HiddenParticleRendererStates.Clear();
            _sessionModule = null;
            _isHidden = false;
            _anchorDiagnostics = "anchor unavailable";
        }
    }
}
