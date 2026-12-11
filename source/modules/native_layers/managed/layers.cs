using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class NativeLayerBridge
    {
        private static readonly PropertyInfo SelectedLayer = ReflectionHelper.FindProperty(typeof(DrawModule), "SelectedLayer", typeof(int));
        private static readonly MethodInfo FinishLine = ReflectionHelper.FindMethod(
            typeof(DrawModule), "FinishLine", typeof(void), new[] { typeof(bool) });
        public static bool FinishReleasedMouseStroke()
        {
            var module = DrawModule.DrawModuleInstance;
            if (module == null || !module.isActiveAndEnabled || module.IsPixelArt || module.HasHandledPointerUpEvent)
                return true;
            var line = DrawingEditCoordinator.Line.GetValue(module) as DrawableLine;
            if (line == null) return true;
            FinishLine.Invoke(module, new object[] { false });
            var current = DrawingEditCoordinator.Line.GetValue(module) as DrawableLine;
            if (ReferenceEquals(current, line)) return false;
            if (current == null) module.HasHandledPointerUpEvent = true;
            return true;
        }
        private static readonly MethodInfo ForwardDelete = ReflectionHelper.FindMethod(
            typeof(DrawModule), "ForwardLineDelete", typeof(void), new[] { typeof(int) });
        private static readonly FieldInfo HubModule = ReflectionHelper.FindField(typeof(LayerToolHub), "DrawModule", typeof(LayerDrawModule));
        private static readonly FieldInfo HubButtons = ReflectionHelper.FindField(typeof(LayerToolHub), "LayerButtons", typeof(LayerButton_Simple[]));
        private static readonly FieldInfo DrawingToolHubField = DrawingEditCoordinator.ToolHub;
        private static readonly FieldInfo SyncMessageLimit = ReflectionHelper.FindField(typeof(SyncController), "MaxMessageSize", typeof(int), true);
        private static readonly FieldInfo PauseButtonField = ReflectionHelper.FindField(typeof(GamePause), "PauseButton", typeof(global::UnityEngine.GameObject));
        private static readonly FieldInfo ChainHeaderAnimationField = ReflectionHelper.FindField(typeof(BubblePopper), "bubbleAnim", typeof(global::UnityEngine.Animator));
        private static readonly Vector3[] UiCorners = new Vector3[4];
        private static readonly List<ChainBubble> VisibleChainBubbles = new List<ChainBubble>();
        private static DrawModule _module;
        private static int _drawingId;
        private static readonly HashSet<DrawableElement> HiddenDrawables = new HashSet<DrawableElement>();
        private static readonly HashSet<int> HiddenSyncIds = new HashSet<int>();
        private static readonly HashSet<int> ChainRestoreIds = new HashSet<int>();
        private static LayerToolHub _hub;
        private static LayerButton_Simple[] _buttons;
        private static readonly bool[] Visible = {true, true, true};
        private static long _generation, _revision = 1, _operationSequence;
        private static int _selected = 1;
        private static int _defaultLayer = 1;
        internal static int DefaultLayerId => _defaultLayer + 1;
        private static bool _changing;
        private static string _status = "";
        private static long _statusDrawableRevision;
        private static long _countedGeneration, _countedDrawableRevision;
        private static readonly int[] DrawableCounts = new int[3];
        private sealed class ClearOperation
        {
            internal long Id, Generation;
            internal int Layer;
            internal bool Sync;
            internal DrawModule Module;
            internal List<DrawableElement> Elements;
            internal IDisposable Lease;
        }
        private static ClearOperation _clear;

        public static bool BindingsReady() => SelectedLayer?.GetSetMethod(true) != null && HubModule != null && HubButtons != null &&
            DrawingEditCoordinator.Created != null && DrawingEditCoordinator.SortType != null &&
            DrawingEditCoordinator.Line != null && DrawingEditCoordinator.Shape != null && SyncMessageLimit != null && ForwardDelete != null && FinishLine != null;
        public static bool IsSupported(DrawModule module) => module != null && !module.IsPixelArt &&
            (module is ChainDrawModule || module is ComicDrawModule || module is SyncDrawModule || module is SketchbookDrawModule || module is LobbyDrawModule);
        public static bool IsChainModule(DrawModule module) => module is ChainDrawModule;
        public static bool UsesPreciseClear(DrawModule module) => module is ChainDrawModule || module is ComicDrawModule || module is SyncDrawModule;
        internal static bool IsVisible(int nativeLayer) => nativeLayer >= 0 && nativeLayer < 3 && Visible[nativeLayer];
        private static int? _temporaryPenLayer;
        internal static int PenInputLayer(DrawModule module)
        {
            if (!ReferenceEquals(module, _module)) return module.SelectedLayer + 1;
            int layer = _temporaryPenLayer ?? module.SelectedLayer;
            return layer >= 0 && layer < 3 && (_hub != null ? _hub.GetLayerVisible(layer) : Visible[layer])
                ? layer + 1 : 0;
        }
        internal static bool Ensure(DrawModule module)
        {
            DrawingEditCoordinator.CheckThread();
            if (!IsSupported(module) || !DrawingEditCoordinator.Observe(module)) return false;
            long generation = DrawingEditCoordinator.Generation;
            if (!ReferenceEquals(_module, module) || _generation != generation) {
                if (_changing || _clear != null) return false;
                int drawingId = 0;
                if (module is ChainDrawModule && !ChainDGPlayer.ChainLocalPlayer.TryGenDrawingId(out drawingId)) return false;
                if (module is SyncDrawModule && !SyncDGPlayer.SyncLocalPlayer.TryGenDrawingId(out drawingId)) return false;
                if (module is ComicDrawModule && !DrawingEditCoordinator.TryComicDrawing(module, out drawingId)) return false;
                bool resetSelection = !ReferenceEquals(_module, module) ||
                    module is ComicDrawModule || UsesPreciseClear(module) && _drawingId != drawingId;
                using var selection = resetSelection ? DrawingEditCoordinator.TryEnter(module) : null;
                if (resetSelection && selection == null) return false;
                if (resetSelection) RestoreHiddenDrawables();
                _module = module; _generation = generation; ++_revision; _status = "";
                _drawingId = drawingId;
                _hub = null; _buttons = null;
                if (resetSelection) for (int i = 0; i < 3; ++i) Visible[i] = true;
                if (module is LayerDrawModule native) {
                    if (native.TotalLayers != 3) { _module = null; return false; }
                    foreach (var hub in module.GetComponentsInChildren<LayerToolHub>(true)) {
                        if (!ReferenceEquals(HubModule.GetValue(hub), module)) continue;
                        if (_hub != null) { _module = null; throw new InvalidOperationException("Native layer controls are ambiguous."); }
                        _hub = hub;
                    }
                    _buttons = _hub == null ? null : HubButtons.GetValue(_hub) as LayerButton_Simple[];
                    if (_buttons == null || _buttons.Length != 3 || Array.Exists(_buttons, value => value == null)) { _module = null; return false; }
                }
                if (resetSelection) {
                    _changing = true;
                    try { Select(module, _defaultLayer); }
                    finally { _changing = false; }
                }
            }
            if (module.SelectedLayer < 0 || module.SelectedLayer > 2) return false;
            if (_selected != module.SelectedLayer) {
                _selected = module.SelectedLayer; ++_revision;
            }
            if (_hub != null) for (int i = 0; i < 3; ++i) {
                bool visible = _hub.GetLayerVisible(i);
                if (Visible[i] != visible) {
                    Visible[i] = visible; ++_revision; DrawingEditCoordinator.Touch(module, false);
                }
            }
            return true;
        }
        public static int Tick(DrawModule module, int defaultLayerId)
        {
            DrawingEditCoordinator.CheckThread();
            if (defaultLayerId < 1 || defaultLayerId > 3) return -1;
            _defaultLayer = defaultLayerId - 1;
            if (ReferenceEquals(module, null)) return 0;
            if (!IsSupported(module)) {
                if (ReferenceEquals(_module, module)) RestoreHiddenDrawables();
                return -1;
            }
            if (!DrawingEditCoordinator.IsActive(module)) {
                if (module is SyncDrawModule && !IsSameSyncDrawing(module, out _)) {
                    RestoreHiddenDrawables();
                    for (int i = 0; i < 3; ++i) if (!Visible[i]) { Visible[i] = true; ++_revision; }
                }
                return 2;
            }
            long previous = _generation;
            if (!Ensure(module)) return -1;
            if (DrawingEditCoordinator.IsFaulted) return 3;
            return previous != _generation ? 1 : 0;
        }
        public static long[] GetLayerDocumentSnapshot(DrawModule module)
        {
            if (!Ensure(module)) return null;
            long drawableRevision = DrawingEditCoordinator.DrawableRevision;
            if (_countedGeneration != _generation || _countedDrawableRevision != drawableRevision) {
                Array.Clear(DrawableCounts, 0, DrawableCounts.Length);
                foreach (var drawable in DrawingEditCoordinator.Elements(module)) {
                    if (drawable == null || drawable.IsMarkedAsDeleted) continue;
                    int layer = drawable.Layer;
                    if (layer >= 0 && layer < 3) ++DrawableCounts[layer];
                }
                _countedGeneration = _generation; _countedDrawableRevision = drawableRevision;
            }
            return new long[] {2, _generation, _revision, _selected + 1,
                1, Visible[0] ? 1 : 0, 2, Visible[1] ? 1 : 0, 3, Visible[2] ? 1 : 0,
                drawableRevision, DrawableCounts[0], DrawableCounts[1], DrawableCounts[2]};
        }
        public static void FinishComicShape(ShapeCreator creator, out int handled)
        {
            handled = 0;
            if (creator == null || creator.Finished || !(DrawModule.DrawModuleInstance is ComicDrawModule comic) ||
                !(DrawingEditCoordinator.Shape.GetValue(comic) is DrawableShape shape) || shape == null ||
                shape.ShapeCreator != creator || shape.OutlinePolyLine == null) return;

            var outline = shape.OutlinePolyLine.transform;
            var parent = creator.transform;
            if (outline.parent != parent) return;
            handled = 1;
            try {
                outline.SetParent(parent.parent, true);
                if (outline.parent == parent) throw new InvalidOperationException("Comic polygon outline could not be detached.");
                creator.FinishShape();
            } finally {
                if (outline != null) {
                    if (parent != null) outline.SetParent(parent, true);
                    else UnityEngine.Object.Destroy(outline.gameObject);
                }
            }
        }
        internal static void Select(DrawModule module, int layer)
        {
            if (!Ensure(module) || layer < 0 || layer > 2) throw new InvalidOperationException("Native layer context unavailable.");
            if (module.SelectedLayer == layer) return;
            if (_hub != null) {
                _buttons[layer].SelectLayer();
                if (module.SelectedLayer != layer) _hub.ForwardSelectLayer(layer);
            } else {
                var tool = module.ActiveDrawTool;
                module.ActivateTool(DrawModule.DrawTool.Brush, true);
                SelectedLayer.SetValue(module, layer);
                module.ActivateTool(tool);
                (DrawingToolHubField.GetValue(module) as DrawingToolHub)?.SetEraseButtons(module.HasOwnLines);
            }
            if (!ReferenceEquals(module, DrawModule.DrawModuleInstance) || module.SelectedLayer != layer)
                throw new InvalidOperationException("Native layer selection changed during publication.");
            _selected = layer; ++_revision; DrawingEditCoordinator.Touch(module, false);
        }
        internal static void SetVisible(DrawModule module, int layer, bool visible)
        {
            if (!Ensure(module) || layer < 0 || layer > 2) throw new InvalidOperationException("Native layer context unavailable.");
            if (Visible[layer] == visible) return;
            if (_hub != null) WithSelectedLayer(module, layer, _buttons[layer].ToggleVisibility);
            else {
                SyncDGPlayer syncPlayer = null;
                if (module is SyncDrawModule &&
                    (!IsSameSyncDrawing(module, out syncPlayer) ||
                     SyncRoundManager.Instance.SyncedState.RoundPhase != SyncModeRoundPhase.Drawing || !syncPlayer.IsActivePlayer))
                    throw new InvalidOperationException("Guessing visibility owner changed.");
                var chain = CurrentChainPlayer(module);
                var comic = module is ComicDrawModule ? ComicDGPlayer.ComicLocalPlayer : null;
                if (module is ChainDrawModule && chain == null)
                    throw new InvalidOperationException("接龙图层所属画布已变化");
                var restored = syncPlayer != null && visible ? new List<LineInformation>() : null;
                Visible[layer] = visible;
                foreach (var drawable in DrawingEditCoordinator.Elements(module))
                    if (drawable != null && drawable.Layer == layer) {
                        if (syncPlayer != null || chain != null || comic != null) {
                            if (visible) HiddenSyncIds.Remove(drawable.Ident); else HiddenSyncIds.Add(drawable.Ident);
                        }
                        bool restoreNetwork = (chain != null || comic != null) && visible && ChainRestoreIds.Remove(drawable.Ident);
                        if (drawable.IsMarkedAsDeleted) continue;
                        drawable.gameObject.SetActive(visible);
                        if (visible) HiddenDrawables.Remove(drawable); else HiddenDrawables.Add(drawable);
                        if (syncPlayer != null && visible && IsCompletedDrawable(module, drawable))
                            restored.Add(drawable.ToLineInformation(module.SpecialMode == GameSpecialMode.Weight));
                        if (restoreNetwork && IsCompletedDrawable(module, drawable)) {
                            if (chain != null) chain.DistributeDrawingPartial(drawable);
                            else comic.DistributeDrawingPartial(DrawingEditCoordinator.CaptureLine(module, drawable));
                        }
                    }
                if (restored != null) RestoreSyncDrawables(module, restored);
                if ((chain != null || comic != null) && !visible)
                    RemovePublishedLayer(chain != null ? chain.SyncController : ComicRoundManager.Instance.SyncController, layer, comic != null);
                if (syncPlayer != null && !visible) {
                    var drawing = DrawingContainerLookup.Instance.GetDrawing(_drawingId);
                    if (drawing?.Lines != null) {
                        var keep = new HashSet<int>();
                        var remove = new List<int>();
                        foreach (var line in drawing.Lines) {
                            if (HiddenSyncIds.Contains(line.Ident)) remove.Add(line.Ident);
                            else keep.Add(line.Ident);
                        }
                        if (remove.Count != 0) {
                            var message = new CommonGameModeMessages.CallDeleteBulk {
                                DrawingId = _drawingId, LineInfoIdsToKeep = keep };
                            int limit = MessageLimit;
                            bool fits = keep.Count * 11L + 32 < limit || DrawingPacketFits(message, limit);
                            var controller = SyncRoundManager.Instance.SyncController;
                            if (fits) controller.CallDeleteBulk(_drawingId, keep);
                            else foreach (int id in remove) controller.CallDeletePrecise(_drawingId, id);
                            DrawingContainerLookup.Instance.DrawingDeleteBulk(message);
                        }
                    }
                }
            }
            Visible[layer] = visible; ++_revision; DrawingEditCoordinator.Touch(module, false);
        }
        private static void WithSelectedLayer(DrawModule module, int layer, Action action)
        {
            int selected = module.SelectedLayer;
            if (selected == layer) { action(); return; }
            var previous = _temporaryPenLayer;
            _temporaryPenLayer ??= selected;
            try {
                Select(module, layer);
                try { action(); }
                finally {
                    if (module != null && ReferenceEquals(module, DrawModule.DrawModuleInstance) && module.SelectedLayer == layer)
                        Select(module, selected);
                }
            } finally { _temporaryPenLayer = previous; }
        }
        private static void RestoreSyncDrawables(DrawModule module, List<LineInformation> restored)
        {
            restored.RemoveAll(line => line?.Points == null || line.Points.Length == 0);
            if (restored.Count == 0) return;
            if (!IsSameSyncDrawing(module, out var player) || !player.IsActivePlayer ||
                SyncRoundManager.Instance.SyncedState.RoundPhase != SyncModeRoundPhase.Drawing)
                throw new InvalidOperationException("Guessing visibility owner changed.");
            var controller = SyncRoundManager.Instance.SyncController;
            var lookup = DrawingContainerLookup.Instance;
            var previous = lookup.GetDrawing(_drawingId);
            var lines = previous?.Lines == null ? new List<LineInformation>() : new List<LineInformation>(previous.Lines);
            var ids = new HashSet<int>();
            foreach (var line in lines) ids.Add(line.Ident);
            foreach (var line in restored) if (ids.Add(line.Ident)) lines.Add(line);
            lines.Sort((a, b) => a.Ident.CompareTo(b.Ident));
            uint version = ++DrawingContainer.LastVersion;
            lookup.Upsert(new VectorDrawingContainer {
                DrawingId = _drawingId, Version = version, Mode = DrawingContainer.RecordMode.Overwrite,
                IsPixelArt = false, FinalHash = previous?.FinalHash ?? 0, Lines = lines });
            foreach (var line in restored) {
                if (!IsSameSyncDrawing(module, out player) || !player.IsActivePlayer ||
                    !ReferenceEquals(controller, SyncRoundManager.Instance.SyncController) ||
                    SyncRoundManager.Instance.SyncedState.RoundPhase != SyncModeRoundPhase.Drawing)
                    throw new InvalidOperationException("Guessing drawing changed during visibility restoration.");
                controller.SendSingleLine(new CommonGameModeMessages.AddSingleLine {
                    DrawId = _drawingId, Version = version, Line = line }, includingSelf: false);
            }
        }
        public static int ApplyLayerCommand(DrawModule module, long generation, long revision, int kind, int layerId)
        {
            if (!Ensure(module)) return 4;
            if (generation != _generation || revision != _revision) return 3;
            if (layerId < 1 || layerId > 3 || (kind != 1 && kind != 3 && kind != 8)) return 2;
            using var edit = DrawingEditCoordinator.TryEnter(module);
            if (edit == null || _changing) return 6;
            _changing = true;
            try {
                if (kind == 1) Select(module, layerId - 1);
                else if (kind == 3) SetVisible(module, layerId - 1, !Visible[layerId - 1]);
                else {
                    WithSelectedLayer(module, layerId - 1, () => module.ExecuteClearRequestFromUser(DrawingToolTrigger.System, true));
                    DrawingEditCoordinator.Touch(module); ++_revision;
                }
                return 0;
            } catch (Exception exception) {
                _status = "原生图层操作未完成：" + exception.Message;
                _statusDrawableRevision = DrawingEditCoordinator.DrawableRevision;
                DrawingEditCoordinator.Fault(module); return 5;
            } finally { _changing = false; }
        }
        public static void StopLayerEditing(DrawModule module) => DrawingEditCoordinator.Fault(module);
        public static bool TrackDrawable(DrawModule module, DrawableElement drawable)
        {
            if (!Ensure(module) || drawable == null) return false;
            drawable.Layer = module.SelectedLayer;
            var sortType = (DrawHelpers.SortLayerType)DrawingEditCoordinator.SortType.GetValue(module);
            var renderer = drawable.GetGenericRenderer();
            if (renderer != null) renderer.SortingLayerID = DrawHelpers.GetSortingLayer(drawable.Layer, drawable.DrawType == DrawElementT.Fill, sortType);
            if (drawable is DrawableShape shape && shape.OutlinePolyLine != null)
                shape.OutlinePolyLine.SortingLayerID = DrawHelpers.GetSortingLayer(drawable.Layer, drawable.DrawType == DrawElementT.Fill, sortType);
            DrawingEditCoordinator.Touch(module);
            return true;
        }
        public static bool TrackActiveDrawables(DrawModule module, DrawableElement line, DrawableElement shape)
        {
            if (!Ensure(module)) return false;
            if (line != null && line.Layer != module.SelectedLayer) TrackDrawable(module, line);
            if (shape is DrawableShape active && active.ShapeCreator?.Finished != true && shape.Layer != module.SelectedLayer) TrackDrawable(module, shape);
            return true;
        }
        public static bool CompleteHistoryMutation(DrawModule module)
        {
            if (!Ensure(module)) return false;
            if (UsesPreciseClear(module)) foreach (var drawable in DrawingEditCoordinator.Elements(module))
                if (drawable != null && !drawable.IsMarkedAsDeleted && !IsVisible(drawable.Layer)) {
                    drawable.gameObject.SetActive(false);
                    HiddenDrawables.Add(drawable);
                }
            DrawingEditCoordinator.Touch(module, false); return true;
        }
        public static List<DrawableElement> FilterOwnedDrawables(DrawModule module, List<DrawableElement> original) =>
            Ensure(module) && original != null ? original.Where(value => value != null && value.Layer == module.SelectedLayer).ToList() : original;
        internal static int MessageLimit => (int)SyncMessageLimit.GetValue(null);
        internal static bool DrawingPacketFits(PartyMessage message, int limit)
        {
            using var stream = new MemoryStream();
            stream.WriteByte(message.Header);
            return message.ToBytes(stream).Length < limit;
        }
        private static void RemovePublishedLayer(SyncController controller, int layer, bool comic)
        {
            var lines = DrawingContainerLookup.Instance.GetDrawing(_drawingId)?.Lines;
            if (lines == null) return;
            var remove = new List<int>();
            var keep = new HashSet<int>();
            foreach (var line in lines) {
                if (line.Layer == layer && !(comic && line.IsSpechbubble)) remove.Add(line.Ident);
                else keep.Add(line.Ident);
            }
            if (remove.Count == 0) return;
            ChainRestoreIds.UnionWith(remove);
            if (remove.Count > 1) {
                var bulk = new CommonGameModeMessages.CallDeleteBulk { DrawingId = _drawingId, LineInfoIdsToKeep = keep };
                int limit = MessageLimit;
                if (keep.Count * 11L + 32 < limit || DrawingPacketFits(bulk, limit)) {
                    controller.SendToEveryoneIncludingSelf(bulk, false);
                    return;
                }
            }
            foreach (int id in remove)
                controller.SendToEveryoneIncludingSelf(new CommonGameModeMessages.CallDeletePrecise {
                    DrawingId = _drawingId, LineInfoId = id }, false);
        }
        private static bool IsCompletedDrawable(DrawModule module, DrawableElement drawable) =>
            !ReferenceEquals(DrawingEditCoordinator.Line.GetValue(module), drawable) &&
            (!ReferenceEquals(DrawingEditCoordinator.Shape.GetValue(module), drawable) ||
             !(drawable is DrawableShape shape) || shape.ShapeCreator == null || shape.ShapeCreator.Finished);
        private static bool IsSameSyncDrawing(DrawModule module, out SyncDGPlayer player)
        {
            player = SyncDGPlayer.SyncLocalPlayer;
            return module is SyncDrawModule && module != null && ReferenceEquals(module, _module) &&
                player != null && ReferenceEquals(player.DrawModule, module) &&
                SyncRoundManager.Instance?.SyncedState != null &&
                player.TryGenDrawingId(out int drawingId) && drawingId == _drawingId;
        }
        private static ChainDGPlayer CurrentChainPlayer(DrawModule module)
        {
            if (!(module is ChainDrawModule) || module == null || module.HasSubmitted ||
                !ReferenceEquals(module, DrawModule.DrawModuleInstance)) return null;
            var player = ChainDGPlayer.ChainLocalPlayer;
            return player != null && ReferenceEquals(player.DrawModule, module) &&
                player.TryGenDrawingId(out int id) && id == _drawingId ? player : null;
        }
        public static bool SuppressHiddenMessage(SyncController controller, PartyMessage message)
        {
            DrawingEditCoordinator.CheckThread();
            if (HiddenSyncIds.Count == 0) return false;
            int id;
            if (message is CommonGameModeMessages.AddSingleLine add && add.DrawId == _drawingId && add.Line != null) id = add.Line.Ident;
            else if (message is CommonGameModeMessages.CallUpdatePositionPrecise move && move.DrawId == _drawingId) id = move.LineId;
            else return false;
            if (!HiddenSyncIds.Contains(id)) return false;
            if (_module is ComicDrawModule) {
                if (!DrawingEditCoordinator.TryComicDrawing(_module, out int drawing) || drawing != _drawingId ||
                    !ReferenceEquals(ComicRoundManager.Instance.SyncController, controller)) return false;
                if (message is CommonGameModeMessages.AddSingleLine) ChainRestoreIds.Add(id);
                return true;
            }
            if (_module is ChainDrawModule) {
                var chain = CurrentChainPlayer(_module);
                if (chain == null || !ReferenceEquals(chain.SyncController, controller)) return false;
                if (message is CommonGameModeMessages.AddSingleLine) ChainRestoreIds.Add(id);
                return true;
            }
            if (!IsSameSyncDrawing(_module, out _) || !ReferenceEquals(SyncRoundManager.Instance.SyncController, controller))
                return false;
            DrawingContainerLookup.Instance.DrawingDelete(new CommonGameModeMessages.CallDeletePrecise {
                DrawingId = _drawingId, LineInfoId = id });
            return true;
        }
        public static bool IsDrawableInSelectedLayer(DrawModule module, DrawableElement drawable) =>
            !Ensure(module) || drawable != null && drawable.Layer == module.SelectedLayer && IsVisible(drawable.Layer);
        internal static List<DrawableElement> GetVisiblePickTargets(DrawModule module)
        {
            if (!Ensure(module)) return null;
            IEnumerable<DrawableElement> elements = module is LobbyDrawModule lobby ? lobby.GetAllUnhiddenDrawablesFromMulti() : DrawingEditCoordinator.Elements(module);
            return elements.Where(value => value != null && !value.IsMarkedAsDeleted && value.gameObject.activeInHierarchy && IsVisible(value.Layer)).ToList();
        }
        public static long BeginClear(DrawModule module, bool sync)
        {
            if (!Ensure(module) || _clear != null) return 0;
            var lease = _changing ? null : DrawingEditCoordinator.TryEnter(module);
            if (!_changing && lease == null) return 0;
            try {
                _clear = new ClearOperation {Id = ++_operationSequence, Generation = _generation, Layer = module.SelectedLayer, Sync = sync,
                    Lease = lease, Module = module, Elements = DrawingEditCoordinator.Elements(module).Where(value => value != null && !value.IsMarkedAsDeleted && value.Layer == module.SelectedLayer).ToList()};
                return _clear.Id;
            } catch { lease?.Dispose(); throw; }
        }
        public static bool CompleteClear(DrawModule module, long id, bool originalCalled)
        {
            var operation = _clear;
            if (operation == null || operation.Id != id || !ReferenceEquals(operation.Module, module)) return false;
            try {
                if (!Ensure(module) || operation.Generation != _generation || module.SelectedLayer != operation.Layer) {
                    if (originalCalled) DrawingEditCoordinator.Fault(module); return false;
                }
                if (originalCalled && operation.Sync) {
                    if (ForwardDelete == null) throw new InvalidOperationException("Native precise delete unavailable.");
                    foreach (var drawable in operation.Elements) {
                        if (!ReferenceEquals(module, DrawModule.DrawModuleInstance)) throw new InvalidOperationException("Clear owner changed.");
                        if (drawable != null && drawable.IsMarkedAsDeleted) ForwardDelete.Invoke(module, new object[] {drawable.Ident});
                    }
                }
                DrawingEditCoordinator.Touch(module); return true;
            } catch { DrawingEditCoordinator.Fault(module); throw; }
            finally { _clear = null; operation.Lease?.Dispose(); }
        }
        internal static void ReportStatus(DrawModule module, string message)
        {
            if (!Ensure(module)) return;
            _status = message;
            _statusDrawableRevision = DrawingEditCoordinator.DrawableRevision;
        }
        public static string GetStatus()
        {
            DrawingEditCoordinator.CheckThread();
            string status = _statusDrawableRevision == DrawingEditCoordinator.DrawableRevision ? _status : "";
            _status = "";
            return status;
        }
        public static void RestoreAndReset()
        {
            DrawingEditCoordinator.CheckThread();
            if (DrawingEditCoordinator.IsBusy || _changing || _clear != null) throw new InvalidOperationException("Native drawing operation is active.");
            RestoreHiddenDrawables(true);
            _module = null; _hub = null; _buttons = null; ++_revision; _status = "";
            DrawingEditCoordinator.Reset();
        }
        private static void RestoreHiddenDrawables(bool synchronize = false)
        {
            bool sameSync = IsSameSyncDrawing(_module, out var player);
            bool preserveEnding = synchronize && sameSync &&
                SyncRoundManager.Instance.SyncedState.RoundPhase == SyncModeRoundPhase.RoundEnding;
            bool send = synchronize && sameSync && player.IsActivePlayer &&
                SyncRoundManager.Instance.SyncedState.RoundPhase == SyncModeRoundPhase.Drawing;
            var restored = send ? new List<LineInformation>() : null;
            var chain = synchronize && HiddenSyncIds.Count != 0 ? CurrentChainPlayer(_module) : null;
            var comic = synchronize && DrawingEditCoordinator.TryComicDrawing(_module,out int comicDrawing) &&
                comicDrawing == _drawingId ? ComicDGPlayer.ComicLocalPlayer : null;
            HiddenSyncIds.Clear();
            foreach (var drawable in HiddenDrawables)
                if (!preserveEnding && drawable != null && !drawable.IsMarkedAsDeleted) {
                    drawable.gameObject.SetActive(true);
                    if (chain != null && ChainRestoreIds.Contains(drawable.Ident) && IsCompletedDrawable(_module, drawable))
                        chain.DistributeDrawingPartial(drawable);
                    if (send && IsCompletedDrawable(_module, drawable))
                        restored.Add(drawable.ToLineInformation(_module.SpecialMode == GameSpecialMode.Weight));
                    if (comic != null && ChainRestoreIds.Contains(drawable.Ident) && IsCompletedDrawable(_module, drawable))
                        comic.DistributeDrawingPartial(DrawingEditCoordinator.CaptureLine(_module, drawable));
                }
            if (restored != null) RestoreSyncDrawables(_module, restored);
            ChainRestoreIds.Clear();
            HiddenDrawables.Clear();
        }
    }
}
