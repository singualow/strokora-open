using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Text;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static class LayerCanvas
    {
        internal static void ClearEntire(DrawModule module, bool sync = true)
        {
            if (module is ComicDrawModule) {
                var owned = DrawingEditCoordinator.Elements(module);
                if (sync && DrawingEditCoordinator.TryComicDrawing(module, out int drawing)) {
                    var player = ComicDGPlayer.ComicLocalPlayer;
                    var published = DrawingContainerLookup.Instance?.GetDrawing(drawing)?.Lines;
                    var ids = new HashSet<int>(owned.Where(stroke => stroke != null && !stroke.IsMarkedAsDeleted)
                        .Select(stroke => stroke.Ident));
                    if (published != null)
                        foreach (var line in published)
                            if (line != null && !line.IsSpechbubble) ids.Add(line.Ident);
                    foreach (int id in ids) player.DrawCallDeletePrecise(id);
                }
                foreach (var stroke in owned.ToArray()) {
                    if (stroke == null) continue;
                    stroke.gameObject.SetActive(false);
                    UnityEngine.Object.Destroy(stroke.gameObject);
                }
                owned.Clear();
                ResetDrawingHistory(module);
            } else {
                module.ExecuteClearRequestFromUser(DrawingToolTrigger.System, sync);
                module.ClearCanvas();
                module.UndoSystem.Reset();
            }
            DrawingEditCoordinator.Line.SetValue(module, null);
            DrawingEditCoordinator.Shape.SetValue(module, null);
            module.HasHandledPointerUpEvent = true;
        }
        private static readonly System.Reflection.FieldInfo HistoryEvents = ReflectionHelper.FindField(
            typeof(UndoSystem), "undoEventList", typeof(List<IUndo>));
        private static readonly System.Reflection.FieldInfo HistoryCursor = ReflectionHelper.FindField(
            typeof(UndoSystem), "undoIndex", typeof(int));
        internal static void ResetDrawingHistory(DrawModule module)
        {
            if (!(module is ComicDrawModule)) { module.UndoSystem.Reset(); return; }
            var history = module.UndoSystem;
            var events = (List<IUndo>)HistoryEvents.GetValue(history);
            int cursor = (int)HistoryCursor.GetValue(history);
            int retainedCursor = -1;
            for (int i = 0; i <= cursor; ++i)
                if (IsBubbleEdit(events[i])) ++retainedCursor;
            events.RemoveAll(item => !IsBubbleEdit(item));
            HistoryCursor.SetValue(history, retainedCursor);
        }
        internal static bool IsBubbleEdit(IUndo item) => item != null &&
            item.GetType().Assembly == typeof(UndoSystem).Assembly &&
            item.GetType().Name.StartsWith("UndoSyncedComicBubble",StringComparison.Ordinal);
        internal const int ReplayBatchSize = 64;
        internal static IEnumerable<string> ReplayInSlices(int total, Func<bool> current, Action<int> restoreElement,
                                                           int endPercent = 95)
        {
            var timer = Stopwatch.StartNew();
            int inSlice = 0;
            for (int index = 0; index < total; ++index)
            {
                if (!current()) throw new InvalidOperationException("恢复图元期间画布已变化");
                restoreElement(index);
                if (++inSlice < ReplayBatchSize && timer.ElapsedMilliseconds < 4) continue;
                long generation = DrawingEditCoordinator.Generation, revision = DrawingEditCoordinator.ContentRevision;
                yield return $"WAIT:{35 + (index + 1) * (endPercent - 35) / total}|正在恢复图元 {index + 1}/{total}";
                if (!current() || !DrawingEditCoordinator.Observe(DrawModule.DrawModuleInstance) || DrawingEditCoordinator.Generation != generation || DrawingEditCoordinator.ContentRevision != revision)
                    throw new InvalidOperationException("恢复佳作期间画布已变化");
                inSlice = 0;
                timer.Restart();
            }
        }
    }
}
