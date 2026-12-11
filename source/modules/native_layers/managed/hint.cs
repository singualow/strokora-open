using UnityEngine;
namespace Strokora.GameBridge {
internal static partial class NativeLayerBridge {
            private const long ComicBadgeCenter = 1L << 33;
            private static readonly long ComicHintAnchor = ComicBadgeCenter | PackPair(
                Mathf.RoundToInt(2118.5f / 2560f * ushort.MaxValue),
                Mathf.RoundToInt(117f / 1440f * ushort.MaxValue));
            private static readonly System.Reflection.FieldInfo HintToolModule = ReflectionHelper.FindField(
                typeof(DrawingToolHub), "DrawModule", typeof(DrawModule));
            private static readonly System.Reflection.FieldInfo HintUndoButton = ReflectionHelper.FindField(
                typeof(DrawingToolHub), "UndoButton", typeof(ActivatableButton));
            private static readonly System.Reflection.FieldInfo HintClearButton = ReflectionHelper.FindField(
                typeof(DrawingToolHub), "ClearButton", typeof(ActivatableButton));
            private static long PackPair(int first, int second) => first < 0 || first > ushort.MaxValue || second < 0 || second > ushort.MaxValue
                ? 0L : 1L | ((long)first << 1) | ((long)second << 17);
            public static bool IsPointerOverDrawSurface(DrawModule drawModule)
            {
                DrawingEditCoordinator.CheckThread();
                if (drawModule == null || !drawModule.isActiveAndEnabled || drawModule.HasSubmitted || GamePause.Paused)
                    return false;

                try
                {
                    Vector2 worldPoint;
                    return drawModule.GetWorldCoordsIfOverDrawSurface(
                               out worldPoint) &&
                           DrawModule.IsDirectlyOverDrawSurface();
                }
                catch
                {
                    return false;
                }
            }

            public static long GetLayerExpandHintAnchor(out int viewportWidth, out int viewportHeight)
            {
                DrawingEditCoordinator.CheckThread();
                viewportWidth = 0;
                viewportHeight = 0;
                try
                {
                    DrawModule module = DrawModule.DrawModuleInstance;
                    if (module == null || module.HasSubmitted || !IsSupported(module)) return 0L;
                    PlayerListScreen tabMenu =
                        PlayerListScreen.GetTabMenu();
                    if (tabMenu != null && tabMenu.IsOpen)
                        return 0L;

                    if (module is ComicDrawModule) {
                        if (!DrawingEditCoordinator.IsActive(module)) return 0L;
                        viewportWidth = Screen.width;
                        viewportHeight = Screen.height;
                        return viewportWidth > 0 && viewportHeight > 0 ? ComicHintAnchor : 0L;
                    }
                    if (module is SyncDrawModule) {
                        if (!DrawingEditCoordinator.IsActive(module) || HintToolModule == null ||
                            HintUndoButton == null || HintClearButton == null || DrawingToolHubField == null)
                            return 0L;
                        var hub = DrawingToolHubField.GetValue(module) as DrawingToolHub;
                        var sign = NeonSign.Instance;
                        if (hub == null || sign == null || !ReferenceEquals(HintToolModule.GetValue(hub), module))
                            return 0L;
                        var undo = HintUndoButton.GetValue(hub) as ActivatableButton;
                        var clear = HintClearButton.GetValue(hub) as ActivatableButton;
                        if (undo == null || clear == null || undo.transform.parent != clear.transform.parent ||
                            undo.transform.parent == null ||
                            !TryGetScreenBounds(undo.transform.parent.parent as RectTransform, out Rect toolbarBounds) ||
                            !TryGetScreenBounds(sign.transform as RectTransform, out Rect signBounds))
                            return 0L;
                        int width = viewportWidth = Screen.width, height = viewportHeight = Screen.height;
                        if (width <= 0 || height <= 0) return 0L;
                        Vector2 topLeft = LayerExpandHintPositionPolicy.GuessingTopLeft(toolbarBounds, signBounds, height);
                        return PackPair(Mathf.RoundToInt(Mathf.Clamp01(topLeft.x / width) * ushort.MaxValue),
                            Mathf.RoundToInt(Mathf.Clamp01(topLeft.y / height) * ushort.MaxValue));
                    }
                    if (!(module is ChainDrawModule) || PauseButtonField == null || GamePause.Instance == null)
                        return 0L;

                    GameObject pauseButton =
                        PauseButtonField.GetValue(GamePause.Instance)
                        as GameObject;
                    RectTransform pauseTransform = pauseButton == null
                        ? null
                        : pauseButton.GetComponent<RectTransform>();
                    ChainBubbleManager chainHeader =
                        ChainDGPlayer.ChainLocalPlayer == null
                            ? null
                            : ChainDGPlayer.ChainLocalPlayer.ChainHeader;
                    int screenWidth = viewportWidth = Screen.width;
                    int screenHeight = viewportHeight = Screen.height;
                    if (pauseTransform == null ||
                        chainHeader == null ||
                        ChainHeaderAnimationField == null ||
                        screenWidth <= 0 ||
                        screenHeight <= 0)
                    {
                        return 0L;
                    }

                    BubblePopper popper = chainHeader.GetComponent<BubblePopper>();
                    Component animation = popper == null ? null :
                        ChainHeaderAnimationField.GetValue(popper) as Component;
                    RectTransform animatedContainer = animation == null ? null :
                        animation.transform as RectTransform;
                    if (animatedContainer == null ||
                        animatedContainer.parent != chainHeader.transform)
                    {
                        return 0L;
                    }

                    Rect pauseBounds;
                    if (!TryGetScreenBounds(
                            pauseTransform,
                            out pauseBounds,
                            requireActive: false))
                    {
                        return 0L;
                    }

                    float headerRight = float.NegativeInfinity;
                    float headerCenterY = float.NaN;
                    VisibleChainBubbles.Clear();
                    chainHeader.GetComponentsInChildren(
                        false, VisibleChainBubbles);
                    foreach (ChainBubble bubble in VisibleChainBubbles)
                    {
                        RectTransform bubbleTransform =
                            bubble.GetComponent<RectTransform>();
                        Rect bubbleBounds;
                        if (TryGetScreenBounds(
                                bubbleTransform,
                                out bubbleBounds,
                                expandedContainer: animatedContainer) &&
                            bubbleBounds.xMax > headerRight)
                        {
                            headerRight = bubbleBounds.xMax;
                            headerCenterY = bubbleBounds.center.y;
                        }
                    }

                    if (float.IsNaN(headerRight) ||
                        float.IsInfinity(headerRight) ||
                        float.IsNaN(headerCenterY) ||
                        float.IsInfinity(headerCenterY) ||
                        headerRight >= pauseBounds.xMin)
                    {
                        return 0L;
                    }

                    float centerX =
                        (headerRight + pauseBounds.xMin) * 0.5f;
                    float centerYFromTop =
                        screenHeight -
                        (headerCenterY + pauseBounds.center.y) * 0.5f;
                    if (float.IsNaN(centerX) ||
                        float.IsInfinity(centerX) ||
                        float.IsNaN(centerYFromTop) ||
                        float.IsInfinity(centerYFromTop))
                    {
                        return 0L;
                    }

                    int normalizedCenterX = Mathf.RoundToInt(
                        Mathf.Clamp01(centerX / screenWidth) *
                        ushort.MaxValue);
                    int normalizedCenterY = Mathf.RoundToInt(
                        Mathf.Clamp01(centerYFromTop / screenHeight) *
                        ushort.MaxValue);
                    return PackPair(
                        normalizedCenterX, normalizedCenterY);
                }
                catch
                {
                    return 0L;
                }
            }

            internal static bool TryGetScreenBounds(
                RectTransform transform,
                out Rect bounds,
                bool requireActive = true,
                RectTransform expandedContainer = null)
            {
                bounds = default(Rect);
                if (transform == null ||
                    (requireActive &&
                     !transform.gameObject.activeInHierarchy))
                {
                    return false;
                }

                Canvas canvas = transform.GetComponentInParent<Canvas>();
                Camera camera = canvas != null &&
                                canvas.renderMode !=
                                    RenderMode.ScreenSpaceOverlay
                    ? canvas.worldCamera ?? Camera.main
                    : null;
                if (expandedContainer == null)
                {
                    transform.GetWorldCorners(UiCorners);
                }
                else
                {
                    RectTransform parent = expandedContainer.parent as RectTransform;
                    if (parent == null)
                        return false;
                    Matrix4x4 descendantToContainer = Matrix4x4.identity;
                    Transform current = transform;
                    while (current != expandedContainer)
                    {
                        if (current == null)
                            return false;
                        descendantToContainer = Matrix4x4.TRS(
                            current.localPosition, current.localRotation,
                            current.localScale) * descendantToContainer;
                        current = current.parent;
                    }

                    Matrix4x4 expandedToWorld =
                        LayerExpandHintPositionPolicy.ExpandedLocalToWorld(
                            parent.localToWorldMatrix, parent.rect,
                            expandedContainer.anchorMin, expandedContainer.anchorMax,
                            expandedContainer.pivot, descendantToContainer);
                    Rect rect = transform.rect;
                    UiCorners[0] = expandedToWorld.MultiplyPoint3x4(
                        new Vector3(rect.xMin, rect.yMin, 0f));
                    UiCorners[1] = expandedToWorld.MultiplyPoint3x4(
                        new Vector3(rect.xMin, rect.yMax, 0f));
                    UiCorners[2] = expandedToWorld.MultiplyPoint3x4(
                        new Vector3(rect.xMax, rect.yMax, 0f));
                    UiCorners[3] = expandedToWorld.MultiplyPoint3x4(
                        new Vector3(rect.xMax, rect.yMin, 0f));
                }
                float minimumX = float.PositiveInfinity;
                float maximumX = float.NegativeInfinity;
                float minimumY = float.PositiveInfinity;
                float maximumY = float.NegativeInfinity;
                for (int index = 0; index < UiCorners.Length; ++index)
                {
                    Vector2 screenPoint =
                        RectTransformUtility.WorldToScreenPoint(
                            camera, UiCorners[index]);
                    minimumX = Mathf.Min(minimumX, screenPoint.x);
                    maximumX = Mathf.Max(maximumX, screenPoint.x);
                    minimumY = Mathf.Min(minimumY, screenPoint.y);
                    maximumY = Mathf.Max(maximumY, screenPoint.y);
                }

                bool isValid =
                    !float.IsNaN(minimumX) &&
                    !float.IsInfinity(minimumX) &&
                    !float.IsNaN(maximumX) &&
                    !float.IsInfinity(maximumX) &&
                    !float.IsNaN(minimumY) &&
                    !float.IsInfinity(minimumY) &&
                    !float.IsNaN(maximumY) &&
                    !float.IsInfinity(maximumY);
                if (isValid)
                {
                    bounds = Rect.MinMaxRect(
                        minimumX, minimumY, maximumX, maximumY);
                }
                return isValid;
            }
}
}


namespace Strokora.GameBridge
{
    internal static class LayerExpandHintPositionPolicy
    {
        internal static Vector2 GuessingTopLeft(Rect toolbar, Rect sign, float screenHeight) =>
            new Vector2(toolbar.xMin, screenHeight - sign.yMax + sign.height * 0.25f);

        internal static Matrix4x4 ExpandedLocalToWorld(
            Matrix4x4 parentToWorld,
            Rect parentRect,
            Vector2 anchorMin,
            Vector2 anchorMax,
            Vector2 pivot,
            Matrix4x4 descendantToContainer)
        {
            Matrix4x4 expandedContainer = Matrix4x4.identity;
            expandedContainer.m03 = parentRect.xMin + parentRect.width *
                (anchorMin.x + (anchorMax.x - anchorMin.x) * pivot.x);
            expandedContainer.m13 = parentRect.yMin + parentRect.height *
                (anchorMin.y + (anchorMax.y - anchorMin.y) * pivot.y);
            return parentToWorld * expandedContainer * descendantToContainer;
        }
    }
}
