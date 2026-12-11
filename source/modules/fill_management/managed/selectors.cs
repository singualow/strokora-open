using System.Collections.Generic;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class FillBridge
    {
        private static int _priorHistoryIndex;
        private static readonly FieldInfo MultiLines = ReflectionHelper.FindField(typeof(LineMultiEraser),
            "CurrentLines", typeof(List<(DrawableElement, Vector2[])>));
        private static readonly FieldInfo MultiMarked = ReflectionHelper.FindField(typeof(LineMultiEraser),
            "CurrentlyMarked", typeof(HashSet<DrawableElement>));

        internal static void ReleaseActiveSelectors(DrawModule module)
        {
            bool fill = module.ActiveDrawTool == DrawModule.DrawTool.Fill;
            if (!fill && module.ActiveDrawTool != DrawModule.DrawTool.Eraser) return;
            var elements = DrawingEditCoordinator.Elements(module);
            if (elements == null) return;
            for (int i = elements.Count - 1; i >= 0; --i) {
                var element = elements[i];
                if (element == null) continue;
                if (fill) element.LineFillable?.SetLineSelectActive(false);
                else if (element.LineErase != null && element.LineErase.enabled)
                    element.LineErase.SetLineSelectActive(false);
            }
        }

        public static void ToolTransition(DrawModule module, int tool, bool force)
        {
            if ((force || tool != (int)DrawModule.DrawTool.Eraser) && module != null &&
                module.ActiveDrawTool == DrawModule.DrawTool.Eraser && !GlobalVars.IsMobile &&
                IsFillSupported(module) && VirtualLayer?.Invoke(module) == null)
                ReleaseActiveSelectors(module);
        }

        public static void ToolHistory(DrawModule module, bool after)
        {
            if (module == null || module.UndoSystem == null || GlobalVars.IsMobile || !IsFillSupported(module)) return;
            var tool = module.ActiveDrawTool;
            if (tool != DrawModule.DrawTool.Fill && tool != DrawModule.DrawTool.Eraser &&
                tool != DrawModule.DrawTool.MultiEraser && tool != DrawModule.DrawTool.Dropper) return;
            if (VirtualLayer?.Invoke(module) == 0 ||
                (tool == DrawModule.DrawTool.Dropper && DropperBridge.OwnsDropper(module))) return;
            if (!after) {
                _priorHistoryIndex = DrawingEditCoordinator.HistoryIndex(module);
                if (tool == DrawModule.DrawTool.Fill) {
                    foreach (var selector in SelectiveFillableLine.SelectiveFillableLines)
                        if (selector != null && ReferenceEquals(FillSelectorModule.GetValue(selector), module) &&
                            (bool)FillSelectorHover.GetValue(selector)) selector.OnPointerExit();
                    CanvasFillSelection.InvalidatePointer();
                }
                else if (tool == DrawModule.DrawTool.MultiEraser) {
                    var hub = DrawingEditCoordinator.ToolHub.GetValue(module) as DrawingToolHub;
                    if (hub?.LineMultiEraser != null && MultiMarked.GetValue(hub.LineMultiEraser) is HashSet<DrawableElement> marked) {
                        foreach (var element in marked)
                            if (element != null) element.Highlight.Unhighlight();
                        marked.Clear();
                    }
                }
                return;
            }
            if (_priorHistoryIndex == DrawingEditCoordinator.HistoryIndex(module)) return;
            if (tool == DrawModule.DrawTool.MultiEraser) {
                var hub = DrawingEditCoordinator.ToolHub.GetValue(module) as DrawingToolHub;
                var eraser = hub?.LineMultiEraser;
                if (eraser != null && MultiLines.GetValue(eraser) is List<(DrawableElement, Vector2[])> lines) {
                    var owned = module.GetMyDrawnElements();
                    bool weight = module.SpecialMode == GameSpecialMode.Weight;
                    var retained = new Dictionary<DrawableElement, Vector2[]>(weight ? 0 : lines.Count);
                    if (!weight)
                        foreach (var entry in lines)
                            if (entry.Item1 != null) retained[entry.Item1] = entry.Item2;
                    lines.Clear();
                    foreach (var element in owned) {
                        if (!retained.TryGetValue(element, out var points)) {
                            points = element.GetRawPoints();
                            if (weight && element.DrawType != DrawElementT.Disc)
                                for (int i = 0; i < points.Length; ++i) points[i] = points[i].ShiftByTransform(element.transform);
                        }
                        lines.Add((element, points));
                    }
                }
                return;
            }
            var targets = tool == DrawModule.DrawTool.Dropper && module is LobbyDrawModule room
                ? room.GetAllUnhiddenDrawablesInSelectedLayer() : module.GetMyDrawnElements();
            foreach (var element in targets) {
                if (element == null || !element.gameObject.activeInHierarchy) continue;
                if (tool == DrawModule.DrawTool.Fill) {
                    var selector = element.LineFillable;
                    if (selector == null) continue;
                    selector.SetLineSelectActive(true);
                } else if (tool == DrawModule.DrawTool.Dropper) {
                    element.LineDropperable?.SetLineSelectActive(true);
                } else if (element.LineErase != null && !element.LineErase.enabled) {
                    element.LineErase.SetLineSelectActive(true);
                }
            }
            CanvasFillSelection.InvalidatePointer();
            DrawingEditCoordinator.Touch(module);
        }
    }
}
