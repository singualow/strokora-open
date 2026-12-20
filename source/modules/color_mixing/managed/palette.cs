using System;
using System.Reflection;
using UnityEngine;
using UnityEngine.InputSystem;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal static class QuickPaletteBridge
    {
        private static readonly FieldInfo DrawingToolHubField =
            ReflectionHelper.FindField(typeof(DrawModule), "DrawingToolHub", typeof(global::DrawingToolHub));
        private static readonly FieldInfo RgbSelectorButtonField =
            ReflectionHelper.FindField(
                typeof(DrawingToolHub), "RGBSelectorButton", typeof(global::UnityEngine.UI.Button));

        private static DrawModule _ownedModule;
        private static ToggleClick _ownedToggle;
        private static RectTransform _ownedPopup;
        private static Vector3 _originalAnchoredPosition;
        private static bool _ownsPopupPosition;

        public static int IsSupported()
        {
            return DrawingToolHubField != null &&
                   RgbSelectorButtonField != null ? 1 : 0;
        }

        public static int Tick(
            DrawModule requestedModule,
            int shouldToggle)
        {
            try
            {
                DrawModule module = ResolveActiveModule(requestedModule);
                ReconcileOwnedPopup(module);
                if (!TryResolvePalette(
                        module,
                        out ToggleClick toggle,
                        out RectTransform popup))
                {
                    if (module == null)
                        RestoreOwnedPopup(true);
                    return 0;
                }

                if (shouldToggle == 0)
                    return 1;

                if (toggle.Toggled || popup.gameObject.activeSelf)
                {
                    toggle.Toggle();
                    if (!toggle.Toggled)
                        RestoreOwnedPopup(false);
                    return 1;
                }

                Vector3 originalPosition = popup.anchoredPosition3D;
                toggle.Toggle();
                if (!toggle.Toggled || !popup.gameObject.activeSelf)
                    return 0;

                _ownedModule = module;
                _ownedToggle = toggle;
                _ownedPopup = popup;
                _originalAnchoredPosition = originalPosition;
                _ownsPopupPosition = true;
                PositionPopupAtPointer(popup);
                return 1;
            }
            catch
            {
                RestoreOwnedPopup(true);
                return 0;
            }
        }

        public static void Reset()
        {
            RestoreOwnedPopup(true);
        }

        private static DrawModule ResolveActiveModule(DrawModule requested)
        {
            if (IsActiveModule(requested))
                return requested;
            LobbyDrawModule lobby = LobbyDrawModule.Instance;
            if (IsActiveModule(lobby))
                return lobby;
            DrawModule singleton = DrawModule.DrawModuleInstance;
            return IsActiveModule(singleton) ? singleton : null;
        }

        private static bool IsActiveModule(DrawModule module)
        {
            return module != null &&
                   module.gameObject != null &&
                   module.gameObject.activeInHierarchy &&
                   module.DrawSurface != null &&
                   !module.HasSubmitted;
        }

        internal static bool TryResolvePalette(
            DrawModule module,
            out ToggleClick toggle,
            out RectTransform popup)
        {
            toggle = null;
            popup = null;
            if (module == null)
                return false;

            DrawingToolHub hub = DrawingToolHubField.GetValue(module)
                as DrawingToolHub;
            Button button = hub == null
                ? null
                : RgbSelectorButtonField.GetValue(hub) as Button;
            if (button == null ||
                button.gameObject == null ||
                !button.gameObject.activeInHierarchy ||
                !button.interactable)
            {
                return false;
            }

            toggle = button.GetComponent<ToggleClick>();
            Transform child = button.transform.Find("Box");
            popup = child as RectTransform;
            return toggle != null && popup != null;
        }

        private static void ReconcileOwnedPopup(DrawModule module)
        {
            if (!_ownsPopupPosition)
                return;
            if (!ReferenceEquals(module, _ownedModule))
            {
                RestoreOwnedPopup(true);
                return;
            }
            if (_ownedToggle == null ||
                _ownedPopup == null ||
                !_ownedToggle.Toggled ||
                !_ownedPopup.gameObject.activeSelf)
            {
                RestoreOwnedPopup(false);
            }
        }

        private static void RestoreOwnedPopup(bool close)
        {
            try
            {
                if (close && _ownedToggle != null &&
                    _ownedToggle.Toggled)
                {
                    _ownedToggle.UnToggle();
                }
                if (_ownsPopupPosition && _ownedPopup != null)
                    _ownedPopup.anchoredPosition3D =
                        _originalAnchoredPosition;
            }
            catch
            {
            }
            finally
            {
                _ownedModule = null;
                _ownedToggle = null;
                _ownedPopup = null;
                _originalAnchoredPosition = Vector3.zero;
                _ownsPopupPosition = false;
            }
        }

        private static void PositionPopupAtPointer(RectTransform popup)
        {
            Canvas.ForceUpdateCanvases();
            Camera camera = EventCamera(popup);
            Vector3 center = popup.TransformPoint(popup.rect.center);
            if (RectTransformUtility.ScreenPointToWorldPointInRectangle(
                    popup,
                    CurrentPointerPosition(),
                    camera,
                    out Vector3 worldPoint))
            {
                popup.position = QuickPalettePositionPolicy.CenterOnPointer(
                    popup.position, center, worldPoint);
            }
        }

        private static Vector2 CurrentPointerPosition()
        {
            UnityEngine.InputSystem.Pointer pointer =
                UnityEngine.InputSystem.Pointer.current;
            if (pointer != null && pointer.position != null)
                return pointer.position.ReadValue();
            Mouse mouse = Mouse.current;
            return mouse != null && mouse.position != null
                ? mouse.position.ReadValue()
                : new Vector2(Screen.width * 0.5f, Screen.height * 0.5f);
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
            return canvas.worldCamera == null
                ? Camera.main
                : canvas.worldCamera;
        }
    }

    internal static class QuickPalettePositionPolicy
    {
        internal static Vector3 CenterOnPointer(
            Vector3 popupPosition,
            Vector3 popupCenter,
            Vector3 pointerPosition)
        {
            return popupPosition + (pointerPosition - popupCenter);
        }
    }
}
