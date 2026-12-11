using System;
using System.Collections.Generic;
using System.Reflection;

namespace Strokora.GameBridge
{
    internal static partial class LassoEraseBridge
    {
        private static readonly MethodInfo SendDelete = ReflectionHelper.FindMethod(typeof(DrawModule), "ForwardLineDelete", typeof(void), new[] {typeof(int)});
        private static readonly MethodInfo ImageChanged = ReflectionHelper.FindMethod(typeof(DrawModule), "OnImageChanged", typeof(void), Type.EmptyTypes);
        private static DrawModule _batchOwner;
        private static bool _batchFailed;
        private static UndoSystem _batchHistory;
        private static PressureBridge.MultiUndo _batchUndo;

        public static bool EraseBatchItem(DrawModule module, DrawableElement item)
        {
            if (_batchOwner == null || !ReferenceEquals(module, _batchOwner)) return false;
            if (_batchFailed) return true;
            try {
                ++DrawModuleAccoladeTracker.NrOfErases;
                module.ToolSounds.PlayEraserSound();
                var history = module.UndoSystem;
                if (!ReferenceEquals(history, _batchHistory)) throw new InvalidOperationException("Lasso undo history changed.");
                var undo = history.CreateUndoEraseElement(item);
                if (_batchUndo == null) {
                    var group = new PressureBridge.MultiUndo();
                    group.Events.Add(undo);
                    PressureBridge.StoreGroupedUndo(history, group);
                    _batchUndo = group;
                } else {
                    _batchUndo.Events.Add(undo);
                }
                item.MarkAsDeleted(true);
                ImageChanged.Invoke(module, null);
                SendDelete.Invoke(module, new object[] {item.Ident});
            } catch {
                _batchFailed = true;
                throw;
            }
            return true;
        }

        internal static void DeleteSelected(DrawModule module, List<DrawableElement> selected, long generation)
        {
            if (selected.Count == 0 || _batchOwner != null) return;
            _batchFailed = false;
            _batchHistory = module.UndoSystem;
            _batchOwner = module;
            try {
                foreach (var item in selected) {
                    if (!ReferenceEquals(module, DrawModule.DrawModuleInstance) || generation != DrawingEditCoordinator.Generation) break;
                    if (item != null && !item.IsMarkedAsDeleted) module.TrackLineDeleteAndForward(item);
                    if (_batchFailed) break;
                }
            } finally {
                _batchOwner = null;
                _batchUndo = null;
                _batchHistory = null;
                if (module != null && ReferenceEquals(module, DrawModule.DrawModuleInstance)) {
                    VirtualBoard.History(module);
                    (DrawingEditCoordinator.ToolHub.GetValue(module) as DrawingToolHub)?.SetEraseButtons(module.HasOwnLines);
                }
            }
        }
    }
}
