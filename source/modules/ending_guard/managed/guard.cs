using System;
using System.Collections.Generic;
using System.Reflection;
using System.Threading;
using TMPro;
using UnityEngine;
using UnityEngine.UI;
using UnityEngine.UI.Extensions;

namespace Strokora.GameBridge
{
    internal static class EndingGuardBridge
    {
        internal const string ConNotice = "咕咕插件已自动消除卡顿";
        private static readonly FieldInfo EndingManagerField = ReflectionHelper.FindField(typeof(EndingManager), "AccoladeManager", typeof(EndingAccoladeManager_Abstract));
        private static readonly FieldInfo CardPrefab = ReflectionHelper.FindField(typeof(EndingAccoladeManager), "BusinessCardPrefab", typeof(EndingBusinessCard));
        private static readonly FieldInfo Container = ReflectionHelper.FindField(typeof(EndingAccoladeManager), "ContentContainer", typeof(RectTransform));
        private static readonly FieldInfo Auto = ReflectionHelper.FindField(typeof(EndingAccoladeManager), "ContentAutoScroller", typeof(UI_ScrollRectAutoScroller));
        private static readonly FieldInfo Background = ReflectionHelper.FindField(typeof(EndingAccoladeManager), "BGAutoScroller", typeof(UI_EndlessAutoScrollTiled));
        private static readonly FieldInfo Infinite = ReflectionHelper.FindField(typeof(EndingAccoladeManager), "InfiniteScroller", typeof(UI_InfiniteScrollWithSpacing));
        private static readonly FieldInfo AutoActive = ReflectionHelper.FindField(typeof(UI_ScrollRectAutoScroller), "ScrollActive", typeof(bool));
        private static readonly FieldInfo InfiniteByUser = ReflectionHelper.FindField(typeof(UI_InfiniteScrollWithSpacing), "InitByUser", typeof(bool));
        private static readonly FieldInfo Avatar = ReflectionHelper.FindField(typeof(EndingBusinessCard), "CharPlacer", typeof(CharacterPlacer));
        private static readonly FieldInfo Nick = ReflectionHelper.FindField(typeof(EndingBusinessCard), "PlayerNickTMP", typeof(TMP_Text));
        private static readonly FieldInfo Description = ReflectionHelper.FindField(typeof(EndingBusinessCard), "PlayerAddtlText", typeof(TMP_Text));
        private static readonly HashSet<EndingGuardView> Views = new HashSet<EndingGuardView>();
        private static bool _enabled;
        private static int _thread;

        public static bool BindingsReady() => EndingManagerField != null && CardPrefab != null && Container != null &&
            Auto != null && Background != null && Infinite != null && AutoActive != null && InfiniteByUser != null &&
            Avatar != null && Nick != null && Description != null;

        private static void CheckThread()
        {
            int current = Thread.CurrentThread.ManagedThreadId;
            if (_thread == 0) _thread = current;
            if (_thread != current) throw new InvalidOperationException("颁奖展示只能在游戏主线程处理");
        }

        public static int Configure(int enabled)
        {
            CheckThread();
            _enabled = enabled != 0;
            return 1;
        }

        private static bool Owns(EndingAccoladeManager manager)
        {
            var round = RoundManager.ActiveRM;
            if (manager == null || round == null || round.EndingManager == null ||
                !round.EndingManager.gameObject.activeInHierarchy || !ReferenceEquals(EndingManagerField.GetValue(round.EndingManager), manager))
                return false;
            return round is ChainRoundManager chain && ReferenceEquals(chain, ChainRoundManager.Instance) &&
                       chain.SyncedState?.RoundPhase == ChainModeRoundPhase.MatchEnding ||
                   round is ComicRoundManager comic && ReferenceEquals(comic, ComicRoundManager.Instance) &&
                       comic.SyncedState?.RoundPhase == ComicModeRoundPhase.MatchEnding;
        }

        public static int Setup(EndingAccoladeManager manager)
        {
            CheckThread();
            if (!_enabled || !Owns(manager)) return 0;
            foreach (var existing in Views)
                if (ReferenceEquals(existing.Owner, manager)) return 1;
            var parent = Container.GetValue(manager) as RectTransform;
            var prefab = CardPrefab.GetValue(manager) as EndingBusinessCard;
            var auto = Auto.GetValue(manager) as UI_ScrollRectAutoScroller;
            var background = Background.GetValue(manager) as UI_EndlessAutoScrollTiled;
            var infinite = Infinite.GetValue(manager) as UI_InfiniteScrollWithSpacing;
            var scroll = auto != null ? auto.GetComponent<ScrollRect>() : null;
            var occlusion = scroll != null ? scroll.GetComponent<UI_ScrollRectOcclusion>() : null;
            if (parent == null || prefab == null || auto == null || background == null || infinite == null ||
                scroll == null || occlusion == null || scroll.content != parent || parent.childCount != 0)
                throw new InvalidOperationException("颁奖展示实例或左侧容器已变化，未生成画作卡片");

            var view = manager.gameObject.AddComponent<EndingGuardView>();
            view.Owner = manager;
            view.Released = () => Views.Remove(view);
            Views.Add(view);
            try
            {
                view.Capture(parent, auto, background, infinite, occlusion, scroll,
                    () => (bool)AutoActive.GetValue(auto), value => AutoActive.SetValue(auto, value),
                    () => (bool)InfiniteByUser.GetValue(infinite), value => InfiniteByUser.SetValue(infinite, value));
                view.Sprite = EndingGuardIcon.Create(out view.Texture);
                view.Stage = new GameObject("咕咕插件 Ending Preparation", typeof(RectTransform));
                view.Stage.SetActive(false);
                view.Stage.transform.SetParent(parent, false);
                var card = UnityEngine.Object.Instantiate(prefab, view.Stage.transform);
                view.Card = card;
                var avatar = Avatar.GetValue(card) as CharacterPlacer;
                var nick = Nick.GetValue(card) as TMP_Text;
                var description = Description.GetValue(card) as TMP_Text;
                if (avatar == null || nick == null || description == null || avatar.gameObject == card.gameObject)
                    throw new InvalidOperationException("颁奖提示纸片字段不可用");
                var avatarRect = avatar.transform as RectTransform;
                if (avatarRect == null) throw new InvalidOperationException("颁奖头像布局不可用");
                avatar.gameObject.SetActive(false);
                var iconObject = new GameObject("咕咕插件 Icon", typeof(RectTransform), typeof(CanvasRenderer), typeof(Image));
                var iconRect = (RectTransform)iconObject.transform;
                iconRect.SetParent(avatarRect.parent, false);
                iconRect.anchorMin = avatarRect.anchorMin;
                iconRect.anchorMax = avatarRect.anchorMax;
                iconRect.pivot = avatarRect.pivot;
                iconRect.sizeDelta = avatarRect.sizeDelta;
                iconRect.anchoredPosition = avatarRect.anchoredPosition;
                iconRect.localScale = avatarRect.localScale;
                iconRect.localRotation = avatarRect.localRotation;
                var image = iconObject.GetComponent<Image>();
                image.sprite = view.Sprite;
                image.preserveAspect = true;
                image.raycastTarget = false;
                nick.text = ConNotice;
                nick.enableAutoSizing = true;
                description.text = string.Empty;
                description.gameObject.SetActive(false);
                card.SetIsRaycastTarget(false);
                card.name = "咕咕插件 Ending Notice";
                card.transform.SetParent(parent, false);
                view.Stage.transform.SetParent(null, false);
                UnityEngine.Object.Destroy(view.Stage);
                view.Stage = null;
                view.Freeze();
                return 1;
            }
            catch
            {
                view.Release();
                UnityEngine.Object.Destroy(view);
                throw;
            }
        }

        public static void Reset()
        {
            CheckThread();
            _enabled = false;
            foreach (var view in new List<EndingGuardView>(Views))
            {
                view.Release();
                UnityEngine.Object.Destroy(view);
            }
            Views.Clear();
        }
    }

    internal sealed class EndingGuardView : MonoBehaviour
    {
        internal EndingAccoladeManager Owner;
        internal EndingBusinessCard Card;
        internal GameObject Stage;
        internal Texture2D Texture;
        internal Sprite Sprite;
        internal Action Released;
        private RectTransform _container;
        private UI_ScrollRectAutoScroller _auto;
        private UI_EndlessAutoScrollTiled _background;
        private UI_InfiniteScrollWithSpacing _infinite;
        private UI_ScrollRectOcclusion _occlusion;
        private ScrollRect _scroll;
        private HorizontalOrVerticalLayoutGroup _layout;
        private RectOffset _padding;
        private float _spacing;
        private Vector2 _position;
        private Action<bool> _setAuto;
        private Action<bool> _setInfiniteByUser;
        private bool _infiniteByUser, _occlusionByUser;
        private bool _autoActive, _backgroundActive, _backgroundEnabled, _infiniteEnabled, _occlusionEnabled, _scrollEnabled;
        private bool _captured, _released;

        internal void Capture(RectTransform container, UI_ScrollRectAutoScroller auto, UI_EndlessAutoScrollTiled background,
            UI_InfiniteScrollWithSpacing infinite, UI_ScrollRectOcclusion occlusion, ScrollRect scroll,
            Func<bool> getAuto, Action<bool> setAuto, Func<bool> getInfiniteByUser, Action<bool> setInfiniteByUser)
        {
            _container = container; _auto = auto; _background = background; _infinite = infinite;
            _occlusion = occlusion; _scroll = scroll; _setAuto = setAuto;
            _setInfiniteByUser = setInfiniteByUser;
            _infiniteByUser = getInfiniteByUser(); _occlusionByUser = occlusion.InitByUser;
            _autoActive = getAuto(); _backgroundActive = background.ScrollActive;
            _backgroundEnabled = background.enabled; _infiniteEnabled = infinite.enabled;
            _occlusionEnabled = occlusion.enabled; _scrollEnabled = scroll.enabled;
            _position = container.anchoredPosition;
            _layout = container.GetComponent<HorizontalOrVerticalLayoutGroup>();
            if (_layout != null)
            {
                var padding = _layout.padding;
                _padding = new RectOffset(padding.left, padding.right, padding.top, padding.bottom);
                _spacing = _layout.spacing;
            }
            _captured = true;
            Freeze();
        }

        internal void Freeze()
        {
            _setAuto(false);
            _setInfiniteByUser(true);
            _occlusion.InitByUser = true;
            _background.ScrollActive = false;
            _background.enabled = false;
            _infinite.enabled = false;
            _occlusion.enabled = false;
            _scroll.StopMovement();
            _scroll.enabled = false;
        }

        private void OnDisable() { Release(); UnityEngine.Object.Destroy(this); }
        private void OnDestroy() { Release(); }

        internal void Release()
        {
            if (_released) return;
            _released = true;
            if (_captured)
            {
                if (_auto != null) _setAuto(_autoActive);
                if (_background != null) { _background.ScrollActive = _backgroundActive; _background.enabled = _backgroundEnabled; }
                if (_infinite != null) { _setInfiniteByUser(_infiniteByUser); _infinite.enabled = _infiniteEnabled; }
                if (_occlusion != null) { _occlusion.InitByUser = _occlusionByUser; _occlusion.enabled = _occlusionEnabled; }
                if (_scroll != null) _scroll.enabled = _scrollEnabled;
                if (_layout != null) { _layout.padding = _padding; _layout.spacing = _spacing; }
                if (_container != null) _container.anchoredPosition = _position;
            }
            if (Card != null)
            {
                Card.gameObject.SetActive(false);
                Card.transform.SetParent(null, false);
                UnityEngine.Object.Destroy(Card.gameObject);
            }
            if (Stage != null)
            {
                Stage.transform.SetParent(null, false);
                UnityEngine.Object.Destroy(Stage);
            }
            if (Sprite != null) UnityEngine.Object.Destroy(Sprite);
            if (Texture != null) UnityEngine.Object.Destroy(Texture);
            Card = null; Stage = null; Sprite = null; Texture = null;
            Released?.Invoke();
            Released = null;
        }
    }
}
