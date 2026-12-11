using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class ReconnectDrawingBridge
    {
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

        private const string ConReconnectParticlePath =
            "UI/Body/TimePair/Loader/Particle System";
        private static readonly object Gate = new object();
        private static readonly List<CanvasGroupState> HiddenGroups =
            new List<CanvasGroupState>();
        private static readonly List<CanvasGroup> RetiredGroups =
            new List<CanvasGroup>();
        private static GameObject _particleDialog;
        private static Renderer _particleRenderer;
        private static Transform _particleParent;
        private static bool _particleWasEnabled;
        private static float _nextParticleLookup;
        private static readonly FieldInfo DisconnectedDialogField =
            ReflectionHelper.FindField(
                typeof(ReconnectionUI), "PlayerDisconnectedDialog", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo ClientBlockScreenField =
            ReflectionHelper.FindField(
                typeof(GamePause), "BlockScreenClient", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo HostBlockScreenField =
            ReflectionHelper.FindField(
                typeof(GamePause), "BlockScreenHost", typeof(global::UnityEngine.GameObject));
        public static bool BindingsReady() => DisconnectedDialogField != null &&
            ClientBlockScreenField != null && HostBlockScreenField != null;

        private static DrawModule _sessionModule;
        private static bool _isEnabled;
        private static bool _isSubscribed;
        private static bool _isPreHidden;
        private static string _notice = string.Empty;
        private static string _publishedNotice = string.Empty;
        private static readonly Dictionary<string, string> NoticeNames = new Dictionary<string, string>();
        private static GameObject _inactiveDialogProxy;
        private static ReconnectionUI _dialogOverrideOwner;
        private static GameObject _dialogOverrideOriginal;
        private static DrawModule _drawingUpdate;
        private static bool _restoreFailed, _retryOnRender;
        private static int _lastTickFrame;
        private static int _lastDrawingFrame;
        private static DrawModule _lastDrawingModule;
        private static bool _isActive;
        private static int _ownerThread;

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        private delegate int PauseQuery();
        private static readonly PauseQuery PauseCallback = QueryPause;
        private static int QueryPause()
        {
            try { return ShouldIgnorePause() ? 1 : 0; }
            catch (Exception) { return 0; }
        }

        public static bool ShouldIgnorePause()
        {
            if (Thread.CurrentThread.ManagedThreadId != _ownerThread || !_isEnabled || _restoreFailed || AwaitingDialogRestore) return false;
            var module = DrawModule.DrawModuleInstance;
            var ui = ReconnectionUI.Instance;
            bool drawing = !ReferenceEquals(_drawingUpdate, null);
            bool allowed = (!drawing || (_isActive && ReferenceEquals(_drawingUpdate, module) &&
                ReferenceEquals(_dialogOverrideOwner, ui))) && CanUse(module, ui);
            if (!allowed && drawing && _isActive) {
                lock (Gate) RestoreLocked();
            }
            return allowed;
        }

        private static bool AwaitingDialogRestore =>
            ReferenceEquals(_drawingUpdate, null) && !ReferenceEquals(_dialogOverrideOwner, null);

        private static bool CanContinueDrawing(DrawModule module) =>
            module != null && ReferenceEquals(module, DrawModule.DrawModuleInstance) && ShouldIgnorePause() &&
            module.Prepared && module.CanDraw() && module.SpecialMode != GameSpecialMode.PixelArt;

        internal static bool BlocksDrawingInput(DrawModule module)
        {
            if (_restoreFailed || AwaitingDialogRestore) return true;
            if (ReferenceEquals(_drawingUpdate, null) && !ReconnectionUI.DisconnectPromptDisplayed)
                return false;
            return !CanContinueDrawing(module);
        }

        public static void BeginDrawing(DrawModule module, out int action)
        {
            action = 0;
            if (Thread.CurrentThread.ManagedThreadId != _ownerThread || !_isEnabled)
                return;
            if (!ReferenceEquals(_dialogOverrideOwner, null) || !ReferenceEquals(_drawingUpdate, null)) {
                action = -1;
                return;
            }
            if (module is SyncDrawModule || !ReconnectionUI.DisconnectPromptDisplayed) return;
            lock (Gate)
            {
                if (!CanContinueDrawing(module))
                    return;
                action = -1;
                var reconnect = ReconnectionUI.Instance;
                if ((!_isActive || !ReferenceEquals(_sessionModule, module)) && !Tick())
                    return;
                if (ReferenceEquals(_lastDrawingModule, module) && _lastDrawingFrame == Time.frameCount) return;
                GameObject dialog = FieldGameObject(DisconnectedDialogField, reconnect);
                if (dialog == null || !EnsureInactiveDialogProxyLocked()) return;
                _dialogOverrideOwner = reconnect;
                _dialogOverrideOriginal = dialog;
                try
                {
                    DisconnectedDialogField.SetValue(reconnect, _inactiveDialogProxy);
                    _drawingUpdate = module;
                    _lastDrawingModule = module;
                    _lastDrawingFrame = Time.frameCount;
                    action = 1;
                }
                catch (Exception exception)
                {
                    Debug.LogError("[咕咕插件] Could not begin reconnect drawing: " + exception);
                    RestoreLocked();
                }
            }
        }

        public static void EndDrawing(bool completed)
        {
            lock (Gate)
            {
                var module = _drawingUpdate;
                _drawingUpdate = null;
                if (!RestoreDialogOverrideLocked()) return;
                if (!completed || (ReferenceEquals(module, _sessionModule) &&
                    (!_isEnabled || !ReferenceEquals(module, DrawModule.DrawModuleInstance) ||
                     !CanUse(module, ReconnectionUI.Instance))))
                    RestoreLocked();
            }
        }

        public static bool Tick()
        {
            lock (Gate)
            {
                if (AwaitingDialogRestore && !RestoreDialogOverrideLocked())
                    return false;
                if (!_isEnabled)
                {
                    RestoreLocked();
                    return false;
                }
                if (!ReferenceEquals(_drawingUpdate, null)) return ShouldIgnorePause();
                try
                {
                    DrawModule module = DrawModule.DrawModuleInstance;
                    ReconnectionUI reconnect = ReconnectionUI.Instance;
                    if (!CanUse(module, reconnect))
                    {
                        if (_isPreHidden && ReferenceEquals(_sessionModule, module) &&
                            CanUse(module, reconnect, beforeShow: true) && reconnect.Showing)
                        {
                            EnforceHiddenVisualsLocked();
                            return false;
                        }
                        RestoreLocked();
                        return false;
                    }

                    if (!ReferenceEquals(_sessionModule, module))
                    {
                        RestoreLocked();
                        _sessionModule = module;
                    }
                    if (_isActive && _lastTickFrame == Time.frameCount)
                        return true;
                    _lastTickFrame = Time.frameCount;

                    CaptureReconnectVisualsLocked(reconnect);
                    EnforceHiddenVisualsLocked();
                    UpdateNoticeLocked(RoundManager.ActiveRM.GetActiveModeState);
                    _isActive = true;
                    _isPreHidden = false;
                    return true;
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Reconnect drawing tick failed: " +
                        exception);
                    RestoreLocked();
                    return false;
                }
            }
        }

        public static void Reset()
        {
            lock (Gate)
            {
                _isEnabled = false;
                UnsubscribeLocked();
                RestoreLocked();
                _publishedNotice = string.Empty;
            }
        }

        public static IntPtr Enable()
        {
            lock (Gate)
            {
                _ownerThread = Thread.CurrentThread.ManagedThreadId;
                _isEnabled = true;
                if (!_isSubscribed)
                {
                    ReconnectionUI.OnPromptStatusChange += OnPromptStatusChange;
                    _isSubscribed = true;
                }
                return Marshal.GetFunctionPointerForDelegate(PauseCallback);
            }
        }

        private static void UnsubscribeLocked()
        {
            if (!_isSubscribed)
                return;
            ReconnectionUI.OnPromptStatusChange -= OnPromptStatusChange;
            _isSubscribed = false;
        }

        private static void OnPromptStatusChange(bool show)
        {
            lock (Gate)
            {
                _lastTickFrame = -1;
                _pauseSession = default;
                try
                {
                    DrawModule module = DrawModule.DrawModuleInstance;
                    ReconnectionUI reconnect = ReconnectionUI.Instance;
                    if (!RestoreDialogOverrideLocked()) return;
                    if (!show || !_isEnabled ||
                        !CanUse(module, reconnect, beforeShow: true))
                    {
                        RestoreLocked();
                        return;
                    }
                    if (!ReferenceEquals(_sessionModule, module))
                    {
                        RestoreLocked();
                        _sessionModule = module;
                    }
                    CaptureReconnectVisualsLocked(reconnect);
                    EnforceHiddenVisualsLocked();
                    _isPreHidden = true;
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Reconnect pre-show suppression failed: " + exception);
                    RestoreLocked();
                }
            }
        }

        public static string GetNotice()
        {
            lock (Gate)
                return _isActive ? _notice : string.Empty;
        }

        private struct PauseSession
        {
            internal IngameDrawModule Board;
            internal ReconnectionUI UI;
            internal GameObject BoardObject, Dialog;
            internal MatchSyncController Controller;
            internal HazelMatch Match;
            internal HazelPresence Local;
            internal ModeState Round;
            internal string Host, Account;
            internal bool Remote;
            internal int Frame;
        }
        private static PauseSession _pauseSession;

        private static bool CanUse(
            DrawModule module,
            ReconnectionUI reconnect,
            bool beforeShow = false)
        {
            if (!(module is IngameDrawModule ingame) || module is SyncDrawModule || module == null ||
                !ingame.IsActive || module.HasSubmitted || reconnect == null || !HazelConnectionHandler.IsConnected ||
                DGPlayer.IsDisconnected || GamePause.IsPausedDueTo(GamePause.PauseReason.User) ||
                (!beforeShow && !GamePause.IsPausedDueTo(GamePause.PauseReason.Reconnect)))
                return false;
            var match = HazelMatch.Instance;
            var local = match?.LocalPlayer;
            var controller = MatchSyncController.Instance;
            RoundManager manager = RoundManager.ActiveRM;
            ModeState state = manager != null ? manager.GetActiveModeState : null;
            if (controller == null || local == null || state == null || !state.IsWaitingForReconnect() ||
                state.IsWaitingForReconnectOfId(local.PlayfabUserId)) return false;
            string host = match.HostPlayerId, account = NetworkInit.PlayfabUser?.PlayfabTitleUserId;
            int frame = Time.frameCount;
            if (_pauseSession.Frame != frame || !ReferenceEquals(_pauseSession.Board, ingame) ||
                !ReferenceEquals(_pauseSession.UI, reconnect) || !ReferenceEquals(_pauseSession.Controller, controller) ||
                !ReferenceEquals(_pauseSession.Match, match) || !ReferenceEquals(_pauseSession.Local, local) ||
                !ReferenceEquals(_pauseSession.Round, state) || _pauseSession.Host != host || _pauseSession.Account != account)
            {
                _pauseSession = new PauseSession {
                    Board = ingame, UI = reconnect, BoardObject = module.gameObject, Controller = controller,
                    Dialog = ReferenceEquals(_dialogOverrideOwner, reconnect) ? _dialogOverrideOriginal :
                        FieldGameObject(DisconnectedDialogField, reconnect),
                    Match = match, Local = local, Round = state, Host = host, Account = account, Frame = frame,
                    Remote = !string.IsNullOrEmpty(host) && !string.IsNullOrEmpty(local.PlayfabUserId) &&
                        !string.IsNullOrEmpty(account) && host != local.PlayfabUserId && !controller.IsHost()
                };
            }
            return _pauseSession.Remote && _pauseSession.BoardObject != null && _pauseSession.BoardObject.activeInHierarchy &&
                (beforeShow || (_pauseSession.Dialog != null && _pauseSession.Dialog.activeInHierarchy));
        }

        private static void UpdateNoticeLocked(ModeState state)
        {
            var ids = state.ReconnectingIDs;
            var match = HazelMatch.Instance;
            string DisplayName(string id) => match.PresenceFromId(id)?.DisplaySafeName ?? "??";
            if (NoticeNames.Count == ids.Count) {
                bool changed = false;
                foreach (var id in ids)
                    if (!NoticeNames.TryGetValue(id, out var name) || name != DisplayName(id)) { changed = true; break; }
                if (!changed) return;
            }
            NoticeNames.Clear();
            var names = new StringBuilder();
            foreach (var id in ids) {
                if (NoticeNames.Count != 0) names.Append(", ");
                var name = DisplayName(id);
                NoticeNames.Add(id, name);
                names.Append(name);
            }
            string text = names.ToString();
            _notice = string.IsNullOrWhiteSpace(text) ? "玩家掉线" : "玩家" + text + "掉线";
        }

        public static string PollNotice()
        {
            string text = Tick() ? GetNotice() : string.Empty;
            if (_publishedNotice == text) return null;
            _publishedNotice = text;
            return text;
        }

        private static void CaptureReconnectVisualsLocked(
            ReconnectionUI reconnect)
        {
            GameObject dialog = FieldGameObject(DisconnectedDialogField, reconnect);
            CaptureCanvasGroupLocked(dialog);
            CaptureReconnectParticleRendererLocked(dialog);
            GamePause pause = GamePause.Instance;
            CaptureCanvasGroupLocked(FieldGameObject(
                ClientBlockScreenField, pause));
            CaptureCanvasGroupLocked(FieldGameObject(
                HostBlockScreenField, pause));
        }

        private static void CaptureReconnectParticleRendererLocked(GameObject dialog)
        {
            if (dialog == null) { RestoreParticleLocked(); return; }
            if (ReferenceEquals(dialog, _particleDialog)) {
                if (_particleRenderer != null && _particleRenderer.transform.parent == _particleParent &&
                    _particleRenderer.transform.IsChildOf(dialog.transform)) return;
                if (ReferenceEquals(_particleRenderer, null) && Time.unscaledTime < _nextParticleLookup) return;
            }
            RestoreParticleLocked();
            _particleDialog = dialog;
            Transform particle = dialog.transform.Find(ConReconnectParticlePath);
            Renderer renderer = particle != null ? particle.GetComponent<Renderer>() : null;
            if (renderer == null || renderer.GetType().FullName != "UnityEngine.ParticleSystemRenderer") {
                _nextParticleLookup = Time.unscaledTime + 0.5f;
                return;
            }
            _particleRenderer = renderer;
            _particleParent = particle.parent;
            _particleWasEnabled = renderer.enabled;
        }

        private static void RestoreParticleLocked()
        {
            try { if (_particleRenderer != null) _particleRenderer.enabled = _particleWasEnabled; }
            catch (Exception e) { Debug.LogError("[咕咕插件] Could not restore reconnect particles: " + e); }
            _particleRenderer = null;
            _particleParent = null;
            _particleDialog = null;
            _nextParticleLookup = 0f;
        }

        private static GameObject FieldGameObject(
            FieldInfo field,
            object owner)
        {
            return field != null && owner != null
                ? field.GetValue(owner) as GameObject
                : null;
        }

        private static void CaptureCanvasGroupLocked(GameObject target)
        {
            if (target == null ||
                !target.scene.IsValid() ||
                !target.scene.isLoaded)
            {
                return;
            }

            for (int index = HiddenGroups.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState existing = HiddenGroups[index];
                if (existing == null ||
                    existing.Target == null ||
                    existing.Group == null)
                {
                    HiddenGroups.RemoveAt(index);
                    continue;
                }
                if (ReferenceEquals(existing.Target, target))
                    return;
            }

            RetiredGroups.RemoveAll(retired => retired == null);
            CanvasGroup group = target.GetComponent<CanvasGroup>();
            if (group != null && RetiredGroups.Contains(group))
                group = null;
            bool wasCreated = group == null;
            if (wasCreated)
                group = target.AddComponent<CanvasGroup>();
            if (group == null)
                return;

            HiddenGroups.Add(new CanvasGroupState
            {
                Target = target,
                Group = group,
                WasCreated = wasCreated,
                WasAlpha = group.alpha,
                WasInteractable = group.interactable,
                WasBlocksRaycasts = group.blocksRaycasts,
                WasIgnoreParentGroups = group.ignoreParentGroups
            });
        }

        private static void EnforceHiddenVisualsLocked()
        {
            for (int index = HiddenGroups.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState state = HiddenGroups[index];
                if (state == null ||
                    state.Target == null ||
                    state.Group == null)
                {
                    HiddenGroups.RemoveAt(index);
                    continue;
                }
                if (state.Group.alpha != 0.0f) state.Group.alpha = 0.0f;
                if (state.Group.interactable) state.Group.interactable = false;
                if (state.Group.blocksRaycasts) state.Group.blocksRaycasts = false;
            }
            if (_particleRenderer != null && _particleRenderer.enabled) _particleRenderer.enabled = false;
        }

        private static bool EnsureInactiveDialogProxyLocked()
        {
            if (_inactiveDialogProxy == null)
            {
                _inactiveDialogProxy = new GameObject(
                    "咕咕插件 Reconnect Drawing Proxy");
                _inactiveDialogProxy.hideFlags = HideFlags.HideAndDontSave;
                _inactiveDialogProxy.SetActive(false);
            }
            if (_inactiveDialogProxy.activeSelf) _inactiveDialogProxy.SetActive(false);
            return !_inactiveDialogProxy.activeInHierarchy;
        }

        private static bool RestoreDialogOverrideLocked()
        {
            if (ReferenceEquals(_dialogOverrideOwner, null))
                return true;

            try
            {
                if (_dialogOverrideOwner != null &&
                    ReferenceEquals(
                        FieldGameObject(
                            DisconnectedDialogField,
                            _dialogOverrideOwner),
                        _inactiveDialogProxy))
                {
                    DisconnectedDialogField.SetValue(
                        _dialogOverrideOwner,
                        _dialogOverrideOriginal);
                }
                _dialogOverrideOwner = null;
                _dialogOverrideOriginal = null;
                _restoreFailed = false;
                if (_retryOnRender) {
                    Canvas.willRenderCanvases -= RetryDisabledRestore;
                    _retryOnRender = false;
                }
                return true;
            }
            catch (Exception exception)
            {
                try { if (_inactiveDialogProxy != null && !_inactiveDialogProxy.activeSelf) _inactiveDialogProxy.SetActive(true); }
                catch (Exception e) { if (!_restoreFailed) Debug.LogError("[咕咕插件] Could not block the pending reconnect proxy: " + e); }
                if (!_restoreFailed) Debug.LogError("[咕咕插件] Could not restore reconnect dialog field: " + exception);
                _restoreFailed = true;
                if (!_isEnabled && !_retryOnRender) {
                    Canvas.willRenderCanvases += RetryDisabledRestore;
                    _retryOnRender = true;
                }
                return false;
            }
        }

        private static void RetryDisabledRestore()
        {
            if (Thread.CurrentThread.ManagedThreadId != _ownerThread) return;
            lock (Gate) {
                if (AwaitingDialogRestore && RestoreDialogOverrideLocked() && !_isEnabled)
                    RestoreLocked();
            }
        }

        private static void RestoreLocked()
        {
            bool dialogRestored = RestoreDialogOverrideLocked();
            RestoreParticleLocked();
            for (int index = HiddenGroups.Count - 1;
                 index >= 0;
                 --index)
            {
                CanvasGroupState state = HiddenGroups[index];
                if (state == null || state.Group == null)
                    continue;
                try
                {
                    state.Group.alpha = state.WasAlpha;
                    state.Group.interactable = state.WasInteractable;
                    state.Group.blocksRaycasts = state.WasBlocksRaycasts;
                    state.Group.ignoreParentGroups =
                        state.WasIgnoreParentGroups;
                    if (state.WasCreated)
                    {
                        RetiredGroups.Add(state.Group);
                        UnityEngine.Object.Destroy(state.Group);
                    }
                }
                catch (Exception exception)
                {
                    Debug.LogError(
                        "[咕咕插件] Could not restore reconnect UI: " +
                        exception);
                }
            }

            HiddenGroups.Clear();
            _isPreHidden = false;
            _sessionModule = null;
            _lastDrawingModule = null;
            _notice = string.Empty;
            NoticeNames.Clear();
            _pauseSession = default;
            if (dialogRestored && _inactiveDialogProxy != null)
            {
                UnityEngine.Object.Destroy(_inactiveDialogProxy);
                _inactiveDialogProxy = null;
            }
            _isActive = false;
        }
    }
}
