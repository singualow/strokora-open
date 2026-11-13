namespace Strokora.GameBridge
{
    internal static partial class FillBridge
    {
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
    }
}
