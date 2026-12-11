using System;
using System.Collections.Generic;
using System.Reflection;
using TMPro;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace Strokora.GameBridge
{
    internal static partial class PrivacyBridge
    {
        private const string ConHiddenName = "***";
        private const int ConTextBatchSize = 24;

        private static readonly FieldInfo PlayerListNameField =
            ReflectionHelper.FindField(typeof(PlayerListCharacterCard), "PlayerName", typeof(TMPro.TMP_Text));
        private static readonly FieldInfo PlayerAvatarNickField =
            ReflectionHelper.FindField(typeof(PlayerAvatarHead), "Nick", typeof(TMPro.TextMeshProUGUI));
        private static readonly FieldInfo ChatLineTextField =
            ReflectionHelper.FindField(typeof(ChatLine), "TextObject", typeof(TMPro.TMP_Text));

        private sealed class PrivacyTextPreprocessor : ITextPreprocessor
        {
            private readonly ITextPreprocessor _previous;

            public PrivacyTextPreprocessor(ITextPreprocessor previous)
            {
                this._previous = previous;
            }

            public ITextPreprocessor Previous
            {
                get { return _previous; }
            }

            public string PreprocessText(string text)
            {
                string processed = text;
                if (_previous != null)
                {
                    try
                    {
                        processed = _previous.PreprocessText(text);
                    }
                    catch (Exception exception)
                    {
                        Debug.LogError(
                            "[咕咕插件] Existing TMP text preprocessor failed: " +
                            exception);
                    }
                }

                return MaskLocalPlayerName(processed);
            }
        }

        private static bool _isHideGameName;
        private static bool _isSubscriptionsInstalled;
        private static bool _isRestorePending;
        private static string _localPlayerName = string.Empty;
        private static readonly List<WeakReference<TMP_Text>>
            WrappedTexts = new List<WeakReference<TMP_Text>>();
        private static readonly DeferredWeakQueue<TMP_Text>
            DeferredRefreshTexts = new DeferredWeakQueue<TMP_Text>();

        public static int IsSupported()
        {
            return PlayerListNameField != null &&
                   PlayerAvatarNickField != null &&
                   ChatLineTextField != null
                ? 1
                : 0;
        }

        public static int ApplyNameSetting(int hidePlayerName)
        {
            try
            {
                EnsureSubscriptions();

                bool isGameNameHidden = hidePlayerName != 0;
                bool hasVisibilityChanged =
                    _isHideGameName != isGameNameHidden;
                _isHideGameName = isGameNameHidden;

                bool hasNameChanged = UpdateLocalPlayerName();
                if (!_isHideGameName)
                {
                    DeferredRefreshTexts.Clear();
                    BeginRestorePreprocessors();
                }
                else if (hasVisibilityChanged || hasNameChanged)
                {
                    _isRestorePending = false;
                    RefreshKnownPlayerNameTexts();
                    RefreshWrappedTexts();
                }
                return 1;
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not apply the hide-name setting: " +
                    exception);
                return 0;
            }
        }

        public static void Tick()
        {
            EnsureSubscriptions();

            if (!_isHideGameName && _isRestorePending)
                RestorePreprocessorsBatch(ConTextBatchSize);

            if (!_isHideGameName)
                return;

            ProcessDeferredRefreshBatch(ConTextBatchSize);
        }

        public static void PreparePlayerName(
            object owner,
            string playerName,
            int isSelf)
        {
            try
            {
                if (!_isHideGameName || owner == null)
                    return;

                bool hasNameChanged = false;
                if (isSelf != 0 && !string.IsNullOrEmpty(playerName))
                {
                    hasNameChanged = !string.Equals(
                        _localPlayerName,
                        playerName,
                        StringComparison.Ordinal);
                    _localPlayerName = playerName;
                }
                else if (string.IsNullOrEmpty(_localPlayerName))
                {
                    hasNameChanged = UpdateLocalPlayerName();
                }

                if (hasNameChanged)
                    RefreshWrappedTexts();

                if (isSelf == 0 && !ShouldMaskText(playerName))
                    return;

                AttachPreprocessor(GetKnownPlayerNameText(owner));
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not prepare a player-name control: " +
                    exception);
            }
        }

        public static void ResetPresentation()
        {
            _isHideGameName = false;
            _localPlayerName = string.Empty;
            DeferredRefreshTexts.Clear();
            _isRestorePending = false;
            RestorePreprocessors();

            if (_isSubscriptionsInstalled)
            {
                SceneManager.sceneLoaded -= OnSceneLoaded;
                TMPro_EventManager.TEXT_CHANGED_EVENT.Remove(
                    OnTextChanged);
                _isSubscriptionsInstalled = false;
            }
        }

        private static void EnsureSubscriptions()
        {
            if (_isSubscriptionsInstalled)
                return;

            SceneManager.sceneLoaded += OnSceneLoaded;
            TMPro_EventManager.TEXT_CHANGED_EVENT.Add(OnTextChanged);
            _isSubscriptionsInstalled = true;
        }

        private static void OnSceneLoaded(
            Scene scene,
            LoadSceneMode mode)
        {
            if (_isHideGameName)
                RefreshKnownPlayerNameTexts();
        }

        private static void OnTextChanged(UnityEngine.Object changed)
        {
            if (!_isHideGameName)
                return;

            TMP_Text text = changed as TMP_Text;
            if (text != null &&
                ShouldMaskText(text.text) &&
                AttachPreprocessor(text))
            {
                DeferredRefreshTexts.EnqueueUnique(text);
            }
        }

        private static bool UpdateLocalPlayerName()
        {
            string current = string.Empty;
            try
            {
                if (NetworkInit.PlayfabUser != null &&
                    NetworkInit.PlayfabUser.PlayfabUserNameAvailable)
                {
                    current =
                        NetworkInit.PlayfabUser.PlayfabUserName;
                }
                else if (NetworkInit.LocalPlatformData != null)
                {
                    current =
                        NetworkInit.LocalPlatformData.Username;
                }
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not read the local player name: " +
                    exception);
            }

            current = current ?? string.Empty;
            if (string.Equals(
                    _localPlayerName,
                    current,
                    StringComparison.Ordinal))
            {
                return false;
            }

            _localPlayerName = current;
            return true;
        }

        private static string MaskLocalPlayerName(string text)
        {
            if (!_isHideGameName ||
                string.IsNullOrEmpty(text) ||
                string.IsNullOrEmpty(_localPlayerName))
            {
                return text;
            }

            return text.Replace(_localPlayerName, ConHiddenName);
        }

        private static bool ShouldMaskText(string text)
        {
            return _isHideGameName &&
                   !string.IsNullOrEmpty(text) &&
                   !string.IsNullOrEmpty(_localPlayerName) &&
                   text.IndexOf(
                       _localPlayerName,
                       StringComparison.Ordinal) >= 0;
        }

        private static TMP_Text GetKnownPlayerNameText(object owner)
        {
            LobbyPlayerInfo_OnlyVisuals lobby =
                owner as LobbyPlayerInfo_OnlyVisuals;
            if (lobby != null)
                return lobby.NameLabel;

            PlayerListCharacterCard card =
                owner as PlayerListCharacterCard;
            if (card != null && PlayerListNameField != null)
            {
                return PlayerListNameField.GetValue(card) as TMP_Text;
            }

            PlayerAvatarHead avatarHead = owner as PlayerAvatarHead;
            if (avatarHead != null && PlayerAvatarNickField != null)
            {
                return PlayerAvatarNickField.GetValue(avatarHead)
                    as TMP_Text;
            }

            ChatLine chatLine = owner as ChatLine;
            if (chatLine != null && ChatLineTextField != null)
            {
                return ChatLineTextField.GetValue(chatLine) as TMP_Text;
            }

            return null;
        }

        private static void RefreshKnownPlayerNameTexts()
        {
            try
            {
                LobbyPlayerInfo_Abstract[] lobbyPlayers =
                    Resources.FindObjectsOfTypeAll<
                        LobbyPlayerInfo_Abstract>();
                foreach (LobbyPlayerInfo_Abstract lobby in lobbyPlayers)
                {
                    if (lobby != null && lobby.IsSelf)
                        AttachAndRefresh(lobby.NameLabel);
                }

                PlayerListCharacterCard[] cards =
                    Resources.FindObjectsOfTypeAll<
                        PlayerListCharacterCard>();
                foreach (PlayerListCharacterCard card in cards)
                {
                    if (card != null && card.IsSelf)
                    {
                        AttachAndRefresh(
                            GetKnownPlayerNameText(card));
                    }
                }

                PlayerAvatarHead[] avatarHeads =
                    Resources.FindObjectsOfTypeAll<PlayerAvatarHead>();
                foreach (PlayerAvatarHead avatarHead in avatarHeads)
                {
                    TMP_Text text =
                        GetKnownPlayerNameText(avatarHead);
                    if (text != null && ShouldMaskText(text.text))
                        AttachAndRefresh(text);
                }

                ChatLine[] chatLines =
                    Resources.FindObjectsOfTypeAll<ChatLine>();
                foreach (ChatLine chatLine in chatLines)
                {
                    if (chatLine != null)
                    {
                        AttachAndRefresh(
                            GetKnownPlayerNameText(chatLine));
                    }
                }
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not refresh known player-name " +
                    "controls: " + exception);
            }
        }

        private static void ProcessDeferredRefreshBatch(int budget)
        {
            DeferredRefreshTexts.Drain(
                budget,
                delegate(TMP_Text text)
                {
                    if (!_isHideGameName ||
                        text == null ||
                        !(text.textPreprocessor is
                            PrivacyTextPreprocessor))
                    {
                        return;
                    }

                    MarkDirty(text);
                });
        }

        private static bool AttachPreprocessor(TMP_Text text)
        {
            if (text == null)
                return false;

            if (text.textPreprocessor is PrivacyTextPreprocessor)
                return false;

            if (text.GetComponentInParent<TMP_InputField>() != null)
                return false;

            text.textPreprocessor =
                new PrivacyTextPreprocessor(
                    text.textPreprocessor);
            TrackWrappedText(text);
            return true;
        }

        private static void AttachAndRefresh(TMP_Text text)
        {
            if (text == null)
                return;

            AttachPreprocessor(text);
            if (text.textPreprocessor is PrivacyTextPreprocessor &&
                IsTextActive(text))
            {
                MarkDirty(text);
            }
        }

        private static void TrackWrappedText(TMP_Text text)
        {
            for (int index = WrappedTexts.Count - 1;
                 index >= 0;
                 --index)
            {
                TMP_Text tracked;
                if (!WrappedTexts[index].TryGetTarget(out tracked) ||
                    tracked == null)
                {
                    WrappedTexts.RemoveAt(index);
                    continue;
                }

                if (ReferenceEquals(tracked, text))
                    return;
            }

            WrappedTexts.Add(new WeakReference<TMP_Text>(text));
        }

        private static void RefreshWrappedTexts()
        {
            for (int index = WrappedTexts.Count - 1;
                 index >= 0;
                 --index)
            {
                TMP_Text text;
                if (!WrappedTexts[index].TryGetTarget(out text) ||
                    text == null)
                {
                    WrappedTexts.RemoveAt(index);
                    continue;
                }

                if (IsTextActive(text))
                    MarkDirty(text);
            }
        }

        private static void BeginRestorePreprocessors()
        {
            _isRestorePending = WrappedTexts.Count != 0;
        }

        private static void RestorePreprocessorsBatch(int budget)
        {
            if (!_isRestorePending || budget <= 0)
                return;

            int restored = RestoreMatchingBatch(
                budget,
                shouldRequireActive: true);
            if (restored < budget)
            {
                RestoreMatchingBatch(
                    budget - restored,
                    shouldRequireActive: false);
            }

            _isRestorePending = WrappedTexts.Count != 0;
        }

        private static int RestoreMatchingBatch(
            int budget,
            bool shouldRequireActive)
        {
            int restored = 0;
            for (int index = WrappedTexts.Count - 1;
                 index >= 0 && restored < budget;
                 --index)
            {
                TMP_Text text;
                if (!WrappedTexts[index].TryGetTarget(out text) ||
                    text == null)
                {
                    WrappedTexts.RemoveAt(index);
                    continue;
                }

                bool isActive = IsTextActive(text);
                if (shouldRequireActive && !isActive)
                    continue;

                WrappedTexts.RemoveAt(index);
                RestorePreprocessor(text, shouldRefresh: isActive);
                ++restored;
            }

            return restored;
        }

        private static void RestorePreprocessors()
        {
            for (int index = WrappedTexts.Count - 1;
                 index >= 0;
                 --index)
            {
                TMP_Text text;
                if (WrappedTexts[index].TryGetTarget(out text) &&
                    text != null)
                {
                    RestorePreprocessor(
                        text,
                        shouldRefresh: IsTextActive(text));
                }
            }

            WrappedTexts.Clear();
            _isRestorePending = false;
        }

        private static void RestorePreprocessor(
            TMP_Text text,
            bool shouldRefresh)
        {
            try
            {
                PrivacyTextPreprocessor wrapper =
                    text.textPreprocessor as PrivacyTextPreprocessor;
                if (wrapper == null)
                {
                    return;
                }

                ITextPreprocessor previous = wrapper.Previous;
                while (previous is PrivacyTextPreprocessor)
                {
                    previous =
                        ((PrivacyTextPreprocessor)previous).Previous;
                }

                text.textPreprocessor = previous;
                if (shouldRefresh)
                    MarkDirty(text);
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not restore a TMP text preprocessor: " +
                    exception);
            }
        }

        private static bool IsTextActive(TMP_Text text)
        {
            if (text == null)
                return false;

            try
            {
                return text.isActiveAndEnabled;
            }
            catch (MissingReferenceException)
            {
                return false;
            }
        }

        private static void MarkDirty(TMP_Text text)
        {
            try
            {
                text.havePropertiesChanged = false;
                text.havePropertiesChanged = true;
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not refresh a TMP text component: " +
                    exception);
            }
        }
    }

    internal sealed class DeferredWeakQueue<TTarget> where TTarget : class
    {
        private readonly List<WeakReference<TTarget>> _pending =
            new List<WeakReference<TTarget>>();

        internal int Count
        {
            get { return _pending.Count; }
        }

        internal void EnqueueUnique(TTarget target)
        {
            if (target == null)
                return;

            for (int index = _pending.Count - 1; index >= 0; --index)
            {
                TTarget existing;
                if (!_pending[index].TryGetTarget(out existing) ||
                    existing == null)
                {
                    _pending.RemoveAt(index);
                    continue;
                }

                if (ReferenceEquals(existing, target))
                    return;
            }

            _pending.Add(new WeakReference<TTarget>(target));
        }

        internal int Drain(int budget, Action<TTarget> action)
        {
            if (budget <= 0)
                return 0;
            if (action == null)
                throw new ArgumentNullException(nameof(action));

            int visited = 0;
            int invoked = 0;
            while (_pending.Count != 0 && visited < budget)
            {
                int index = _pending.Count - 1;
                WeakReference<TTarget> reference = _pending[index];
                _pending.RemoveAt(index);
                ++visited;

                TTarget target;
                if (!reference.TryGetTarget(out target) || target == null)
                    continue;

                action(target);
                ++invoked;
            }

            return invoked;
        }

        internal void Clear()
        {
            _pending.Clear();
        }
    }

}
