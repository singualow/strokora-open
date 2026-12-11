using System;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class LevelUnlockBridge
    {
        private const int ConMaximumRank = 5;
        private static readonly FieldInfo SliderField =
            ReflectionHelper.FindField(typeof(LobbyMinTrustScore), "SlottedSlider", typeof(global::SlottedPartialSlider));
        private static readonly FieldInfo TrustAvailableField =
            ReflectionHelper.FindField(typeof(LobbyMinTrustScore), "trustAvailable", typeof(global::System.Boolean));
        private static readonly FieldInfo AvailableButtonsField =
            ReflectionHelper.FindField(typeof(SlottedPartialSlider), "AvailableButtons", typeof(global::System.Int32));

        private static LobbyMinTrustScore _owner;
        private static SlottedPartialSlider _slider;
        private static float _nextDiscoveryTime;

        public static int IsSupported()
        {
            return SliderField != null && TrustAvailableField != null &&
                AvailableButtonsField != null ? 1 : 0;
        }

        public static int Apply(bool enabled)
        {
            try
            {
                if (!enabled)
                {
                    Restore();
                    _nextDiscoveryTime = 0;
                    return 1;
                }
                if (IsSupported() == 0)
                    return 0;
                if (!ReferenceEquals(_owner, null) &&
                    (_slider == null || !CanEdit(_owner) ||
                     !ReferenceEquals(SliderField.GetValue(_owner), _slider)))
                {
                    Restore();
                }
                if (_owner == null)
                {
                    var lobby = LobbyManager.Instance;
                    if (lobby == null || !lobby.isActiveAndEnabled ||
                        !lobby.IsSyncdInLobby || !lobby.LocalUserIsHost ||
                        lobby.GameSpec == null || lobby.GameSpec.IsLobbyLocked)
                        return 1;
                    if (Time.realtimeSinceStartup < _nextDiscoveryTime)
                        return 1;
                    _nextDiscoveryTime = Time.realtimeSinceStartup + 0.5f;
                    foreach (LobbyMinTrustScore candidate in
                        UnityEngine.Object.FindObjectsByType<LobbyMinTrustScore>(FindObjectsSortMode.None))
                    {
                        if (!CanEdit(candidate))
                            continue;
                        SlottedPartialSlider slider =
                            SliderField.GetValue(candidate) as SlottedPartialSlider;
                        if (slider == null || slider.ButtonCount != ConMaximumRank)
                            continue;
                        _owner = candidate;
                        _slider = slider;
                        break;
                    }
                }
                if (_slider != null &&
                    (int)AvailableButtonsField.GetValue(_slider) != ConMaximumRank)
                {
                    _slider.SetAvailableButtons(ConMaximumRank);
                }
                return 1;
            }
            catch
            {
                return 0;
            }
        }

        private static bool CanEdit(LobbyMinTrustScore owner)
        {
            return owner != null && owner.isActiveAndEnabled &&
                owner.IsSyncdInLobby && owner.LocalUserIsHost &&
                owner.GameSpec != null && !owner.GameSpec.IsLobbyLocked &&
                (bool)TrustAvailableField.GetValue(owner);
        }

        private static void Restore()
        {
            if (_slider != null)
            {
                int limit = Math.Max(1, Math.Min(ConMaximumRank, (int)TrustManager.OwnRank));
                int selected = _slider.SelectedIdx;
                int restored = Math.Max(0, Math.Min(limit - 1, selected));
                _slider.SelectSlotByIdxWithoutNotify(restored);
                _slider.SetAvailableButtons(limit);
                if (selected != restored && CanEdit(_owner) &&
                    ReferenceEquals(SliderField.GetValue(_owner), _slider))
                {
                    _slider.SelectSlotByIdx(restored);
                }
            }
            _slider = null;
            _owner = null;
        }
    }
}
