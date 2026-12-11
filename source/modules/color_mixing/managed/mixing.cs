using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    public static class DropperBridge
    {
        private static int NativePickFrame = int.MinValue;
        private static DrawModule OptimizedDropperModule;
        internal static bool OwnsDropper(DrawModule module) => ReferenceEquals(OptimizedDropperModule, module);
        private static bool IsOptimizedTransitionInProgress;

        private static readonly FieldInfo DrawableLineHoverCollider =
            ReflectionHelper.FindField(typeof(DrawableLine), "MyOnHoverTrigger", typeof(UnityEngine.EdgeCollider2D));

        private static readonly FieldInfo DrawableShapeHoverCollider =
            ReflectionHelper.FindField(typeof(DrawableShape), "OnHoverTrigger", typeof(UnityEngine.PolygonCollider2D));

        private static readonly FieldInfo DrawableDiscHoverCollider =
            ReflectionHelper.FindField(typeof(DrawableDisc), "MyOnHoverTrigger", typeof(UnityEngine.CircleCollider2D));

        private static readonly FieldInfo CreatedDrawablesByMe =
            ReflectionHelper.FindField(typeof(DrawModule), "CreatedDrawablesByMe",
                typeof(System.Collections.ObjectModel.ObservableCollection<DrawableElement>));

        private static readonly FieldInfo DrawModuleBackgroundColor =
            ReflectionHelper.FindField(typeof(DrawModule), "BGAndTipExColor", typeof(UnityEngine.Color));

        private static readonly FieldInfo DrawModuleDrawingToolHub =
            ReflectionHelper.FindField(typeof(DrawModule), "DrawingToolHub", typeof(DrawingToolHub));

        private static readonly FieldInfo DrawModuleShapeInProgress =
            ReflectionHelper.FindField(typeof(DrawModule), "ShapeInProgress", typeof(DrawableShape));

        private static readonly PropertyInfo DrawModuleActiveDrawTool =
            ReflectionHelper.FindProperty(typeof(DrawModule), "ActiveDrawTool", typeof(DrawModule.DrawTool));

        private static readonly MethodInfo RestoreColorBeforeBGEraser =
            ReflectionHelper.FindMethod(typeof(DrawModule), "RestoreColorBeforeBGEraser", typeof(void), Type.EmptyTypes);

        private static readonly FieldInfo ComicBubbles = ReflectionHelper.FindField(
            typeof(ComicDrawModule), "CreatedSpeechBubblesByMe", typeof(ObservableCollection<ComicSpeechBubble>));

        private static readonly MethodInfo NativeLayerPickTargets =
            ReflectionHelper.FindStaticMethod(typeof(DropperBridge).Assembly.GetType(
                "Strokora.GameBridge.NativeLayerBridge", false), "GetVisiblePickTargets",
                typeof(List<DrawableElement>), new[] {typeof(DrawModule)});

        public static int IsSupported()
        {
            return DrawableLineHoverCollider != null &&
                DrawableShapeHoverCollider != null &&
                DrawableDiscHoverCollider != null &&
                CreatedDrawablesByMe != null &&
                DrawModuleBackgroundColor != null &&
                DrawModuleDrawingToolHub != null &&
                DrawModuleShapeInProgress != null &&
                DrawModuleActiveDrawTool?.SetMethod != null &&
                RestoreColorBeforeBGEraser != null ? 1 : 0;
        }

        public static int TryActivateOptimizedDropper(
            DrawModule drawModule,
            int requestedTool,
            int force,
            int allowColorReset,
            bool allowComic)
        {
            var comic = drawModule as ComicDrawModule;
            if (drawModule == null || (comic != null && !allowComic) ||
                drawModule.IsPixelArt ||
                IsOptimizedTransitionInProgress)
            {
                return -1;
            }

            DrawModule.DrawTool tool =
                (DrawModule.DrawTool)requestedTool;
            DrawModule.DrawTool current = drawModule.ActiveDrawTool;
            bool ownsCurrentDropper = ReferenceEquals(
                OptimizedDropperModule,
                drawModule);
            if (!ShouldUseOptimizedDropperTransition(
                    (int)current,
                    requestedTool,
                    ownsCurrentDropper))
            {
                if (ownsCurrentDropper &&
                    current == DrawModule.DrawTool.Dropper &&
                    tool != DrawModule.DrawTool.Dropper)
                {
                    OptimizedDropperModule = null;
                }
                return -1;
            }

            bool isCommitted = false;
            try
            {
                IsOptimizedTransitionInProgress = true;
                ComicPanel bubblePanel = null;
                ObservableCollection<ComicSpeechBubble> bubbles = null;
                if (comic != null && (current == DrawModule.DrawTool.NormalBubble || current == DrawModule.DrawTool.ThoughtBubble ||
                    current == DrawModule.DrawTool.AnnouncementBubble || current == DrawModule.DrawTool.CaptionBubble ||
                    current == DrawModule.DrawTool.FreeTextBubble)) {
                    var surface = comic.DrawSurface;
                    bubblePanel = surface == null ? null : surface.GetComponentInParent<ComicPanel>();
                    bubbles = ComicBubbles?.GetValue(comic) as ObservableCollection<ComicSpeechBubble>;
                    if (bubblePanel == null || !ReferenceEquals(bubblePanel.DrawableSurface, surface) || bubbles == null)
                        return -1;
                }
                DrawingToolHub hub = DrawModuleDrawingToolHub.GetValue(drawModule) as DrawingToolHub;
                if (hub == null) return -1;
                if (allowColorReset != 0)
                {
                    RestoreColorBeforeBGEraser.Invoke(
                        drawModule,
                        null);
                }

                if (AcureusPhysics2DRaycaster.Instance != null)
                {
                    AcureusPhysics2DRaycaster.Instance.enabled = false;
                }
                current = drawModule.ActiveDrawTool;
                if (current == tool && force == 0)
                {
                    return 0;
                }

                DrawableShape shape = DrawModuleShapeInProgress.GetValue(
                    drawModule) as DrawableShape;
                if (shape != null &&
                    shape.ShapeCreator != null &&
                    !shape.ShapeCreator.Finished)
                {
                    shape.ShapeCreator.FinishShape();
                }

                if (comic != null) FillBridge.ReleaseActiveSelectors(comic);
                DrawModuleActiveDrawTool.SetValue(drawModule, tool);
                isCommitted = true;
                OptimizedDropperModule =
                    tool == DrawModule.DrawTool.Dropper
                        ? drawModule
                        : null;

                try
                {
                    hub.LineMultiEraser?.Deactivate();
                    hub.HighlightButton(tool);
                }
                catch
                {
                }
                if (bubblePanel != null) {
                    bubblePanel.ToggleState(ComicPanel.PanelState.Active);
                    comic.DeselectAllBubbles();
                    foreach (var bubble in bubbles)
                        if (bubble != null) bubble.SetIsEditing(false);
                }
                if (current != tool)
                {
                    try
                    {
                        GameAnalyticsHandler.NewDesignEvent(
                            "DrawModule:ActivateTool:" + tool);
                    }
                    catch
                    {
                    }
                }
                return current != tool ? 1 : 0;
            }
            catch
            {
                return isCommitted ? (current != tool ? 1 : 0) : -1;
            }
            finally
            {
                IsOptimizedTransitionInProgress = false;
            }
        }

        public static int IsPointerOverDrawableSurface(DrawModule drawModule)
        {
            try
            {
                return TryGetPointerOverDrawableSurface(
                    drawModule,
                    out _, out _) ? 1 : 0;
            }
            catch
            {
                return 0;
            }
        }

        public static int TryPickDrawableColor(
            DrawModule drawModule,
            int emptyFallback)
        {
            try
            {
                if (!TryGetPointerOverDrawableSurface(drawModule, out Vector2 worldPoint, out var panel))
                {
                    return -1;
                }

                List<DrawableElement> targets = GetVisibleTargets(drawModule, panel);
                DrawableElement hit = FindTopmostHit(targets, worldPoint);
                if (hit != null)
                {
                    return PackRgb(hit.RGBColor);
                }
                return TryResolveEmptyPickColor(
                        drawModule,
                        emptyFallback,
                        out Color emptyColor)
                    ? PackRgb(emptyColor)
                    : -1;
            }
            catch
            {
                return -1;
            }
        }

        public static int TryApplyNativePick(
            DrawModule drawModule,
            int emptyFallback,
            int allowDrawablePick,
            int allowEmptyFallback)
        {
            int frame = Time.frameCount;
            if (ShouldSuppressNativePick(
                    NativePickFrame,
                    frame))
            {
                return 1;
            }

            try
            {
                bool isDropperActive =
                    drawModule != null &&
                    drawModule.ActiveDrawTool == DrawModule.DrawTool.Dropper;
                if (!isDropperActive) return 0;
                bool isPixelArt =
                    drawModule != null && drawModule.IsPixelArt;
                bool isPointerOverSurface =
                    TryGetPointerOverDrawableSurface(drawModule, out Vector2 worldPoint, out var panel);
                DrawableElement hit = isPointerOverSurface
                    ? FindTopmostHit(
                        GetVisibleTargets(drawModule, panel),
                        worldPoint)
                    : null;
                Color pickedColor = default;
                bool hasPickColor = false;
                if (hit != null && allowDrawablePick != 0)
                {
                    pickedColor = hit.RGBColor;
                    hasPickColor = true;
                }
                else if (hit == null && allowEmptyFallback != 0)
                {
                    hasPickColor = TryResolveEmptyPickColor(
                        drawModule,
                        emptyFallback,
                        out pickedColor);
                }
                if (!ShouldApplyNativePick(
                        isDropperActive,
                        isPixelArt,
                        isPointerOverSurface,
                        hasPickColor))
                {
                    return 0;
                }

                NativePickFrame = frame;
                drawModule.SetRGBColor(pickedColor);
                drawModule.ActivateDropper(DrawingToolTrigger.System);
                return 1;
            }
            catch
            {
                return ShouldSuppressNativePick(
                    NativePickFrame,
                    frame) ? 1 : 0;
            }
        }

        private static List<DrawableElement> GetVisibleTargets(DrawModule drawModule, ComicPanel comicPanel)
        {
            if (comicPanel != null) return comicPanel.GetAllDrawableElementsInThisPanel();
            List<DrawableElement> nativeTargets =
                GetVisibleNativeLayerTargets(drawModule);
            if (nativeTargets != null)
            {
                return nativeTargets;
            }

            if (drawModule is LobbyDrawModule lobby)
            {
                return new List<DrawableElement>(
                    lobby.GetAllUnhiddenDrawablesFromMulti());
            }

            var owned = CreatedDrawablesByMe?.GetValue(drawModule)
                as IEnumerable<DrawableElement>;
            return owned == null
                ? drawModule.GetMyDrawnElements()
                : new List<DrawableElement>(owned);
        }

        private static List<DrawableElement>
            GetVisibleNativeLayerTargets(DrawModule drawModule)
        {
            if (NativeLayerPickTargets == null)
            {
                return null;
            }
            try
            {
                return NativeLayerPickTargets.Invoke(
                    null,
                    new object[] { drawModule })
                    as List<DrawableElement>;
            }
            catch
            {
                return null;
            }
        }

        private static bool TryGetPointerOverDrawableSurface(
            DrawModule drawModule,
            out Vector2 worldPoint, out ComicPanel comicPanel)
        {
            comicPanel = null;
            worldPoint = default;
            if (drawModule == null ||
                !drawModule.isActiveAndEnabled ||
                GamePause.Paused ||
                !drawModule.CanDraw())
            {
                return false;
            }

            if (drawModule is ComicDrawModule comic) {
                if (comic.ComicHolder == null || !DrawInput.PointerPositionScreen(out var screen) ||
                    !DrawModule.IsDirectlyOverDrawSurface()) return false;
                var camera = Camera.main;
                if (camera == null) return false;
                foreach (var panel in comic.ComicHolder.ActivePanels) {
                    if (panel == null || panel.DrawableSurface == null ||
                        !CanPickComicPanel(panel.LastState, ReferenceEquals(panel.DrawableSurface, comic.DrawSurface)) ||
                        !panel.DrawableSurface.ContainsPoint(screen,camera)) continue;
                    comicPanel = panel;
                    worldPoint = camera.ScreenToWorldPoint(screen);
                    return true;
                }
                return false;
            }
            bool hasWorldPoint =
                drawModule.GetWorldCoordsIfOverDrawSurface(
                    out worldPoint);
            bool isDirectlyOverSurface =
                hasWorldPoint && DrawModule.IsDirectlyOverDrawSurface();
            return IsPointerSurfaceHit(
                hasWorldPoint,
                isDirectlyOverSurface);
        }

        internal static bool CanPickComicPanel(ComicPanel.PanelState state, bool currentPanel) =>
            state == ComicPanel.PanelState.Active || state == ComicPanel.PanelState.Previous ||
            (currentPanel && state == ComicPanel.PanelState.GreyOutForSpeechbubble);

        internal static bool IsPointerSurfaceHit(
            bool hasWorldPoint,
            bool isDirectlyOverSurface)
        {
            return hasWorldPoint && isDirectlyOverSurface;
        }

        internal static DrawableElement FindTopmostHit(
            IList<DrawableElement> targets,
            Vector2 worldPoint)
        {
            DrawableElement best = null;
            int bestSortingLayer = 0;
            int bestSortingOrder = 0;
            float bestDepth = 0f;
            int bestSourceIndex = -1;
            if (targets == null)
            {
                return null;
            }

            for (int index = 0; index < targets.Count; ++index)
            {
                DrawableElement candidate = targets[index];
                if (candidate == null)
                {
                    continue;
                }
                if (!IsDrawablePickable(
                        true,
                        candidate.IsMarkedAsDeleted,
                        candidate.gameObject.activeInHierarchy,
                        candidate.LineDropperable != null,
                        OverlapsDropperGeometry(
                            candidate,
                            worldPoint)))
                {
                    continue;
                }

                var renderer = candidate.GetGenericRenderer();
                if (renderer == null ||
                    !renderer.enabled ||
                    !renderer.gameObject.activeInHierarchy)
                {
                    continue;
                }
                int sortingLayer = SortingLayer.GetLayerValueFromID(
                    renderer.SortingLayerID);
                int sortingOrder = renderer.SortingOrder;
                float depth = candidate.transform.position.z;
                if (best == null || IsHigherVisualPriority(
                        sortingLayer,
                        sortingOrder,
                        depth,
                        index,
                        bestSortingLayer,
                        bestSortingOrder,
                        bestDepth,
                        bestSourceIndex))
                {
                    best = candidate;
                    bestSortingLayer = sortingLayer;
                    bestSortingOrder = sortingOrder;
                    bestDepth = depth;
                    bestSourceIndex = index;
                }
            }
            return best;
        }

        internal static bool OverlapsDropperGeometry(
            DrawableElement drawable,
            Vector2 worldPoint)
        {
            Collider2D collider = GetDropperCollider(drawable);
            if (collider == null)
            {
                return false;
            }

            Vector2 localPoint =
                (Vector2)collider.transform.InverseTransformPoint(
                    worldPoint) - collider.offset;
            if (collider is EdgeCollider2D edge)
            {
                return IsPointNearPolyline(
                    localPoint,
                    edge.points,
                    edge.edgeRadius);
            }
            if (collider is PolygonCollider2D polygon)
            {
                return IsPointInPolygonCollider(
                    localPoint,
                    polygon);
            }
            if (collider is CircleCollider2D circle)
            {
                return IsPointInCircle(
                    localPoint,
                    circle.radius);
            }
            return false;
        }

        private static Collider2D GetDropperCollider(
            DrawableElement drawable)
        {
            if (drawable is DrawableLine)
            {
                return DrawableLineHoverCollider?.GetValue(drawable)
                    as EdgeCollider2D;
            }
            if (drawable is DrawableShape)
            {
                return DrawableShapeHoverCollider?.GetValue(drawable)
                    as PolygonCollider2D;
            }
            if (drawable is DrawableDisc)
            {
                return DrawableDiscHoverCollider?.GetValue(drawable)
                    as CircleCollider2D;
            }
            return null;
        }

        private static bool IsPointInPolygonCollider(
            Vector2 point,
            PolygonCollider2D collider)
        {
            bool isInside = false;
            for (int pathIndex = 0;
                 pathIndex < collider.pathCount;
                 ++pathIndex)
            {
                Vector2[] path = collider.GetPath(pathIndex);
                if (IsPointOnPolygonBoundary(point, path))
                {
                    return true;
                }
                if (IsPointInPolygon(point, path))
                {
                    isInside = !isInside;
                }
            }
            return isInside;
        }

        internal static bool IsPointNearPolyline(
            Vector2 point,
            IList<Vector2> points,
            float radius)
        {
            if (points == null || points.Count == 0 || radius < 0f)
            {
                return false;
            }
            float radiusSquared = radius * radius;
            if (points.Count == 1)
            {
                return (point - points[0]).sqrMagnitude <=
                    radiusSquared;
            }
            for (int index = 1; index < points.Count; ++index)
            {
                if (DistanceSquaredToSegment(
                        point,
                        points[index - 1],
                        points[index]) <= radiusSquared)
                {
                    return true;
                }
            }
            return false;
        }

        internal static bool IsPointInPolygon(
            Vector2 point,
            IList<Vector2> points)
        {
            if (points == null || points.Count < 3)
            {
                return false;
            }
            bool isInside = false;
            int previous = points.Count - 1;
            for (int current = 0;
                 current < points.Count;
                 previous = current++)
            {
                Vector2 currentPoint = points[current];
                Vector2 previousPoint = points[previous];
                bool crosses =
                    (currentPoint.y > point.y) !=
                    (previousPoint.y > point.y);
                if (crosses &&
                    point.x <
                        (previousPoint.x - currentPoint.x) *
                        (point.y - currentPoint.y) /
                        (previousPoint.y - currentPoint.y) +
                        currentPoint.x)
                {
                    isInside = !isInside;
                }
            }
            return isInside;
        }

        internal static bool IsPointInCircle(
            Vector2 point,
            float radius)
        {
            return radius >= 0f &&
                point.sqrMagnitude <= radius * radius;
        }

        private static bool IsPointOnPolygonBoundary(
            Vector2 point,
            IList<Vector2> points)
        {
            if (points == null || points.Count < 2)
            {
                return false;
            }
            const float ConBoundaryToleranceSquared = 0.00000001f;
            int previous = points.Count - 1;
            for (int current = 0;
                 current < points.Count;
                 previous = current++)
            {
                if (DistanceSquaredToSegment(
                        point,
                        points[previous],
                        points[current]) <=
                    ConBoundaryToleranceSquared)
                {
                    return true;
                }
            }
            return false;
        }

        private static float DistanceSquaredToSegment(
            Vector2 point,
            Vector2 start,
            Vector2 end)
        {
            Vector2 segment = end - start;
            float lengthSquared = segment.sqrMagnitude;
            if (lengthSquared <= Mathf.Epsilon)
            {
                return (point - start).sqrMagnitude;
            }
            float amount = Mathf.Clamp01(
                Vector2.Dot(point - start, segment) /
                lengthSquared);
            Vector2 closest = start + segment * amount;
            return (point - closest).sqrMagnitude;
        }

        internal static bool IsHigherVisualPriority(
            int candidateSortingLayer,
            int candidateSortingOrder,
            float candidateDepth,
            int candidateSourceIndex,
            int currentSortingLayer,
            int currentSortingOrder,
            float currentDepth,
            int currentSourceIndex)
        {
            if (candidateSortingLayer != currentSortingLayer)
            {
                return candidateSortingLayer > currentSortingLayer;
            }
            if (candidateSortingOrder != currentSortingOrder)
            {
                return candidateSortingOrder > currentSortingOrder;
            }
            if (candidateDepth != currentDepth)
            {
                return candidateDepth < currentDepth;
            }
            return candidateSourceIndex > currentSourceIndex;
        }

        internal static bool IsDrawablePickable(
            bool exists,
            bool isDeleted,
            bool isActive,
            bool hasDropper,
            bool overlaps)
        {
            return exists && !isDeleted && isActive && hasDropper && overlaps;
        }

        internal static bool ShouldUseOptimizedDropperTransition(
            int currentTool,
            int requestedTool,
            bool ownsCurrentDropper)
        {
            int brush = (int)DrawModule.DrawTool.Brush;
            int dropper = (int)DrawModule.DrawTool.Dropper;
            return requestedTool == dropper
                ? currentTool != dropper || ownsCurrentDropper
                : currentTool == dropper &&
                    requestedTool == brush &&
                    ownsCurrentDropper;
        }

        internal static bool ShouldApplyNativePick(
            bool isDropperActive,
            bool isPixelArt,
            bool isPointerOverSurface,
            bool hasPickColor)
        {
            return isDropperActive &&
                !isPixelArt &&
                isPointerOverSurface &&
                hasPickColor;
        }

        internal static bool ShouldSuppressNativePick(
            int handledFrame,
            int currentFrame)
        {
            return handledFrame == currentFrame;
        }

        private static bool TryResolveEmptyPickColor(
            DrawModule drawModule,
            int emptyFallback,
            out Color color)
        {
            color = default;
            if (emptyFallback == 1)
            {
                color = Color.white;
                return true;
            }
            if (emptyFallback != 0 || drawModule == null)
            {
                return false;
            }

            object background =
                DrawModuleBackgroundColor?.GetValue(drawModule);
            if (background is Color backgroundColor)
            {
                color = backgroundColor;
                return true;
            }
            return false;
        }

        internal static int PackRgb(Color color)
        {
            int red = Mathf.Clamp(Mathf.RoundToInt(color.r * 255f), 0, 255);
            int green = Mathf.Clamp(Mathf.RoundToInt(color.g * 255f), 0, 255);
            int blue = Mathf.Clamp(Mathf.RoundToInt(color.b * 255f), 0, 255);
            return (red << 16) | (green << 8) | blue;
        }
    }
}
