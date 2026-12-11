using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.UI;

namespace Strokora.GameBridge {
    public static class CanvasMaskBridge {
        private static CanvasMaskDriver driver;

        public static void UpdateMask(int toggle) {
            var match = ChainRoundManager.Instance;
            if (driver != null) {
                bool sameMatch = match != null && driver.transform.parent == match.transform;
                driver.enabled = false;
                UnityEngine.Object.Destroy(driver.gameObject);
                driver = null;
                if (sameMatch) return;
            }
            if (toggle == 0 || match == null || !match.isActiveAndEnabled) return;
            CanvasMaskDriver.CheckBindings();
            var host = new GameObject("咕咕插件 Canvas Mask");
            try {
                host.transform.SetParent(match.transform, false);
                driver = host.AddComponent<CanvasMaskDriver>();
                driver.Refresh();
            } catch {
                if (driver != null) driver.enabled = false;
                UnityEngine.Object.Destroy(host);
                driver = null;
                throw;
            }
        }
    }

    internal sealed class CanvasMaskContent : MonoBehaviour {
        internal Action ChildrenChanged;
        internal Action LayoutChanged;
        private void OnTransformChildrenChanged() { ChildrenChanged?.Invoke(); }
        private void OnRectTransformDimensionsChange() { LayoutChanged?.Invoke(); }
        private void OnEnable() { ChildrenChanged?.Invoke(); LayoutChanged?.Invoke(); }
    }

    [DefaultExecutionOrder(30000)]
    internal sealed class CanvasMaskDriver : MonoBehaviour {
        private static readonly FieldInfo GuessLines = ReflectionHelper.FindField(typeof(ChainGuessModule), "LineParent", typeof(RectTransform));
        private static readonly FieldInfo GuessPixels = ReflectionHelper.FindField(typeof(ChainGuessModule), "PixelArtModule", typeof(PixelArtHost));
        private static readonly FieldInfo Presentation = ReflectionHelper.FindField(typeof(ChainPresentationManager), "PresentationModule", typeof(ChainPresentationModule));
        private static readonly FieldInfo TaskAuthor = ReflectionHelper.FindField(typeof(ChainPresentationModule), "TaskAuthor", typeof(ChainPresentationAvatar));
        private static readonly FieldInfo AuthorWord = ReflectionHelper.FindField(typeof(ChainPresentationAvatar), "Word", typeof(ConModText));
        private static readonly FieldInfo ShownPosition = ReflectionHelper.FindField(typeof(ChainPresentationAvatar), "PositionWhenShown", typeof(Vector2));
        private static readonly FieldInfo Intro = ReflectionHelper.FindField(typeof(ChainPresentationModule), "IntroCardManager", typeof(PresentationCardManager));
        private static readonly FieldInfo ShowLines = ReflectionHelper.FindField(typeof(ChainPresentationModule), "LineParent", typeof(RectTransform));
        private static readonly FieldInfo ShowPixels = ReflectionHelper.FindField(typeof(ChainPresentationModule), "PixelArtModule", typeof(PixelArtHost));
        private static readonly FieldInfo Curate = ReflectionHelper.FindField(typeof(ChainPresentationManager), "CurateModule", typeof(CuratePictureModule));
        private static readonly FieldInfo Cards = ReflectionHelper.FindField(typeof(CuratePictureModule), "CurateablePicContainer", typeof(Transform));
        private static readonly FieldInfo CardLines = ReflectionHelper.FindField(typeof(DisplayedDrawnPicture), "LineContainer", typeof(RectTransform));
        private static readonly FieldInfo CardImage = ReflectionHelper.FindField(typeof(DisplayedDrawnPicture), "PngImageHost", typeof(RawImage));
        private readonly Dictionary<CurateablePic_Abstract, ArtworkMask> cardMasks = new Dictionary<CurateablePic_Abstract, ArtworkMask>();
        private readonly List<CurateablePic_Abstract> retired = new List<CurateablePic_Abstract>();
        private Component page;
        private CanvasMaskContent cards;
        private bool cardsChanged;
        private readonly List<ArtworkMask> pending = new List<ArtworkMask>();
        private ArtworkMask mainMask;
        private RectTransform authorRect;
        private Vector2 shownPosition;
        private TMPro.TMP_Text authorText;
        private PresentationCardManager intro;

        private bool AuthorWordShown() {
            if (intro == null || intro.PresentationPlaying || authorRect == null || authorText == null ||
                !authorText.isActiveAndEnabled || authorText.canvasRenderer.cull || authorText.havePropertiesChanged ||
                (authorRect.anchoredPosition - shownPosition).sqrMagnitude > 0.25f) return false;
            var text = authorText.textInfo;
            for (int i = 0; i < text.characterCount; ++i)
                if (text.characterInfo[i].isVisible) return true;
            return false;
        }

        private sealed class ArtworkMask {
            private readonly List<Renderer> renderers = new List<Renderer>();
            private readonly HashSet<Renderer> masked = new HashSet<Renderer>();
            private readonly RectTransform anchor;
            private readonly List<ArtworkMask> pending;
            private readonly RectTransform sizeReference;
            private CanvasMaskContent content, layout;
            private int scanned, observedCount;
            private Transform observedTail;
            private bool rebuild = true, geometryDirty = true, layoutDirty = true, queued, released;
            private CanvasGroup pixelMask;
            private float originalAlpha;
            private bool ownsPixelMask;
            private Image cover;

            internal ArtworkMask(RectTransform lines, GameObject pixels, RectTransform anchor, RectTransform sizeReference, List<ArtworkMask> pending) {
                this.pending = pending;
                this.sizeReference = sizeReference;
                this.anchor = anchor;
                try {
                    if (lines != null) {
                        content = lines.gameObject.AddComponent<CanvasMaskContent>();
                        content.ChildrenChanged = OnChildrenChanged;
                    }
                    if (anchor != null) {
                        layout = anchor == lines ? content : anchor.gameObject.AddComponent<CanvasMaskContent>();
                        layout.LayoutChanged = OnLayoutChanged;
                        var host = new GameObject("咕咕插件 Chain Cover", typeof(RectTransform), typeof(Image));
                        cover = host.GetComponent<Image>();
                        cover.enabled = false;
                        cover.raycastTarget = false;
                        cover.preserveAspect = true;
                        cover.rectTransform.SetParent(anchor.parent, false);
                        cover.rectTransform.SetSiblingIndex(anchor.GetSiblingIndex() + 1);
                    }
                    if (pixels != null) {
                        pixelMask = pixels.GetComponent<CanvasGroup>();
                        if (pixelMask == null) {
                            pixelMask = pixels.AddComponent<CanvasGroup>();
                            ownsPixelMask = true;
                        }
                        originalAlpha = pixelMask.alpha;
                        pixelMask.alpha = 0f;
                    }
                    Schedule();
                } catch {
                    Release();
                    throw;
                }
            }
            private void Schedule() {
                if (queued || released) return;
                queued = true;
                pending.Add(this);
            }

            private void OnChildrenChanged() {
                var root = content.transform;
                int count = root.childCount;
                if (count <= observedCount || (observedCount > 0 && root.GetChild(observedCount - 1) != observedTail))
                    rebuild = true;
                observedCount = count;
                observedTail = count == 0 ? null : root.GetChild(count - 1);
                geometryDirty = true;
                Schedule();
            }

            internal void OnLayoutChanged() {
                layoutDirty = true;
                Schedule();
            }

            internal void SetIconVisible(bool visible) {
                if (cover == null) return;
                if (cover.sprite == null && GameModeDictionary.ModeSprites.TryGetValue(GameModeSwitcher.GameMode.Chain, out var sprite))
                    cover.sprite = sprite;
                bool enabled = visible && cover.sprite != null;
                if (cover.enabled != enabled) cover.enabled = enabled;
            }

            internal void Refresh() {
                queued = false;
                if (released) return;
                if (layoutDirty && cover != null && anchor != null) {
                    layoutDirty = false;
                    var rect = anchor.rect;
                    var placement = cover.rectTransform;
                    placement.position = anchor.TransformPoint(rect.center);
                    placement.localScale = Vector3.one;
                    placement.localRotation = anchor.localRotation;
                    var reference = sizeReference != null ? sizeReference : anchor;
                    var size = reference.rect.size * 0.25f;
                    var width = placement.InverseTransformVector(reference.TransformVector(Vector3.right * size.x));
                    var height = placement.InverseTransformVector(reference.TransformVector(Vector3.up * size.y));
                    placement.sizeDelta = new Vector2(width.magnitude, height.magnitude);
                }
                if (!geometryDirty || content == null) return;
                geometryDirty = false;
                var root = content.transform;
                if (rebuild) {
                    RestoreRenderers();
                    scanned = 0;
                    rebuild = false;
                }
                int count = root.childCount;
                for (int i = scanned; i < count; ++i) {
                    root.GetChild(i).GetComponentsInChildren(true, renderers);
                    foreach (var renderer in renderers) {
                        if (renderer.forceRenderingOff) continue;
                        masked.Add(renderer);
                        renderer.forceRenderingOff = true;
                    }
                }
                renderers.Clear();
                scanned = observedCount = count;
                observedTail = count == 0 ? null : root.GetChild(count - 1);
            }

            private void RestoreRenderers() {
                foreach (var renderer in masked) {
                    if (renderer != null) renderer.forceRenderingOff = false;
                }
                masked.Clear();
            }

            internal void Release() {
                released = true;
                RestoreRenderers();
                if (layout != null) {
                    layout.LayoutChanged = null;
                    if (layout != content) Destroy(layout);
                }
                if (content != null) content.ChildrenChanged = null;
                if (cover != null) {
                    cover.enabled = false;
                    Destroy(cover.gameObject);
                    cover = null;
                }
                if (content != null) Destroy(content);
                if (pixelMask != null) {
                    pixelMask.alpha = originalAlpha;
                    if (ownsPixelMask) UnityEngine.Object.DestroyImmediate(pixelMask);
                }
                content = null;
                pixelMask = null;
            }
        }

        internal static void CheckBindings() {
            if (GuessLines?.FieldType != typeof(RectTransform) || ShowLines?.FieldType != typeof(RectTransform) ||
                GuessPixels?.FieldType != typeof(PixelArtHost) || ShowPixels?.FieldType != typeof(PixelArtHost) ||
                Presentation?.FieldType != typeof(ChainPresentationModule) || Curate == null || Cards == null ||
                CardLines == null || CardImage == null || TaskAuthor == null || AuthorWord == null || ShownPosition == null || Intro == null)
                throw new MissingFieldException("接龙画作容器签名不匹配");
        }

        private void LateUpdate() { Refresh(); }

        internal void Refresh() {
            var match = ChainRoundManager.Instance;
            if (match == null || transform.parent != match.transform) {
                enabled = false;
                Destroy(gameObject);
                return;
            }
            var player = ChainDGPlayer.ChainLocalPlayer;
            Component next = null;
            if (player != null) {
                if (player.GuessModule != null && player.GuessModule.isActiveAndEnabled) next = player.GuessModule;
                else if (player.PresentationManager != null && player.PresentationManager.isActiveAndEnabled) {
                    var show = (ChainPresentationModule)Presentation.GetValue(player.PresentationManager);
                    var curate = (CuratePictureModule)Curate.GetValue(player.PresentationManager);
                    if (curate != null && curate.isActiveAndEnabled) next = curate;
                    else if (show != null && show.isActiveAndEnabled) next = show;
                }
            }
            if (!ReferenceEquals(page, next)) {
                Release();
                if (next == null) return;
                if (next is CuratePictureModule) {
                    var container = (Transform)Cards.GetValue(next);
                    cards = container.gameObject.AddComponent<CanvasMaskContent>();
                    cards.ChildrenChanged = () => cardsChanged = true;
                    cardsChanged = true;
                }
                else {
                    if (next is ChainPresentationModule presentation) {
                        intro = (PresentationCardManager)Intro.GetValue(presentation);
                        var author = (ChainPresentationAvatar)TaskAuthor.GetValue(presentation);
                        if (author != null) {
                            authorRect = author.transform as RectTransform;
                            shownPosition = (Vector2)ShownPosition.GetValue(author);
                            authorText = ((ConModText)AuthorWord.GetValue(author))?.TargetText;
                        }
                    }
                    bool guessing = next is ChainGuessModule;
                    var lines = (RectTransform)(guessing ? GuessLines : ShowLines).GetValue(next);
                    var pixels = (PixelArtHost)(guessing ? GuessPixels : ShowPixels).GetValue(next);
                    mainMask = new ArtworkMask(lines, pixels != null ? pixels.gameObject : null, lines, guessing ? lines : (RectTransform)GuessLines.GetValue(player.GuessModule), pending);
                }
                page = next;
            }
            mainMask?.SetIconVisible(!(page is ChainPresentationModule) || AuthorWordShown());
            if (cards != null && cardsChanged) {
                cardsChanged = false;
                SyncCards(cards.transform, (RectTransform)GuessLines.GetValue(player.GuessModule));
            }
            for (int i = 0; i < pending.Count; ++i) pending[i].Refresh();
            pending.Clear();
        }

        private void SyncCards(Transform container, RectTransform sizeReference) {
            foreach (var entry in cardMasks) {
                if (entry.Key == null || entry.Key.transform.parent != container) retired.Add(entry.Key);
            }
            foreach (var card in retired) {
                cardMasks[card].Release();
                cardMasks.Remove(card);
            }
            retired.Clear();
            for (int i = 0; i < container.childCount; ++i) {
                var card = container.GetChild(i).GetComponent<CurateablePic_Abstract>();
                if (card == null) continue;
                if (!cardMasks.TryGetValue(card, out var mask)) {
                    var lines = (RectTransform)CardLines.GetValue(card);
                    var raw = (RawImage)CardImage.GetValue(card);
                    mask = new ArtworkMask(lines, raw != null ? raw.gameObject : null, raw != null ? raw.rectTransform : lines, sizeReference, pending);
                    cardMasks.Add(card, mask);
                    mask.SetIconVisible(true);
                } else mask.OnLayoutChanged();
            }
        }

        private void OnDisable() { Release(); }

        private void Release() {
            mainMask?.Release();
            mainMask = null;
            authorRect = null;
            authorText = null;
            intro = null;
            foreach (var mask in cardMasks.Values) mask.Release();
            cardMasks.Clear();
            if (cards != null) {
                cards.ChildrenChanged = null;
                Destroy(cards);
            }
            cards = null;
            pending.Clear();
            page = null;
        }
    }
}
