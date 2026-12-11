using System;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Reflection;
using System.Threading;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class DrawingEditCoordinator
    {
        internal static readonly FieldInfo Created = ReflectionHelper.FindField(typeof(DrawModule), "CreatedDrawablesByMe", typeof(global::System.Collections.ObjectModel.ObservableCollection<DrawableElement>));
        internal static readonly FieldInfo Line = ReflectionHelper.FindField(typeof(DrawModule), "LineInProgress", typeof(DrawableLine));
        internal static readonly FieldInfo Shape = ReflectionHelper.FindField(typeof(DrawModule), "ShapeInProgress", typeof(DrawableShape));
        internal static readonly FieldInfo ToolHub = ReflectionHelper.FindField(typeof(DrawModule), "DrawingToolHub", typeof(DrawingToolHub));
        internal static readonly FieldInfo SortType = ReflectionHelper.FindField(typeof(DrawModule), "SortingLayerForSpawnLines", typeof(DrawHelpers.SortLayerType));
        internal static readonly PropertyInfo Owner = ReflectionHelper.FindProperty(typeof(DrawModule), "LocalPlayfabId", typeof(string));
        private static readonly PropertyInfo Parent = ReflectionHelper.FindProperty(typeof(DrawModule), "LineParent", typeof(RectTransform));
        private static readonly Func<DrawModule, RectTransform> ReadParent =
            (Func<DrawModule, RectTransform>)Parent.GetGetMethod(true).CreateDelegate(typeof(Func<DrawModule, RectTransform>));
        internal static readonly Action<DrawModule, RectTransform> SetLineParent =
            (Action<DrawModule, RectTransform>)Parent.GetSetMethod(true).CreateDelegate(typeof(Action<DrawModule, RectTransform>));
        internal static RectTransform GetLineParent(this DrawModule module) => ReadParent(module);
        private static readonly FieldInfo LobbyDrawingUi = ReflectionHelper.FindField(typeof(LobbyDrawModule), "DrawingUI", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo UndoIndex = ReflectionHelper.FindField(typeof(UndoSystem), "undoIndex", typeof(global::System.Int32));
        internal static int HistoryIndex(DrawModule module) => UndoIndex == null ? -1 : (int)UndoIndex.GetValue(module.UndoSystem);
        private static readonly FieldInfo SketchbookDrawing = ReflectionHelper.FindField(typeof(SketchbookDrawModule), "_currentDrawing", typeof(SavedDrawing));
        private static readonly FieldInfo Background = ReflectionHelper.FindField(typeof(DrawModule), "BGAndTipExColor", typeof(global::UnityEngine.Color));
        private static DrawModule _module;
        private static object _surface, _undo, _parent, _documentOwner;
        private static ObservableCollection<DrawableElement> _elements;
        private static int _thread, _undoIndex, _drawingId, _background;
        private static uint _version;
        private static long _generation, _contentRevision, _drawableRevision;
        private static object _operation;
        internal static bool IsBusy => _operation != null;
        internal static long Generation => _generation;
        internal static long ContentRevision => _contentRevision;
        internal static long DrawableRevision => _drawableRevision;
        internal static bool IsFaulted { get; private set; }
        internal static DrawModule Module => _module;

        internal static void CheckThread()
        {
            int current = Thread.CurrentThread.ManagedThreadId;
            if (_thread == 0) _thread = current;
            if (_thread != current) throw new InvalidOperationException("Drawing objects belong to the game window thread.");
        }
        internal static ObservableCollection<DrawableElement> Elements(DrawModule module) => Created?.GetValue(module) as ObservableCollection<DrawableElement>;
        internal static int ReadBackground(DrawModule module)
        {
            if (module?.DrawSurface == null || Background == null) return 0xffffff;
            Color32 color = (Color)Background.GetValue(module);
            return color.r << 16 | color.g << 8 | color.b;
        }
        internal static bool TryComicDrawing(DrawModule module, out int id)
        {
            id = 0;
            var player = ComicDGPlayer.ComicLocalPlayer;
            var round = ComicRoundManager.Instance;
            return module is ComicDrawModule comic && comic != null && !comic.HasSubmitted &&
                comic.isActiveAndEnabled && comic.CanDraw() && ReferenceEquals(module, DrawModule.DrawModuleInstance) &&
                player != null && ReferenceEquals(player.DrawModule, comic) && round?.SyncedState != null &&
                round.SyncedState.RoundPhase == ComicModeRoundPhase.Drawing && round.SyncController != null &&
                player.TryGenDrawingId(out id);
        }
        internal static LineInformation CaptureLine(DrawModule module, DrawableElement drawable) =>
            module is ComicDrawModule ? drawable.ToComicLineInformation(module.GetLineParent()) :
                drawable.ToLineInformation(module.SpecialMode == GameSpecialMode.Weight, true);
        internal static bool IsActive(DrawModule module)
        {
            if (module == null || !module.isActiveAndEnabled || module.HasSubmitted) return false;
            if (module is ComicDrawModule) return TryComicDrawing(module, out _);
            if (module is LobbyDrawModule) {
                var drawingUi = LobbyDrawingUi?.GetValue(module) as GameObject;
                return drawingUi != null && drawingUi.activeInHierarchy;
            }
            if (module is SyncDrawModule) {
                var player = SyncDGPlayer.SyncLocalPlayer;
                var round = SyncRoundManager.Instance;
                return player != null && ReferenceEquals(player.DrawModule, module) &&
                    round?.SyncedState != null && round.SyncController != null &&
                    round.SyncedState.RoundPhase == SyncModeRoundPhase.Drawing && player.IsActivePlayer;
            }
            return true;
        }
        internal static bool Observe(DrawModule module)
        {
            CheckThread();
            if (!IsActive(module) || module.IsPixelArt) return false;
            var elements = Elements(module);
            if (elements == null || module.GetLineParent() == null || module.DrawSurface == null || module.UndoSystem == null) return false;
            object documentOwner = null; int drawingId = 0; uint version = 0;
            if (module is ChainDrawModule) {
                var player = ChainDGPlayer.ChainLocalPlayer;
                if (player == null || !ReferenceEquals(player.DrawModule, module) || !player.TryGenDrawingId(out drawingId)) return false;
                documentOwner = player.SyncController; version = DrawingContainer.LastVersion;
            } else if (module is SyncDrawModule) {
                var player = SyncDGPlayer.SyncLocalPlayer;
                var round = SyncRoundManager.Instance;
                if (player == null || !ReferenceEquals(player.DrawModule, module) || round?.SyncedState == null || round.SyncController == null ||
                    round.SyncedState.RoundPhase != SyncModeRoundPhase.Drawing || !player.IsActivePlayer ||
                    !player.TryGenDrawingId(out drawingId)) return false;
                documentOwner = round.SyncController;
            } else if (module is ComicDrawModule) {
                if (!TryComicDrawing(module, out drawingId)) return false;
                documentOwner = ComicRoundManager.Instance.SyncController;
            } else if (module is SketchbookDrawModule) {
                documentOwner = SketchbookDrawing?.GetValue(module);
                if (documentOwner == null) return false;
            } else if (module is LobbyDrawModule) documentOwner = LobbyManager.Instance?.SyncController;
            bool changed = !ReferenceEquals(module, _module) || !ReferenceEquals(module.DrawSurface, _surface) ||
                !ReferenceEquals(module.UndoSystem, _undo) || !ReferenceEquals(elements, _elements) ||
                !ReferenceEquals(documentOwner, _documentOwner) || drawingId != _drawingId || version != _version ||
                module is ComicDrawModule && !ReferenceEquals(_parent, module.GetLineParent());
            if (changed) {
                if (IsBusy) return false;
                if (_elements != null) _elements.CollectionChanged -= Changed;
                _module = module; _surface = module.DrawSurface; _undo = module.UndoSystem; _elements = elements;
                _documentOwner = documentOwner; _drawingId = drawingId; _version = version;
                _elements.CollectionChanged += Changed; ++_generation; ++_contentRevision; ++_drawableRevision; IsFaulted = false;
            }
            int index = HistoryIndex(module);
            int background = ReadBackground(module);
            if (_undoIndex != index) ++_drawableRevision;
            if (_undoIndex != index || _background != background || !ReferenceEquals(_parent, module.GetLineParent())) {
                _undoIndex = index; _background = background; _parent = module.GetLineParent(); ++_contentRevision;
            }
            return true;
        }
        private static void Changed(object sender, NotifyCollectionChangedEventArgs args) { CheckThread(); ++_contentRevision; ++_drawableRevision; }
        internal static void Touch(DrawModule module, bool drawablesChanged = true) {
            CheckThread();
            if (!ReferenceEquals(module, _module)) return;
            ++_contentRevision;
            if (drawablesChanged) ++_drawableRevision;
        }
        internal static void Fault(DrawModule module)
        {
            CheckThread();
            if (!ReferenceEquals(module, _module)) return;
            IsFaulted = true;
            if (_operation is EditLease lease) lease.Failed = true;
            ++_contentRevision;
        }
        internal static IDisposable TryEnter(DrawModule module) => Acquire(module, false);
        internal static EditLease TryReplace(DrawModule module) => Acquire(module, true);
        private static EditLease Acquire(DrawModule module, bool replacement)
        {
            if (!Observe(module) || IsBusy || (IsFaulted && !replacement)) return null;
            var lease = new EditLease(replacement); _operation = lease; return lease;
        }
        internal sealed class EditLease : IDisposable
        {
            private readonly bool _replacement;
            internal bool Failed;
            internal EditLease(bool replacement) { _replacement = replacement; }
            internal void CompleteReplacement()
            {
                CheckThread();
                if (!_replacement || !ReferenceEquals(_operation, this) || Failed)
                    throw new InvalidOperationException("画布替换未完整完成");
                IsFaulted = false;
            }
            public void Dispose() { CheckThread(); if (ReferenceEquals(_operation, this)) _operation = null; }
        }
        internal static void Reset()
        {
            CheckThread();
            if (IsBusy) throw new InvalidOperationException("Drawing operation is still active.");
            if (_elements != null) _elements.CollectionChanged -= Changed;
            _elements = null; _module = null; _surface = _undo = _parent = _documentOwner = null;
            IsFaulted = false; ++_generation; ++_contentRevision; ++_drawableRevision;
        }
    }
}
