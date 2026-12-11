using System.Runtime.CompilerServices;
using System.Threading;

namespace Strokora.GameBridge
{
    internal static class FillOrigins
    {
        private sealed class Fill { }
        private static ConditionalWeakTable<DrawableElement, Fill> _fills = new ConditionalWeakTable<DrawableElement, Fill>();

        internal static void Mark(DrawableElement drawable)
        {
            DrawingEditCoordinator.CheckThread();
            if (drawable != null) _fills.GetValue(drawable, _ => new Fill());
        }

        internal static bool Contains(DrawableElement drawable) =>
            drawable != null && _fills.TryGetValue(drawable, out _);

        internal static void Reset() =>
            Interlocked.Exchange(ref _fills, new ConditionalWeakTable<DrawableElement, Fill>());
    }
}
