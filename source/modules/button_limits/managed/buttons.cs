using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine.Events;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal static class ButtonLimitsBridge
    {
        private static readonly FieldInfo ReadyField = ReflectionHelper.FindField(typeof(LobbyManager), "ReadyButton", typeof(UnityEngine.UI.Button));
        private static readonly FieldInfo UnreadyField = ReflectionHelper.FindField(typeof(LobbyManager), "UnreadyButton", typeof(UnityEngine.UI.Button));
        private static readonly FieldInfo DrawingReadyField = ReflectionHelper.FindField(typeof(LobbyManager), "LobbyDrawingReadyButton", typeof(global::LobbyDrawingReadyButton));
        private static readonly FieldInfo StakeholdersField = ReflectionHelper.FindField(typeof(LobbyManager), "readyButtonStakeHolders", typeof(global::System.Collections.Generic.HashSet<global::LobbyManager.ReadyButtonStakeHolder>));
        private static readonly FieldInfo RefreshField = ReflectionHelper.FindField(typeof(LobbyList), "ResetButton", typeof(UnityEngine.UI.Button));
        private static readonly FieldInfo ActivateField = ReflectionHelper.FindField(typeof(DGButtonInactive), "AdditionalOnActivateEvents", typeof(UnityEngine.Events.UnityEvent));
        private static readonly FieldInfo DeactivateField = ReflectionHelper.FindField(typeof(DGButtonInactive), "AdditionalOnDeactivateEvents", typeof(UnityEngine.Events.UnityEvent));

        private static LobbyManager _lobby;
        private static Button _ready, _unready;
        private static LobbyDrawingReadyButton _drawingReady;
        private static bool _readyOverridden;
        private static LobbyList _list;
        private static Button _refresh;
        private static DGButtonInactive _refreshVisual;
        private static UnityEvent _activated, _deactivated;
        private static UnityAction _onActivated, _onDeactivated;
        private static bool _nativeRefreshEnabled, _writingRefresh;

        public static bool BindingsReady()
        {
            return ReadyField != null && UnreadyField != null && DrawingReadyField != null &&
                StakeholdersField != null && RefreshField != null && ActivateField != null && DeactivateField != null;
        }

        public static int Apply(bool enabled)
        {
            try
            {
                if (!enabled)
                {
                    RestoreReady();
                    RestoreRefresh();
                    return 1;
                }
                if (!BindingsReady()) return 0;
                TickReady();
                TickRefresh();
                return 1;
            }
            catch { return 0; }
        }

        private static bool ActiveLobby(LobbyManager owner)
        {
            return owner != null && owner.isActiveAndEnabled && owner.IsSyncdInLobby &&
                owner.GameSpec != null && !string.IsNullOrWhiteSpace(owner.GameSpec.RoomCode);
        }

        private static bool OwnsReady()
        {
            return ActiveLobby(_lobby) && ReferenceEquals(LobbyManager.Instance, _lobby) &&
                ReferenceEquals(ReadyField.GetValue(_lobby), _ready) &&
                ReferenceEquals(UnreadyField.GetValue(_lobby), _unready) &&
                ReferenceEquals(DrawingReadyField.GetValue(_lobby), _drawingReady);
        }

        private static void TickReady()
        {
            if (!ReferenceEquals(_lobby, null) && !OwnsReady()) RestoreReady();
            if (_lobby == null && ActiveLobby(LobbyManager.Instance))
            {
                _lobby = LobbyManager.Instance;
                _ready = ReadyField.GetValue(_lobby) as Button;
                _unready = UnreadyField.GetValue(_lobby) as Button;
                _drawingReady = DrawingReadyField.GetValue(_lobby) as LobbyDrawingReadyButton;
            }
            if (_lobby == null || _ready == null || _unready == null || _drawingReady == null) return;
            var stakeholders = StakeholdersField.GetValue(_lobby) as HashSet<LobbyManager.ReadyButtonStakeHolder>;
            if (stakeholders == null) throw new InvalidOperationException("Ready button owners unavailable");
            bool timedOnly = stakeholders.Count != 0;
            foreach (var reason in stakeholders)
                timedOnly &= reason == LobbyManager.ReadyButtonStakeHolder.Manager || reason == LobbyManager.ReadyButtonStakeHolder.GameStart;
            if (!timedOnly)
            {
                if (_readyOverridden) SetReadyVisual(stakeholders.Count == 0, false);
                _readyOverridden = false;
                return;
            }
            if (!_ready.interactable || !_unready.interactable || !_readyOverridden)
            {
                _readyOverridden = true;
                SetReadyVisual(true, true);
            }
        }

        private static void SetReadyVisual(bool enabled, bool requireCurrent)
        {
            if (_drawingReady != null)
            {
                var visual = _drawingReady.GetComponent<DGButtonInactive>();
                if (visual != null) visual.SetInteractable(enabled);
                if (requireCurrent && !OwnsReady()) return;
                _drawingReady.SetInteractable(enabled);
            }
            if (requireCurrent && !OwnsReady()) return;
            if (_ready != null) _ready.SetDGInteractable(enabled);
            if (requireCurrent && !OwnsReady()) return;
            if (_unready != null) _unready.SetDGInteractable(enabled);
        }

        private static void RestoreReady()
        {
            if (_readyOverridden)
            {
                var stakeholders = _lobby != null ? StakeholdersField.GetValue(_lobby) as HashSet<LobbyManager.ReadyButtonStakeHolder> : null;
                SetReadyVisual(stakeholders != null && stakeholders.Count == 0, false);
            }
            _readyOverridden = false;
            _lobby = null; _ready = _unready = null; _drawingReady = null;
        }

        private static bool OwnsRefresh()
        {
            return _list != null && _list.isActiveAndEnabled && ReferenceEquals(LobbyList.Instance, _list) &&
                _refresh != null && ReferenceEquals(RefreshField.GetValue(_list), _refresh) && _refreshVisual != null &&
                ReferenceEquals(ActivateField.GetValue(_refreshVisual), _activated) &&
                ReferenceEquals(DeactivateField.GetValue(_refreshVisual), _deactivated);
        }

        private static void TickRefresh()
        {
            if (!ReferenceEquals(_list, null) && !OwnsRefresh()) RestoreRefresh();
            if (_list == null && LobbyList.Instance != null && LobbyList.Instance.isActiveAndEnabled)
            {
                _list = LobbyList.Instance;
                _refresh = RefreshField.GetValue(_list) as Button;
                _refreshVisual = _refresh != null ? _refresh.GetComponent<DGButtonInactive>() : null;
                if (_refreshVisual == null) throw new InvalidOperationException("Refresh button visual unavailable");
                _activated = ActivateField.GetValue(_refreshVisual) as UnityEvent;
                _deactivated = DeactivateField.GetValue(_refreshVisual) as UnityEvent;
                if (_activated == null || _deactivated == null) throw new InvalidOperationException("Refresh button events unavailable");
                _nativeRefreshEnabled = _refresh.interactable;
                var owner = _list; var button = _refresh;
                var activated = _activated; var deactivated = _deactivated;
                _onActivated = () => {
                    if (!_writingRefresh && ReferenceEquals(_list, owner) && ReferenceEquals(_refresh, button) && ReferenceEquals(_activated, activated))
                        _nativeRefreshEnabled = true;
                };
                _onDeactivated = () => {
                    if (!_writingRefresh && ReferenceEquals(_list, owner) && ReferenceEquals(_refresh, button) && ReferenceEquals(_deactivated, deactivated))
                        _nativeRefreshEnabled = false;
                };
                _activated.AddListener(_onActivated);
                _deactivated.AddListener(_onDeactivated);
            }
            if (_refresh != null && OwnsRefresh() && !_refresh.interactable) WriteRefresh(true);
        }

        private static void WriteRefresh(bool enabled)
        {
            _writingRefresh = true;
            try { if (_refresh != null) _refresh.SetDGInteractable(enabled); }
            finally { _writingRefresh = false; }
        }

        private static void RestoreRefresh()
        {
            if (_onActivated != null || _onDeactivated != null) WriteRefresh(_nativeRefreshEnabled);
            if (_onActivated != null) _activated.RemoveListener(_onActivated);
            if (_onDeactivated != null) _deactivated.RemoveListener(_onDeactivated);
            _list = null; _refresh = null; _refreshVisual = null;
            _activated = _deactivated = null; _onActivated = _onDeactivated = null;
        }
    }
}
