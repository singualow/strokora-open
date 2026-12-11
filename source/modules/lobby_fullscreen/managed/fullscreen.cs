using System;
using System.Collections.Generic;
using System.Reflection;
using System.Threading;
using TMPro;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal static class LobbyFullscreenBridge
    {
        private static readonly FieldInfo DrawingUi = ReflectionHelper.FindField(
            typeof(LobbyDrawModule), "DrawingUI", typeof(GameObject));
        private static readonly FieldInfo Line = ReflectionHelper.FindField(
            typeof(DrawModule), "LineInProgress", typeof(DrawableLine));
        private static readonly MethodInfo FinishLine = ReflectionHelper.FindMethod(
            typeof(DrawModule), "FinishLine", typeof(void), new[] { typeof(bool) });
        private static readonly List<RaycastResult> Hits = new List<RaycastResult>();
        private static readonly object[] FinishArguments = { false };
        private static LobbyDrawModule _module;
        private static DrawableSurface _surface;
        private static EventSystem _eventSystem;
        private static PointerEventData _pointer;
        private static int _ownerThread;
        private static bool _committed;
        private static bool _inputAvailable;

        public static bool BindingsReady() =>
            DrawingUi != null && Line != null && FinishLine != null;

        public static int Tick(int inputAvailable)
        {
            _ownerThread = Thread.CurrentThread.ManagedThreadId;
            LobbyDrawModule candidate = LobbyDrawModule.Instance;
            if (!IsLobbyOpen(candidate))
                candidate = null;
            if (!ReferenceEquals(candidate, _module) ||
                candidate != null && !ReferenceEquals(candidate.DrawSurface, _surface))
            {
                Reset();
                _module = candidate;
                _surface = candidate == null ? null : candidate.DrawSurface;
            }
            _inputAvailable = inputAvailable != 0;
            return _module == null ? 0 : _committed ? 1 : 2;
        }

        public static int Commit()
        {
            if (!IsLobbyOpen(_module) || !ReferenceEquals(_module.DrawSurface, _surface))
                return 0;
            if (Line.GetValue(_module) != null)
                FinishLine.Invoke(_module, FinishArguments);
            if (!IsLobbyOpen(_module) || !ReferenceEquals(_module.DrawSurface, _surface))
                return 0;
            _committed = true;
            return 1;
        }

        public static void Reset()
        {
            LobbyDrawModule previous = _module;
            try
            {
                if (previous != null && Line.GetValue(previous) != null)
                    FinishLine.Invoke(previous, FinishArguments);
            }
            finally
            {
                _committed = false;
                _module = null;
                _surface = null;
                _inputAvailable = false;
                Hits.Clear();
                _pointer = null;
                _eventSystem = null;
            }
        }

        internal static bool Owns(DrawModule module) =>
            _committed && Thread.CurrentThread.ManagedThreadId == _ownerThread &&
            ReferenceEquals(module, _module) && IsLobbyOpen(_module) &&
            ReferenceEquals(module.DrawSurface, _surface);

        public static int TryGetPoint(DrawModule module, out Vector2 point)
        {
            point = default;
            module = module ?? DrawModule.DrawModuleInstance;
            if (!Owns(module))
                return -1;
            if (!DrawInput.PointerPositionScreen(out Vector2 screen))
                return 0;
            return TrySamplePoint(module, screen, Line.GetValue(module) == null, out point) ? 1 : 0;
        }

        internal static bool TrySamplePoint(
            DrawModule module, Vector2 screen, bool starting, out Vector2 point)
        {
            point = default;
            if (!Owns(module) || !_inputAvailable || !Application.isFocused ||
                EventSystem.current == null ||
                GamePause.Paused || ReconnectionUI.DisconnectPromptDisplayed ||
                InputFocusManager.AnyInputFieldSelected || module.HasSubmitted ||
                !module.Prepared || !module.CanDraw() ||
                DrawingEditCoordinator.IsBusy || DrawingEditCoordinator.IsFaulted ||
                !IsScreenPointAvailable(screen, Screen.width, Screen.height))
                return false;
            Camera camera = Camera.main;
            if (camera == null || _surface == null || !_surface.IsInitialised ||
                starting && IsUiBlocked(screen))
                return false;
            point = camera.ScreenToWorldPoint(screen);
            return DrawInput.IsValidPosition(point);
        }

        internal static bool IsScreenPointAvailable(Vector2 point, int width, int height) =>
            width > 0 && height > 0 && !float.IsNaN(point.x) && !float.IsNaN(point.y) &&
            !float.IsInfinity(point.x) && !float.IsInfinity(point.y) &&
            point.x >= 0 && point.y >= 0 && point.x < width && point.y < height;

        private static bool IsLobbyOpen(LobbyDrawModule module)
        {
            if (module == null || !module.isActiveAndEnabled || module.gameObject == null ||
                !module.gameObject.activeInHierarchy || module.DrawSurface == null ||
                module.IsPixelArt || DrawingUi == null)
                return false;
            GameObject ui = DrawingUi.GetValue(module) as GameObject;
            return ui != null && ui.activeInHierarchy &&
                ReferenceEquals(DrawModule.DrawModuleInstance, module);
        }

        private static bool IsUiBlocked(Vector2 screen)
        {
            EventSystem current = EventSystem.current;
            if (current == null)
                return true;
            if (!ReferenceEquals(current, _eventSystem))
            {
                _eventSystem = current;
                _pointer = new PointerEventData(current);
            }
            _pointer.position = screen;
            Hits.Clear();
            current.RaycastAll(_pointer, Hits);
            foreach (RaycastResult hit in Hits)
            {
                GameObject target = hit.gameObject;
                if (target == null)
                    continue;
                if (target.CompareTag("DrawingTool") || target.CompareTag("RaycastBlock"))
                    return true;
                Selectable selectable = target.GetComponentInParent<Selectable>();
                if (selectable != null && selectable.IsInteractable())
                    return true;
                TMP_InputField input = target.GetComponentInParent<TMP_InputField>();
                if (input != null && input.interactable)
                    return true;
                if (target.GetComponentInParent<ScrollRect>() != null)
                    return true;
                if (target.GetComponentInParent<DrawableSurface>() == null)
                {
                    Graphic graphic = target.GetComponentInParent<Graphic>();
                    if (graphic != null && graphic.raycastTarget)
                        return true;
                }
            }
            return false;
        }
    }
}
