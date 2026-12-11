using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.InputSystem;
using UnityEngine.InputSystem.UI;

namespace Strokora.GameBridge
{
    public sealed class PaletteFillDragHandle : MonoBehaviour,
        IPointerDownHandler,
        IBeginDragHandler,
        IDragHandler,
        IEndDragHandler,
        IPointerUpHandler,
        ICancelHandler
    {
        private PaletteButton _paletteButton;
        private DrawModule _drawModule;

        internal void Configure(
            PaletteButton button,
            DrawModule module)
        {
            _paletteButton = button;
            _drawModule = module;
        }

        public void OnPointerDown(PointerEventData eventData)
        {
            PaletteFillDragBridge.Begin(
                this, _paletteButton, _drawModule, eventData);
        }

        public void OnBeginDrag(PointerEventData eventData)
        {
            PaletteFillDragBridge.BeginDrag(this, eventData);
        }

        public void OnDrag(PointerEventData eventData)
        {
            PaletteFillDragBridge.Move(this, eventData);
        }

        public void OnEndDrag(PointerEventData eventData)
        {
            PaletteFillDragBridge.Finish(this, eventData);
        }

        public void OnPointerUp(PointerEventData eventData)
        {
            PaletteFillDragBridge.Finish(this, eventData);
        }

        public void OnCancel(BaseEventData eventData)
        {
            PaletteFillDragBridge.Cancel(this);
        }

        private void OnDisable()
        {
            PaletteFillDragBridge.Cancel(this);
        }

        private void OnDestroy()
        {
            PaletteFillDragBridge.Cancel(this);
        }
    }

    internal static class PaletteFillDragBridge
    {
        private const float ConPenContactPressureThreshold = 0.001f;
        private const int ConPenReleaseConfirmationFrames = 4;

        private static readonly MethodInfo CreateNewFillMethod =
            ReflectionHelper.FindMethod(
                typeof(DrawModule),
                "CreateNewFill",
                typeof(void), new[] {typeof(Vector2)},
                true);

        internal static void CreateNativeFill(DrawModule module, Vector2 point) =>
            CreateNewFillMethod.Invoke(module, new object[] { point });

        private static readonly MethodInfo FillSelectedShapeMethod =
            ReflectionHelper.FindMethod(
                typeof(SelectiveFillableLine),
                "FillThisWithDMColor",
                typeof(void), Type.EmptyTypes,
                true);

        private static readonly FieldInfo PaletteManagerField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "PaletteManager", typeof(global::PaletteManager));

        private static readonly FieldInfo HostedButtonsField =
            ReflectionHelper.FindField(
                typeof(PaletteManager), "HostedButtons", typeof(global::System.Collections.Generic.List<PaletteButton>));

        private static readonly FieldInfo LineDrawModuleField =
            ReflectionHelper.FindField(
                typeof(AbstractLineSelect), "myDrawModule", typeof(global::DrawModule));

        private static readonly FieldInfo LineDrawableField =
            ReflectionHelper.FindField(
                typeof(AbstractLineSelect), "myDrawable", typeof(global::DrawableElement));

        private static readonly MethodInfo ResetUiPointersMethod =
            ReflectionHelper.FindMethod(
                typeof(InputSystemUIInputModule),
                "ResetPointers",
                typeof(void), Type.EmptyTypes,
                true);

        private static readonly List<RaycastResult> PointerRaycastHits =
            new List<RaycastResult>();

        private static bool _isFeatureEnabled;
        private static bool _isInputAllowed;
        private static EventSystem _pointerRaycastSystem;
        private static PointerEventData _pointerRaycastEvent;
        private static InputSystemUIInputModule _configuredInputModule;
        private static UIPointerBehavior _originalPointerBehavior;
        private static bool _isPointerBehaviorOverridden;
        private static DrawModule _pointerStateDrawModule;
        private static PaletteFillDragHandle _activeHandle;
        private static DrawModule _activeModule;
        private static DrawableSurface _pickupSurface;
        private static int _activePointerId = int.MinValue;
        private static Pen _activePen;
        private static DrawModule.DrawTool _previousTool =
            DrawModule.DrawTool.Brush;
        private static int _packedRgb;
        private static Vector2 _pointerPosition;
        private static Vector2 _pointerDownPosition;
        private static bool _hasPointerPosition;
        private static bool _isDragStarted;
        private static bool _isFillToolActivated;
        private static int _pointerDownFrame = -1;
        private static int _inactivePenFrameCount;

        public static int IsSupported()
        {
            return CreateNewFillMethod != null &&
                   FillSelectedShapeMethod != null &&
                   PaletteManagerField != null &&
                   HostedButtonsField != null &&
                   LineDrawModuleField != null &&
                   LineDrawableField != null &&
                   ResetUiPointersMethod != null
                ? 1
                : 0;
        }

        public static int SetEnabled(int enabled)
        {
            _isFeatureEnabled = enabled != 0;
            if (_isFeatureEnabled)
            {
                EnsureIndependentUiPointers();
            }
            else
            {
                _isInputAllowed = false;
                CancelActive();
                _pointerStateDrawModule = null;
                RestoreUiPointerBehavior();
            }
            return IsSupported();
        }

        public static int ShouldSuppressPrimaryDown()
        {
            try
            {
                if (!_isFeatureEnabled || !_isInputAllowed)
                    return 0;

                if (HasActiveGesture() &&
                    ShouldCancelActivePenForMousePress())
                {
                    CancelActive();
                    return 1;
                }

                if (HasActiveGesture())
                    return 1;

                Vector2 screenPosition;
                if (!DrawInput.PointerPositionScreen(
                        out screenPosition))
                {
                    return 0;
                }
                return IsPointerOverPaletteHandle(screenPosition) ? 1 : 0;
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not classify palette primary input: " +
                    exception);
                return HasActiveGesture() ? 1 : 0;
            }
        }

        public static long Tick(
            DrawModule drawModule,
            int allowInput)
        {
            try
            {
                _isInputAllowed = allowInput != 0;
                if (!_isFeatureEnabled)
                {
                    CancelActive();
                    _pointerStateDrawModule = null;
                    RestoreUiPointerBehavior();
                    return 0L;
                }

                EnsureIndependentUiPointers();
                SynchronizePointerLifecycle(drawModule);

                if (HasActiveGesture() &&
                    (_activeHandle == null ||
                     !_isInputAllowed ||
                     drawModule == null ||
                     !ReferenceEquals(_activeModule, drawModule) ||
                     !ReferenceEquals(_pickupSurface, drawModule.DrawSurface) ||
                     !drawModule.isActiveAndEnabled ||
                     drawModule.HasSubmitted ||
                     !drawModule.CanDraw()))
                {
                    CancelActive();
                }

                if (HasActiveGesture())
                {
                    UpdateActivePenGesture();
                }

                if (drawModule != null &&
                    drawModule.isActiveAndEnabled)
                {
                    EnsureHandles(drawModule);
                }

                if (HasActiveGesture() &&
                    ShouldActivateFill(
                        _pointerDownFrame,
                        Time.frameCount,
                        _isDragStarted) &&
                    !EnsureFillToolActive())
                {
                    CancelActive();
                    return 0L;
                }

                return PackSnapshot();
            }
            catch (Exception exception)
            {
                CancelActive();
                Debug.LogError(
                    "[咕咕插件] Could not update palette fill drag: " +
                    exception);
                return 0L;
            }
        }

        internal static void Begin(
            PaletteFillDragHandle handle,
            PaletteButton button,
            DrawModule drawModule,
            PointerEventData eventData)
        {
            if (!_isFeatureEnabled ||
                !_isInputAllowed ||
                handle == null ||
                button == null ||
                eventData == null ||
                eventData.button != PointerEventData.InputButton.Left ||
                drawModule == null ||
                !button.isActiveAndEnabled ||
                !drawModule.isActiveAndEnabled ||
                drawModule.HasSubmitted ||
                !drawModule.CanDraw())
            {
                return;
            }

            Pen pointerPen = PenFor(eventData);
            if (HasActiveGesture())
            {
                bool isSameSource = pointerPen != null
                    ? _activePen != null &&
                      ReferenceEquals(_activePen, pointerPen)
                    : _activePen == null &&
                      eventData.pointerId == _activePointerId;
                if (!ShouldReplaceActiveGesture(
                        isSameSource,
                        _pointerDownFrame == Time.frameCount))
                {
                    return;
                }

                CancelActive();
            }

            DrawModule.DrawTool restoreTool =
                drawModule.ActiveDrawTool;
            try
            {
                PaletteColor paletteColor = button.PaletteColor;
                PaletteManager manager =
                    PaletteManagerField.GetValue(drawModule)
                    as PaletteManager;
                if (manager == null)
                {
                    throw new InvalidOperationException(
                        "The active draw module has no palette manager.");
                }

                manager.ForwardClick(
                    button.Index, paletteColor.AsUnityColor());
                button.Select();

                _activeHandle = handle;
                _activeModule = drawModule;
                _pickupSurface = drawModule.DrawSurface;
                _activePointerId = eventData.pointerId;
                _activePen = pointerPen;
                _previousTool = restoreTool;
                _pointerDownFrame = Time.frameCount;
                _isDragStarted = false;
                _isFillToolActivated = false;
                _packedRgb = PackRgb(
                    drawModule.GetActiveColorToUse());
                _pointerDownPosition = eventData.position;
                UpdatePointer(eventData.position);
            }
            catch (Exception exception)
            {
                ClearActive();
                Debug.LogError(
                    "[咕咕插件] Could not start palette fill drag: " +
                    exception);
            }
        }

        internal static void BeginDrag(
            PaletteFillDragHandle handle,
            PointerEventData eventData)
        {
            if (!IsPointerOwnedByHandle(handle, eventData))
                return;
            _inactivePenFrameCount = 0;
            _isDragStarted = true;
            Move(handle, eventData);
        }

        internal static void Move(
            PaletteFillDragHandle handle,
            PointerEventData eventData)
        {
            if (!IsPointerOwnedByHandle(handle, eventData))
                return;
            if (!_isFeatureEnabled || !_isInputAllowed)
            {
                CancelActive();
                return;
            }
            _inactivePenFrameCount = 0;
            _isDragStarted = true;
            UpdatePointer(eventData.position);
        }

        internal static void Finish(
            PaletteFillDragHandle handle,
            PointerEventData eventData)
        {
            if (!IsPointerOwnedByHandle(handle, eventData))
                return;
            UpdatePointer(eventData.position);
            FinishActive(true);
        }

        internal static void Cancel(PaletteFillDragHandle handle)
        {
            if (ReferenceEquals(_activeHandle, handle))
                CancelActive();
        }

        private static bool HasActiveGesture()
        {
            return !ReferenceEquals(_activeHandle, null);
        }

        private static bool IsPointerOwnedByHandle(
            PaletteFillDragHandle handle,
            PointerEventData eventData)
        {
            ExtendedPointerEventData extended =
                eventData as ExtendedPointerEventData;
            bool isSamePen = _activePen != null &&
                           extended != null &&
                           ReferenceEquals(
                               _activePen, extended.device);
            return HasActiveGesture() &&
                   ReferenceEquals(_activeHandle, handle) &&
                   eventData != null &&
                   IsPointerIdentityMatch(
                       _activePointerId,
                       eventData.pointerId,
                        isSamePen);
        }

        internal static bool IsPointerIdentityMatch(
            int expectedPointerId,
            int candidatePointerId,
            bool isSamePenDevice)
        {
            return candidatePointerId == expectedPointerId ||
                   isSamePenDevice;
        }

        private static void CancelActive()
        {
            if (HasActiveGesture())
                FinishActive(false);
        }

        private static void FinishActive(bool shouldCommitGesture)
        {
            DrawModule drawModule = _activeModule;
            DrawModule.DrawTool restoreTool = _previousTool;
            bool hasFillToolOwnership = false;
            DrawableElement recoloredDrawable = null;
            try
            {
                if (drawModule == null || !ReferenceEquals(drawModule.DrawSurface, _pickupSurface))
                    return;

                bool shouldCommit = shouldCommitGesture && _isDragStarted;
                if (shouldCommit &&
                    !_isFillToolActivated &&
                    !EnsureFillToolActive())
                {
                    return;
                }

                hasFillToolOwnership =
                    _isFillToolActivated &&
                    drawModule.ActiveDrawTool ==
                    DrawModule.DrawTool.Fill;
                if (!hasFillToolOwnership ||
                    !shouldCommit ||
                    drawModule.HasSubmitted ||
                    !drawModule.CanDraw() ||
                    !_hasPointerPosition ||
                    !IsGestureColorMatch(
                        _packedRgb,
                        PackRgb(drawModule.GetActiveColorToUse())))
                {
                    return;
                }

                Vector2 worldPoint;
                if (!TryGetWorldPoint(
                        drawModule,
                        _pointerPosition,
                        out worldPoint))
                {
                    return;
                }

                var hit = FillBridge.ResolveBucketHit(drawModule, worldPoint, out var selectedShape);
                if (hit == VirtualBucketHit.Ignore) return;
                if (hit == VirtualBucketHit.Native) selectedShape = FillableShapeUnderPointer(drawModule, worldPoint);
                if (selectedShape != null)
                {
                    DrawableElement selectedDrawable =
                        LineDrawableField.GetValue(selectedShape)
                            as DrawableElement;
                    FillSelectedShapeMethod.Invoke(
                        selectedShape, null);
                    recoloredDrawable = selectedDrawable;
                    return;
                }

                CreateNativeFill(drawModule, worldPoint);
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not finish palette fill drag: " +
                    exception);
            }
            finally
            {
                if (hasFillToolOwnership && drawModule != null)
                {
                    try
                    {
                        RestoreTool(drawModule, restoreTool);
                    }
                    catch (Exception exception)
                    {
                        Debug.LogError(
                            "[咕咕插件] Could not restore tool after palette " +
                            "fill drag: " + exception);
                    }
                }
                if (recoloredDrawable != null) DrawingEditCoordinator.Touch(drawModule);
                ClearActive();
            }
        }

        internal static bool ShouldActivateFill(
            int downFrame,
            int currentFrame,
            bool hasDragStarted)
        {
            return hasDragStarted && currentFrame != downFrame;
        }

        internal static bool HasExceededDragThreshold(
            Vector2 start,
            Vector2 current,
            float thresholdPixels)
        {
            float threshold = Mathf.Max(0f, thresholdPixels);
            float squaredDistance =
                (current - start).sqrMagnitude;
            return squaredDistance > 0f &&
                   squaredDistance >= threshold * threshold;
        }

        internal static bool ShouldFinishPolledPen(
            int downFrame,
            int currentFrame,
            int inactiveFrameCount)
        {
            return currentFrame != downFrame &&
                   inactiveFrameCount >=
                   ConPenReleaseConfirmationFrames;
        }

        internal static int NextInactivePenFrameCount(
            int currentCount,
            bool hasContact)
        {
            if (hasContact)
                return 0;
            return Math.Min(
                Math.Max(0, currentCount) + 1,
                ConPenReleaseConfirmationFrames);
        }

        internal static bool HasActivePenContact(
            bool isPressed,
            bool isPressedThisFrame,
            float pressure)
        {
            bool hasPressure =
                !float.IsNaN(pressure) &&
                !float.IsInfinity(pressure) &&
                pressure > ConPenContactPressureThreshold;
            return hasPressure ||
                   (isPressed && isPressedThisFrame);
        }

        internal static bool ShouldCaptureCompatibilityPen(
            bool hasContact,
            Vector2 eventPosition,
            Vector2 penPosition,
            float maximumDistancePixels)
        {
            if (!hasContact ||
                !IsFinite(eventPosition) ||
                !IsFinite(penPosition))
            {
                return false;
            }

            float maximumDistance =
                Mathf.Max(0f, maximumDistancePixels);
            return (eventPosition - penPosition).sqrMagnitude <=
                   maximumDistance * maximumDistance;
        }

        internal static bool ShouldCancelPenForMousePress(
            bool isMousePressedThisFrame,
            Vector2 mousePosition,
            Vector2 penPosition,
            float compatibilityRadiusPixels)
        {
            return isMousePressedThisFrame &&
                   !ShouldCaptureCompatibilityPen(
                       true,
                       mousePosition,
                       penPosition,
                       compatibilityRadiusPixels);
        }

        internal static bool ShouldReplaceActiveGesture(
            bool isSameInputSource,
            bool isSameFrameStart)
        {
            return !isSameInputSource || !isSameFrameStart;
        }

        internal static bool IsGestureColorMatch(
            int expectedPackedRgb,
            int currentPackedRgb)
        {
            return (expectedPackedRgb & 0x00ffffff) ==
                   (currentPackedRgb & 0x00ffffff);
        }

        private static void UpdateActivePenGesture()
        {
            Pen pen = _activePen;
            if (pen == null)
                return;
            if (!pen.added || pen.position == null)
            {
                CancelActive();
                return;
            }

            Vector2 polledPosition = pen.position.ReadValue();
            if (!float.IsNaN(polledPosition.x) &&
                !float.IsNaN(polledPosition.y) &&
                !float.IsInfinity(polledPosition.x) &&
                !float.IsInfinity(polledPosition.y))
            {
                if (!_isDragStarted &&
                    HasExceededDragThreshold(
                        _pointerDownPosition,
                        polledPosition,
                        CurrentDragThresholdPixels()))
                {
                    _isDragStarted = true;
                }
                UpdatePointer(polledPosition);
            }

            if (Time.frameCount != _pointerDownFrame)
            {
                _inactivePenFrameCount =
                    NextInactivePenFrameCount(
                        _inactivePenFrameCount,
                        IsPenContactActive(pen));
            }

            if (ShouldFinishPolledPen(
                    _pointerDownFrame,
                    Time.frameCount,
                    _inactivePenFrameCount))
            {
                FinishActive(true);
            }
        }

        private static float CurrentDragThresholdPixels()
        {
            EventSystem current = EventSystem.current;
            return current == null
                ? 5f
                : Mathf.Max(1f, current.pixelDragThreshold);
        }

        private static Pen PenFor(PointerEventData eventData)
        {
            ExtendedPointerEventData extended =
                eventData as ExtendedPointerEventData;
            Pen eventPen = extended == null
                ? null
                : extended.device as Pen;
            if (eventPen != null && eventPen.added)
                return eventPen;

            Pen current = Pen.current;
            if (!IsPenContactActive(current) ||
                current.position == null)
            {
                return null;
            }

            Vector2 penPosition = current.position.ReadValue();
            return ShouldCaptureCompatibilityPen(
                    true,
                    eventData.position,
                    penPosition,
                    CurrentCompatibilityPenRadiusPixels())
                ? current
                : null;
        }

        private static bool IsPenContactActive(Pen pen)
        {
            if (pen == null || !pen.added)
                return false;

            bool isPressed =
                (pen.tip != null && pen.tip.isPressed) ||
                (pen.press != null && pen.press.isPressed);
            bool isPressedThisFrame =
                (pen.tip != null && pen.tip.wasPressedThisFrame) ||
                (pen.press != null && pen.press.wasPressedThisFrame);
            float pressure = pen.pressure == null
                ? 0f
                : pen.pressure.ReadValue();
            return HasActivePenContact(
                isPressed, isPressedThisFrame, pressure);
        }

        private static float CurrentCompatibilityPenRadiusPixels()
        {
            return Mathf.Max(
                8f, CurrentDragThresholdPixels() * 2f);
        }

        private static bool ShouldCancelActivePenForMousePress()
        {
            Pen pen = _activePen;
            Mouse mouse = Mouse.current;
            if (pen == null ||
                mouse == null ||
                mouse.leftButton == null ||
                !mouse.leftButton.wasPressedThisFrame ||
                mouse.position == null ||
                pen.position == null)
            {
                return false;
            }

            return ShouldCancelPenForMousePress(
                true,
                mouse.position.ReadValue(),
                pen.position.ReadValue(),
                CurrentCompatibilityPenRadiusPixels());
        }

        private static bool IsFinite(Vector2 position)
        {
            return !float.IsNaN(position.x) &&
                   !float.IsNaN(position.y) &&
                   !float.IsInfinity(position.x) &&
                   !float.IsInfinity(position.y);
        }

        private static bool EnsureFillToolActive()
        {
            if (!HasActiveGesture() || _activeModule == null || !ReferenceEquals(_activeModule.DrawSurface, _pickupSurface))
                return false;
            if (_isFillToolActivated)
            {
                return _activeModule.ActiveDrawTool ==
                       DrawModule.DrawTool.Fill;
            }

            _activeModule.ActivateTool(DrawModule.DrawTool.Fill);
            _isFillToolActivated =
                _activeModule.ActiveDrawTool ==
                DrawModule.DrawTool.Fill;
            return _isFillToolActivated;
        }

        private static void EnsureHandles(DrawModule drawModule)
        {
            PaletteManager manager =
                PaletteManagerField.GetValue(drawModule)
                as PaletteManager;
            IList<PaletteButton> buttons = manager == null
                ? null
                : HostedButtonsField.GetValue(manager)
                    as IList<PaletteButton>;
            if (buttons == null)
                return;

            for (int index = 0; index < buttons.Count; ++index)
            {
                PaletteButton button = buttons[index];
                if (button == null)
                    continue;

                PaletteFillDragHandle handle =
                    button.GetComponent<PaletteFillDragHandle>();
                if (handle == null)
                {
                    handle = button.gameObject
                        .AddComponent<PaletteFillDragHandle>();
                }
                handle.Configure(button, drawModule);
            }
        }

        private static bool TryGetWorldPoint(
            DrawModule drawModule,
            Vector2 screenPosition,
            out Vector2 worldPoint)
        {
            worldPoint = default;
            DrawableSurface surface = drawModule == null
                ? null
                : drawModule.DrawSurface;
            Camera main = Camera.main;
            if (surface == null ||
                !surface.IsInitialised ||
                main == null ||
                !surface.ContainsPoint(screenPosition, main) ||
                !IsDirectlyOverDrawSurface(screenPosition, drawModule is ComicDrawModule ? surface : null))
            {
                return false;
            }

            return drawModule.GetWorldCoordsIfOverDrawSurface(
                out worldPoint);
        }

        private static bool IsPointerOverPaletteHandle(
            Vector2 screenPosition)
        {
            if (!RaycastPointer(screenPosition))
                return false;

            foreach (RaycastResult hit in PointerRaycastHits)
            {
                GameObject hitObject = hit.gameObject;
                if (hitObject != null &&
                    hitObject.GetComponentInParent<
                        PaletteFillDragHandle>() != null)
                {
                    return true;
                }
            }
            return false;
        }

        private static bool IsDirectlyOverDrawSurface(
            Vector2 screenPosition, DrawableSurface panel)
        {
            if (!RaycastPointer(screenPosition))
                return false;

            foreach (RaycastResult hit in PointerRaycastHits)
            {
                GameObject hitObject = hit.gameObject;
                if (hitObject != null &&
                    hitObject.CompareTag("DrawingTool"))
                {
                    return false;
                }
            }

            foreach (RaycastResult hit in PointerRaycastHits)
            {
                GameObject hitObject = hit.gameObject;
                if (hitObject == null)
                    continue;
                var surface = hitObject.GetComponent<DrawableSurface>();
                if (surface != null)
                    return panel == null || ReferenceEquals(surface,panel);

                UnityEngine.UI.Image image =
                    hitObject.GetComponent<UnityEngine.UI.Image>();
                if (image != null && image.raycastTarget)
                    return false;
            }
            return false;
        }

        private static bool RaycastPointer(Vector2 screenPosition)
        {
            EventSystem current = EventSystem.current;
            if (current == null)
                return false;

            if (_pointerRaycastEvent == null ||
                !ReferenceEquals(_pointerRaycastSystem, current))
            {
                _pointerRaycastSystem = current;
                _pointerRaycastEvent = new PointerEventData(current);
            }

            _pointerRaycastEvent.position = screenPosition;
            PointerRaycastHits.Clear();
            current.RaycastAll(
                _pointerRaycastEvent, PointerRaycastHits);
            return true;
        }

        private static void EnsureIndependentUiPointers()
        {
            InputSystemUIInputModule current =
                EventSystem.current == null
                    ? null
                    : EventSystem.current.currentInputModule
                        as InputSystemUIInputModule;
            if (ReferenceEquals(_configuredInputModule, current))
            {
                bool hasBehaviorChanged =
                    current != null &&
                    current.pointerBehavior !=
                    UIPointerBehavior.AllPointersAsIs;
                if (hasBehaviorChanged)
                {
                    ResetUiPointers(current);
                    current.pointerBehavior =
                        UIPointerBehavior.AllPointersAsIs;
                }
                return;
            }

            RestoreUiPointerBehavior();
            if (current == null)
                return;

            _configuredInputModule = current;
            _originalPointerBehavior = current.pointerBehavior;
            _isPointerBehaviorOverridden = true;
            ResetUiPointers(current);
            current.pointerBehavior =
                UIPointerBehavior.AllPointersAsIs;
        }

        private static void SynchronizePointerLifecycle(
            DrawModule drawModule)
        {
            bool hasDrawModuleChanged =
                !ReferenceEquals(_pointerStateDrawModule, drawModule);
            if (!hasDrawModuleChanged)
                return;

            CancelActive();
            ResetUiPointers(_configuredInputModule);
            _pointerStateDrawModule = drawModule;
        }

        private static void ResetUiPointers(
            InputSystemUIInputModule inputModule)
        {
            if (inputModule == null || ResetUiPointersMethod == null)
                return;

            try
            {
                ResetUiPointersMethod.Invoke(inputModule, null);
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not reset palette UI pointer state: " +
                    exception);
            }
        }

        private static void RestoreUiPointerBehavior()
        {
            if (_isPointerBehaviorOverridden &&
                _configuredInputModule != null)
            {
                ResetUiPointers(_configuredInputModule);
                _configuredInputModule.pointerBehavior =
                    _originalPointerBehavior;
            }

            _configuredInputModule = null;
            _originalPointerBehavior = default;
            _isPointerBehaviorOverridden = false;
        }

        private static long PackSnapshot()
        {
            if (!HasActiveGesture() ||
                _activeHandle == null ||
                !_hasPointerPosition ||
                Screen.width <= 0 ||
                Screen.height <= 0 ||
                float.IsNaN(_pointerPosition.x) ||
                float.IsNaN(_pointerPosition.y) ||
                float.IsInfinity(_pointerPosition.x) ||
                float.IsInfinity(_pointerPosition.y))
            {
                return 0L;
            }

            int normalizedX = Mathf.RoundToInt(
                Mathf.Clamp01(
                    _pointerPosition.x / Screen.width) *
                ushort.MaxValue);
            int normalizedY = Mathf.RoundToInt(
                Mathf.Clamp01(
                    1f - _pointerPosition.y / Screen.height) *
                ushort.MaxValue);

            return 1L |
                   ((long)(_packedRgb & 0x00ffffff) << 1) |
                   ((long)(normalizedX & 0xffff) << 25) |
                   ((long)(normalizedY & 0xffff) << 41);
        }

        private static void UpdatePointer(Vector2 position)
        {
            _pointerPosition = position;
            _hasPointerPosition = true;
        }

        private static void ClearActive()
        {
            _activeHandle = null;
            _activeModule = null;
            _pickupSurface = null;
            _activePointerId = int.MinValue;
            _activePen = null;
            _previousTool = DrawModule.DrawTool.Brush;
            _packedRgb = 0;
            _pointerPosition = default;
            _pointerDownPosition = default;
            _hasPointerPosition = false;
            _isDragStarted = false;
            _isFillToolActivated = false;
            _pointerDownFrame = -1;
            _inactivePenFrameCount = 0;
        }

        private static SelectiveFillableLine FillableShapeUnderPointer(
            DrawModule drawModule,
            Vector2 worldPoint)
        {
            SelectiveFillableLine selected = null;
            int highestSortingOrder = int.MinValue;
            foreach (SelectiveFillableLine candidate in
                SelectiveFillableLine.SelectiveFillableLines)
            {
                if (candidate == null || !candidate.isActiveAndEnabled ||
                    !ReferenceEquals(
                        LineDrawModuleField.GetValue(candidate),
                        drawModule))
                {
                    continue;
                }

                DrawableElement drawable =
                    LineDrawableField.GetValue(candidate)
                    as DrawableElement;
                if (drawable == null ||
                    !drawable.OverlapsPoint(worldPoint))
                {
                    continue;
                }

                int sortingOrder =
                    drawable.GetGenericRenderer().SortingOrder;
                if (sortingOrder > highestSortingOrder)
                {
                    highestSortingOrder = sortingOrder;
                    selected = candidate;
                }
            }
            return selected;
        }

        private static int PackRgb(Color color)
        {
            int red = Mathf.RoundToInt(
                Mathf.Clamp01(color.r) * 255f);
            int green = Mathf.RoundToInt(
                Mathf.Clamp01(color.g) * 255f);
            int blue = Mathf.RoundToInt(
                Mathf.Clamp01(color.b) * 255f);
            return (red << 16) | (green << 8) | blue;
        }

        private static void RestoreTool(
            DrawModule drawModule,
            DrawModule.DrawTool tool)
        {
            drawModule.ActivateTool(tool);
            if (tool == DrawModule.DrawTool.TipEx)
            {
                drawModule.SelectBGColor(
                    DrawingToolTrigger.System);
            }
        }
    }
}
