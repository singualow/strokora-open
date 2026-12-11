using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Linq;
using UnityEngine;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static partial class VirtualBoard
    {
        public static long[] Panel()
        {
            var b = _board;
            if (b == null || b.Closed)
                return null;
            bool error = !string.IsNullOrEmpty(_storageError) || !string.IsNullOrEmpty(b.Error);
            var values = new List<long> { b.Generation, b.Revision, b.Selected, b.Layers.Count, error ? 1 : 0 };
            foreach (var layer in b.Layers)
            {
                values.Add(layer.Id);
                values.Add(layer.IsVisible ? 1 : 0);
                values.Add(layer.Opacity.Value);
                values.Add(layer.AlphaLocked.Value ? 1 : 0);
                values.Add(b.Counts.TryGetValue(layer.Id, out int count) ? count : 0);
            }
            return values.ToArray();
        }
        public static string Status() => !string.IsNullOrEmpty(_storageError) ? _storageError : _board?.Error ?? "";
        private static void Select(Board b, int id)
        {
            var events = (List<IUndo>)Events.GetValue(b.History);
            if (b.Module is ComicDrawModule) {
                int cursor = (int)Index.GetValue(b.History);
                var local = new List<IUndo>();
                var done = new List<IUndo>();
                var redo = new List<IUndo>();
                int localCursor = -1;
                for (int i = 0; i < events.Count; ++i) {
                    var item = events[i];
                    b.ComicHistory.GetValue(item, _ => new ComicHistoryOrder { Sequence = ++b.LastComicHistoryOrder });
                    if (LayerCanvas.IsBubbleEdit(item)) (i <= cursor ? done : redo).Add(item);
                    else { local.Add(item); if (i <= cursor) ++localCursor; }
                }
                b.Undo[b.Selected] = local;
                b.UndoIndices[b.Selected] = localCursor;
                if (b.Undo.TryGetValue(id, out var layerHistory))
                    for (int i=0; i<layerHistory.Count; ++i)
                        (i <= b.UndoIndices[id] ? done : redo).Add(layerHistory[i]);
                int Compare(IUndo a, IUndo other) {
                    b.ComicHistory.TryGetValue(a,out var first);
                    b.ComicHistory.TryGetValue(other,out var second);
                    return first.Sequence.CompareTo(second.Sequence);
                }
                done.Sort(Compare); redo.Sort(Compare);
                events.Clear(); events.AddRange(done); events.AddRange(redo);
                Index.SetValue(b.History,done.Count-1);
                b.Selected = id;
                RefreshToolButtons(b);
                return;
            }
            b.Undo[b.Selected] = new List<IUndo>(events);
            b.UndoIndices[b.Selected] = (int)Index.GetValue(b.History);
            events.Clear();
            if (b.Undo.TryGetValue(id, out var saved))
                events.AddRange(saved);
            Index.SetValue(b.History, b.UndoIndices.TryGetValue(id, out int index) ? index : -1);
            b.Selected = id;
            RefreshToolButtons(b);
        }
        public static int Edit(long generation, long revision, int kind, int id, int value)
        {
            var b = _board;
            if (b == null || b.Generation != generation || b.Revision != revision || b.Frozen || b.Replacing || b.Closed)
                return 0;
            var layer = b.Layers.Find(l => l.Id == id);
            if (layer == null || (kind == 7 && b.Layers.Count == 1) ||
                (DrawingEditCoordinator.Shape.GetValue(b.Module) as DrawableShape) != null)
                return 0;
            if (DrawingEditCoordinator.Line.GetValue(b.Module) is DrawableLine line && line != null)
            {
                if ((kind != 3 && kind != 5 && kind != 7) || line.GetNumberOfPoints() != 0 || DrawInput.GetPrimary() ||
                    UnityEngine.InputSystem.Pen.current?.tip.isPressed == true || DrawingEditCoordinator.IsBusy)
                    return 0;
                Finish.Invoke(b.Module, new object[] { false });
                if (!ReferenceEquals(b, _board) || b.Revision != revision ||
                    (DrawingEditCoordinator.Line.GetValue(b.Module) as DrawableLine) != null) return 0;
                b.Module.HasHandledPointerUpEvent = true;
                if (ReferenceEquals(b.LastStarted, line))
                {
                    if (b.ActiveStrokes.TryGetValue(line, out var action)) b.PaintOrder.CancelUnpublished(action);
                    b.ActiveStrokes.Remove(line);
                    b.LastStarted = null;
                }
            }
            if (PressureBridge.HasPendingVirtualStroke)
            {
                if (kind != 3 && kind != 4 && kind != 5 && kind != 7) return 0;
                if ((kind != 4 || (value == 1 && layer.AlphaLocked != true)) &&
                    (!PressureBridge.Flush(false) || !ReferenceEquals(b, _board) || !b.Layers.Contains(layer))) return 0;
            }
            using var lease = DrawingEditCoordinator.TryEnter(b.Module);
            if (lease == null)
                return 0;
            switch (kind)
            {
                case 1:
                    if (b.Selected == id)
                        return 1;
                    Select(b, id);
                    DrawingEditCoordinator.Touch(b.Module, false);
                    return 1;
                case 2:
                    if (b.Layers.Count == 16 || b.NextLayer == int.MaxValue)
                        return 0;
                    var next = Layer(checked(b.NextLayer++), 0);
                    b.Layers.Insert(layer.Rank + 1, next);
                    Select(b, next.Id);
                    break;
                case 3:
                    layer.IsVisible = !layer.IsVisible;
                    break;
                case 4:
                    if (value != 0 && value != 1) return 0;
                    if (layer.AlphaLocked == (value != 0)) return 1;
                    layer.AlphaLocked = value != 0;
                    if (value == 1 && b.Selected == id) UpdateMask(b);
                    DrawingEditCoordinator.Touch(b.Module, false);
                    return 1;
                case 5:
                    if (value < 0 || value > 100)
                        return 0;
                    if (layer.Opacity == value)
                        return 1;
                    layer.Opacity = value;
                    break;
                case 6:
                    int target = layer.Rank + value;
                    if (Math.Abs(value) != 1 || target < 0 || target >= b.Layers.Count)
                        return 0;
                    b.Layers.Remove(layer);
                    b.Layers.Insert(target, layer);
                    break;
                case 9:
                    var other = b.Layers.Find(l => l.Id == value);
                    if (other == null || other == layer)
                        return 0;
                    int destination = other.Rank;
                    b.Layers.Remove(layer);
                    b.Layers.Insert(destination, layer);
                    break;
                case 7:
                    if (b.Selected == id)
                        Select(b, b.Layers[layer.Rank == 0 ? 1 : layer.Rank - 1].Id);
                    b.Layers.Remove(layer);
                    b.Undo.Remove(id);
                    b.UndoIndices.Remove(id);
                    InvalidateDisplay(b, id);
                    break;
                default:
                    return 0;
            }
            for (int i = 0; i < b.Layers.Count; ++i)
                b.Layers[i].Rank = i;
            if (kind == 2 || kind == 6 || kind == 7 || kind == 9)
            {
                b.PaintOrder.Rebuild(b.Layers);
                RefreshPaintOrder(b);
            }
            Changed(b);
            if (kind == 7)
                foreach (var stroke in b.Strokes.Where(s => s.Action.LayerId == id))
                    foreach (var contour in stroke.Parts.Keys.ToArray()) RemovePart(stroke, contour);
            if (kind == 3 || kind == 5 || kind == 7)
                UpdateAppearance(b, id);
            return 1;
        }
        private static bool SameWireGeometry(LineInformation a, DrawingElement b)
        {
            if (a.DrawElementType != b.DrawElementType || a.IsNormalized != b.IsNormalized || a.Layer != b.Layer ||
                a.SortingOrder != b.SortingOrder || a.BrushSize != b.BrushSize || a.AspectRatio != b.AspectRatio ||
                a.ScaleFactorWidth != b.ScaleFactorWidth || a.Owner != b.Owner || a.IsMobileLine != b.IsMobileLine ||
                a.Points.Length != b.Points.Length)
                return false;
            for (int i = 0; i < a.Points.Length; ++i)
                if (a.Points[i].x != b.Points[i].x || a.Points[i].y != b.Points[i].y)
                    return false;
            return true;
        }
        private static int NewId()
        {
            int id = checked(DrawableElement.LastIdentifier + 1);
            DrawableElement.IncreaseIfHigher(id);
            return id;
        }
        private static LineInformation PrepareWireLine(Board b, VirtualComposition.Piece piece)
        {
            bool sameGeometry = b.Published.TryGetValue((piece.Source, piece.Part), out var existing) &&
                (b.Replacing || existing.Color == piece.Line.Color) && SameWireGeometry(existing, piece.Line);
            if (sameGeometry && existing.Color == piece.Line.Color) return existing;
            var line = DrawingGameValues.CopyForGame(piece.Line);
            line.Ident = sameGeometry ? existing.Ident : NewId();
            return line;
        }
        private static void PublishSlice(Board b)
        {
            var timer = Stopwatch.StartNew();
            int budget = b.Replacing ? LayerCanvas.ReplayBatchSize : int.MaxValue;
            if (b.Changes == null)
            {
                while (b.Offset < b.Preparing.Count)
                {
                    var piece = b.Preparing[b.Offset++];
                    var existing = PrepareWireLine(b, piece);
                    b.Next.Add((piece.Source, piece.Part), existing);
                    if (--budget == 0 || timer.Elapsed.TotalMilliseconds >= 2)
                        return;
                }
                if (!(b.Connection is SyncController controller))
                {
                    if (b.Module is ChainDrawModule || b.Module is ComicDrawModule)
                    {
                        b.Error = "绘画发送连接已变化";
                        b.Preparing = null;
                        b.Frozen = false;
                        b.PendingSave = 0;
                        return;
                    }
                    b.Changes = new Queue<Action>();
                    b.ChangeCount = 0;
                }
                else
                {
                    QueueChanges(b, message => controller.SendToEveryoneIncludingSelf(message, false),
                        NativeLayerBridge.MessageLimit);
                }
            }
            b.Sending = true;
            try
            {
                var changes = b.Changes;
                while (changes.Count != 0)
                {
                    changes.Dequeue()();
                    if (!ReferenceEquals(changes, b.Changes)) return;
                    if (--budget == 0 || timer.Elapsed.TotalMilliseconds >= 2)
                        return;
                }
            }
            catch (Exception e)
            {
                b.Error = "原生增量发送失败：" + e.Message;
                b.NeedsSyncClear = true;
                b.Frozen = false;
                b.PendingSave = 0;
                b.Preparing = null;
                b.Changes = null;
                DrawingEditCoordinator.Fault(b.Module);
                return;
            }
            finally
            {
                b.Sending = false;
            }
            b.Output = b.Next.Values.OrderBy(line => line.Ident).ToList();
            if (b.Module is ChainDrawModule || b.Module is ComicDrawModule)
                b.Archive = b.Output.ToDictionary(line => line.Ident);
            else
            {
                b.Published.Clear();
                foreach (var entry in b.Next) b.Published.Add(entry.Key, entry.Value);
            }
            b.Accepted = b.Revision;
            b.Preparing = null;
            b.Changes = null;
        }
        private static void QueueChanges(Board b, Action<PartyMessage> send, int limit)
        {
            b.Changes = new Queue<Action>();
            if (b.Module is ComicDrawModule) {
                if (b.NeedsSyncClear)
                    b.ImportedComicIds.UnionWith(b.Published.Values.Concat(b.Next.Values).Select(line => line.Ident));
                foreach (int id in b.ImportedComicIds.ToArray())
                    b.Changes.Enqueue(() => {
                        send(new CommonGameModeMessages.CallDeletePrecise { DrawingId = b.Drawing, LineInfoId = id });
                        b.ImportedComicIds.Remove(id);
                    });
                if (b.NeedsSyncClear) {
                    b.Published.Clear();
                    b.NeedsSyncClear = false;
                }
            }
            if (b.NeedsSyncClear)
            {
                b.Changes.Enqueue(() => {
                    send(new CommonGameModeMessages.CallClear { DrawingId = b.Drawing });
                    b.Published.Clear();
                    b.NeedsSyncClear = false;
                });
                QueueAdditions(b, b.Next.ToList(), send, limit);
                b.ChangeCount = b.Changes.Count;
                return;
            }
            var removed = b.Published.Where(entry => !b.Next.TryGetValue(entry.Key, out var next) ||
                next.Ident != entry.Value.Ident).ToList();
            QueueRemovals(b, removed, send, limit);
            var added = new List<KeyValuePair<(int, int), LineInformation>>();
            foreach (var entry in b.Next)
            {
                b.Published.TryGetValue(entry.Key, out var previous);
                if (ReferenceEquals(previous, entry.Value)) continue;
                if (previous?.Ident != entry.Value.Ident)
                {
                    added.Add(entry);
                    continue;
                }
                b.Changes.Enqueue(() => {
                    send(new CommonGameModeMessages.CallUpdateColorPrecise {
                        DrawId = b.Drawing, LineId = entry.Value.Ident, Color = entry.Value.Color });
                    b.Published[entry.Key] = entry.Value;
                });
            }
            QueueAdditions(b, added, send, limit);
            b.ChangeCount = b.Changes.Count;
        }
        private static void QueueRemovals(Board b, List<KeyValuePair<(int, int), LineInformation>> removed,
                                          Action<PartyMessage> send, int limit)
        {
            int survivors = b.Published.Count - removed.Count;
            if (!(b.Module is ComicDrawModule) && !b.Replacing && removed.Count > 1 && survivors < limit &&
                (survivors <= removed.Count || removed.Count >= LayerCanvas.ReplayBatchSize))
            {
                var keep = new HashSet<int>(b.Published.Values.Select(line => line.Ident));
                foreach (var entry in removed) keep.Remove(entry.Value.Ident);
                var bulk = new CommonGameModeMessages.CallDeleteBulk { DrawingId = b.Drawing, LineInfoIdsToKeep = keep };
                if (keep.Count * 11L + 32 < limit || NativeLayerBridge.DrawingPacketFits(bulk, limit))
                {
                    b.Changes.Enqueue(() => {
                        send(bulk);
                        foreach (var entry in removed) b.Published.Remove(entry.Key);
                    });
                    return;
                }
            }
            foreach (var entry in removed)
                b.Changes.Enqueue(() => {
                    send(new CommonGameModeMessages.CallDeletePrecise { DrawingId = b.Drawing, LineInfoId = entry.Value.Ident });
                    b.Published.Remove(entry.Key);
                });
        }
        private static void QueueAdditions(Board b, List<KeyValuePair<(int, int), LineInformation>> added,
                                           Action<PartyMessage> send, int limit)
        {
            long LineBytes(int index)
            {
                var line = added[index].Value;
                return VirtualComposition.WireSizeBound(line.Points.Length, line.Owner);
            }
            void SendSingle(int index)
            {
                var entry = added[index];
                var message = new CommonGameModeMessages.AddSingleLine {
                    DrawId = b.Drawing, Version = DrawingContainer.LastVersion, Line = entry.Value };
                if (LineBytes(index) >= limit && !NativeLayerBridge.DrawingPacketFits(message, limit))
                    throw new InvalidOperationException($"图元 {entry.Value.Ident} 超过原生单包容量");
                send(message);
                b.Published[entry.Key] = entry.Value;
            }
            for (int start = 0; start < added.Count;)
            {
                int first = start++;
                long bytes = 32 + LineBytes(first);
                while (!b.Replacing && start < added.Count && start - first < LayerCanvas.ReplayBatchSize)
                {
                    long nextBytes = LineBytes(start);
                    if (bytes + nextBytes >= limit) break;
                    bytes += nextBytes;
                    ++start;
                }
                int end = start;
                if (end == first + 1)
                {
                    b.Changes.Enqueue(() => SendSingle(first));
                    continue;
                }
                b.Changes.Enqueue(() => {
                    var lines = new List<LineInformation>(end - first);
                    for (int i = first; i < end; ++i) lines.Add(added[i].Value);
                    lines.Sort((a, other) => a.Ident.CompareTo(other.Ident));
                    send(new CommonGameModeMessages.RecordDrawingV { Drawing = new VectorDrawingContainer {
                        DrawingId = b.Drawing, Version = DrawingContainer.LastVersion, Mode = DrawingContainer.RecordMode.Append,
                        Lines = lines } });
                    for (int i = first; i < end; ++i) b.Published[added[i].Key] = added[i].Value;
                });
            }
        }
        private static DrawableElement SpawnPreview(Board b, Stroke stroke, DrawingPoint[] contour)
        {
            DrawableElement drawable = null;
            try
            {
                var line = VirtualComposition.Copy(stroke.Line);
                line.DrawElementType = 2;
                line.Points = contour;
                var info = DrawingGameValues.CopyForGame(line);
                if (!DrawHelpers.SpawnDrawElement(out drawable, b.Module, info, b.Module.GetLineParent(), 0, DrawHelpers.SortLayerType.Normal,
                    b.Module.DrawSurface, b.Module is ComicDrawModule))
                    throw new InvalidOperationException("无法显示虚拟图层可见结果");
                if (b.Module is ComicDrawModule && drawable != null)
                    drawable.SetMaskMaterial((int)ComicRoundManager.Instance.SyncedState.ActiveComicPanel,
                        LineMaskMaterialDictionary.MaskType.InsideMaskable);
                drawable.gameObject.SetActive(false);
                SortDrawable(b, drawable, stroke.Action);
                foreach (var collider in drawable.GetComponentsInChildren<Collider2D>(true)) collider.enabled = false;
                return drawable;
            }
            catch
            {
                if (drawable != null) UnityEngine.Object.Destroy(drawable.gameObject);
                throw;
            }
        }
        public static void Repair(Dictionary<int, List<int>> missing)
        {
            var b = _board;
            if (b == null || !(b.Module is ChainDrawModule) || missing == null ||
                !missing.TryGetValue(b.Drawing, out var ids) || ids == null)
                return;
            foreach (int id in ids)
            {
                if (b.Repairs.Count >= DrawingSnapshotFiles.ConMaximumElements)
                    break;
                if (b.Archive.ContainsKey(id) && b.Requested.Add(id))
                    b.Repairs.Enqueue(id);
            }
        }
        private static void SendRepairs(Board b)
        {
            if (b.Repairs.Count == 0)
                return;
            var player = ChainDGPlayer.ChainLocalPlayer;
            if (player == null || !ReferenceEquals(b.Connection, player.SyncController) || player.SyncController.IsHost())
                return;
            var host = SyncController.GetHostPresence();
            if (host == null)
                return;
            var clock = Stopwatch.StartNew();
            while (b.Repairs.Count > 0 && clock.Elapsed.TotalMilliseconds < 2)
            {
                int id = b.Repairs.Dequeue();
                b.Requested.Remove(id);
                if (b.Archive.TryGetValue(id, out var line))
                    player.SyncController.SendSingleLine(
                        new CommonGameModeMessages.AddSingleLine { DrawId = b.Drawing,
                                                                   Version = DrawingContainer.LastVersion,
                                                                   Line = line.Clone() },
                        host);
            }
        }
        public static bool FilterMessage(SyncController controller, PartyMessage message)
        {
            var b = _board;
            if (b == null || b.Sending || b.Invoking || (_clearing && !b.Replacing) || !ReferenceEquals(b.Connection, controller))
                return false;
            if (b.Module is ComicDrawModule) {
                if (message is CommonGameModeMessages.AddSingleLine added && (added.Line?.IsSpechbubble == true || b.Archive.ContainsKey(added.Line?.Ident ?? -1)) ||
                    message is CommonGameModeMessages.CallDeletePrecise deleted && deleted.LineInfoId < 0 ||
                    message is CommonGameModeMessages.RecordDrawingV final && ReferenceEquals(final.Drawing?.Lines,b.ComicExport))
                    return false;
                if (message is CommonGameModeMessages.CallClear clear && clear.DrawingId == b.Drawing) return true;
            }
            if (message is CommonGameModeMessages.CallUpdatePositionPrecise moved && moved.DrawId == b.Drawing)
            {
                b.Moved.Add(moved.LineId);
                b.NeedsScan = true;
            }
            if (message is CommonGameModeMessages.CallUpdateColorPrecise recolor && recolor.DrawId == b.Drawing ||
                message is CommonGameModeMessages.CallUpdateColorRow row && row.DrawId == b.Drawing)
                b.NeedsScan = true;
            return message switch { CommonGameModeMessages.AddSingleLine m => m.DrawId == b.Drawing,
                                    CommonGameModeMessages.RecordDrawingV m => m.Drawing?.DrawingId == b.Drawing &&
                                        !(b.Output != null && b.Module.HasSubmitted && ReferenceEquals(m.Drawing.Lines, b.Output)),
                                    CommonGameModeMessages.CallDeletePrecise m => m.DrawingId == b.Drawing,
                                    CommonGameModeMessages.CallDeleteBulk m => m.DrawingId == b.Drawing,
                                    CommonGameModeMessages.CallDeleteRow m => m.DrawingId == b.Drawing,
                                    CommonGameModeMessages.CallUpdateColorPrecise m => m.DrawId == b.Drawing,
                                    CommonGameModeMessages.CallUpdateColorRow m => m.DrawId == b.Drawing,
                                    CommonGameModeMessages.CallUpdatePositionPrecise m => m.DrawId == b.Drawing,
                                    _ => false };
        }
        public static bool Matches(ChainDGPlayer player, int drawing) =>
            _board != null && player != null &&
            ReferenceEquals(_board.Module, player.DrawModule) && drawing == _board.Drawing &&
            ReferenceEquals(_board.Connection, player.SyncController);
        public static List<LineInformation> Export(DrawModule m, bool normalized)
        {
            var b = _board;
            if (!Owns(m) || b.Output == null)
                return null;
            if (normalized)
                return PreparedExport(b.Output, m is SketchbookDrawModule);
            return ToSurface(b.Output.Select(line => line.Clone()).ToList(), m);
        }
        private static readonly System.Reflection.FieldInfo ComicBubbles = ReflectionHelper.FindField(
            typeof(ComicDrawModule), "CreatedSpeechBubblesByMe", typeof(ObservableCollection<ComicSpeechBubble>));
        public static List<LineInformation> ComicOutput(DrawModule module, bool finish, bool normalized)
        {
            var b = _board;
            if (b?.Output == null || !(module is ComicDrawModule) || !ReferenceEquals(b.Module,module) ||
                !ReferenceEquals(module.DrawSurface,b.Surface) || !ReferenceEquals(module.GetLineParent(),b.Sketch) ||
                ComicDGPlayer.ComicLocalPlayer?.TryGenDrawingId(out int id) != true || id != b.Drawing ||
                !(ComicBubbles?.GetValue(module) is ObservableCollection<ComicSpeechBubble> bubbles)) return null;
            if (finish && DrawingEditCoordinator.Line.GetValue(module) is DrawableLine active && active != null)
                Finish.Invoke(module, new object[] { true });
            if (!ReferenceEquals(b, _board) || b.Output == null || b.Accepted != b.Revision || b.NeedsScan)
                return null;
            var composed = normalized ? new List<LineInformation>(b.Output) :
                ToSurface(b.Output.Select(line=>line.Clone()).ToList(),module);
            foreach (var bubble in bubbles)
                if (bubble.CurrentState != ComicSpeechBubble.SpeechBubbleState.IsMarkedAsDeleted)
                    composed.Add(bubble.ToLineInformation());
            if (normalized) {
                if (composed.Count != b.Output.Count)
                    composed.Sort((a,other)=>a.Ident.CompareTo(other.Ident));
                b.ComicExport = composed;
            }
            return composed;
        }
        private static VirtualBucketHit ResolveBucketHit(DrawModule m, Vector2 point, out SelectiveFillableLine target)
        {
            target = null;
            if (!Owns(m)) return VirtualBucketHit.Native;
            var b = _board;
            var layer = b.Layers.Find(l => l.Id == b.Selected);
            if (layer?.IsVisible != true || b.Closed || b.Frozen || b.Replacing || b.Incomplete ||
                m.GetLineParent() == null || m.DrawSurface == null)
                return VirtualBucketHit.Ignore;
            RefreshIfNeeded(b);
            if (layer.AlphaLocked == true)
            {
                if (m is ComicDrawModule) {
                    var parent = m.GetLineParent();
                    var rect = parent.rect;
                    return VirtualComposition.MaskContains(CurrentMask(b,layer.Id), parent.InverseTransformPoint(point),
                        rect.xMin,rect.xMax,rect.yMin) ? VirtualBucketHit.Region : VirtualBucketHit.Ignore;
                }
                var surface = m.DrawSurface;
                return VirtualComposition.MaskContains(CurrentMask(b, layer.Id), point, surface.MinX, surface.MaxX, surface.MinY)
                    ? VirtualBucketHit.Region : VirtualBucketHit.Ignore;
            }
            if (!NeedsCompositedHitTest(b)) return VirtualBucketHit.Native;

            var corners = new Vector3[4];
            var panel = m.GetLineParent();
            panel.GetWorldCorners(corners);
            var source = VirtualComposition.RecolorSource(Freeze(b, forFill: true), aspect => {
                if (m is ComicDrawModule) {
                    var localArea = DrawHelpers.GetARcorrectedLocalArea(aspect,panel);
                    return ((Vector2)panel.InverseTransformPoint(point)).Normalize(localArea.xMinMax,localArea.yMinMax);
                }
                var area = DrawHelpers.GetARcorrectedArea(aspect, corners);
                return point.Normalize(area.xMinMax, area.yMinMax);
            }, index => HitsBucketOutline(b.Strokes[index].Drawable, point, m.DrawSurface));
            if (source == null) return VirtualBucketHit.Region;
            var stroke = b.Strokes[source.Ident];
            if (stroke.Action.Mask != null || stroke.Action.LayerId != layer.Id || stroke.Drawable == null)
                return VirtualBucketHit.Region;
            var selector = stroke.Drawable.LineFillable;
            if (selector == null || !selector.isActiveAndEnabled) return VirtualBucketHit.Region;
            target = selector;
            return VirtualBucketHit.Recolor;
        }
        private static bool HitsBucketOutline(DrawableElement drawable, Vector2 point, DrawableSurface surface)
        {
            if (drawable is DrawableDisc disc && disc != null)
            {
                var local = disc.transform.InverseTransformPoint(point);
                float radius = disc.DiscRenderer.Radius;
                return local.x * local.x + local.y * local.y <= radius * radius;
            }
            if (!(drawable is DrawableLine stroke) || stroke == null) return false;
            double extent = Math.Max(surface.MaxX - (double)surface.MinX, surface.MaxY - (double)surface.MinY);
            return FillStrokeGeometry.Contains(FillStrokeGeometry.Read(stroke.PolylineRenderer, stroke.transform.localToWorldMatrix, extent), point);
        }
        private static List<LineInformation> ReadFillBoundaries(DrawModule m)
        {
            var b = _board;
            RefreshIfNeeded(b);
            var edges = VirtualComposition.ReadEdges(Freeze(b, forFill: true));
            var result = new List<LineInformation>(edges.Count);
            foreach (var edge in edges) result.Add(DrawingGameValues.CopyForGame(edge));
            return ToSurface(result, m);
        }
        private static List<LineInformation> ToSurface(List<LineInformation> lines, DrawModule module)
        {
            var parent = module.GetLineParent();
            Matrix4x4? panelToWorld = module is ComicDrawModule ? parent.localToWorldMatrix : (Matrix4x4?)null;
            var corners = new Vector3[4];
            var areas = new Dictionary<float, (Vector2 xMinMax, Vector2 yMinMax)>();
            foreach (var line in lines)
            {
                if (!line.IsNormalized) continue;
                if (!areas.TryGetValue(line.AspectRatio, out var area))
                {
                    if (areas.Count == 0) parent.GetWorldCorners(corners);
                    areas[line.AspectRatio] = area = panelToWorld.HasValue ? DrawHelpers.GetARcorrectedLocalArea(line.AspectRatio,parent) :
                        DrawHelpers.GetARcorrectedArea(line.AspectRatio, corners);
                }
                ConvertToSurface(line, area,panelToWorld);
            }
            return lines;
        }
        private static void ConvertToSurface(LineInformation line,(Vector2 xMinMax,Vector2 yMinMax) area, Matrix4x4? panelToWorld=null)
        {
            float width = area.xMinMax.y - area.xMinMax.x, height = area.yMinMax.y - area.yMinMax.x;
            foreach (var point in line.Points)
            {
                point.x = area.xMinMax.x + point.x * width;
                point.y = area.yMinMax.x + point.y * height;
                if (panelToWorld.HasValue) {
                    var world = panelToWorld.Value.MultiplyPoint3x4(new Vector3(point.x,point.y,0f));
                    point.x = world.x; point.y = world.y;
                }
            }
            line.BrushSize = (byte)Math.Max(1,Math.Min(255,Math.Round(Math.Abs(width)*line.ScaleFactorWidth*line.BrushSize)));
            line.IsNormalized = false;
        }
        internal static List<LineInformation> PreparedExport(List<LineInformation> prepared, bool sketchbook) =>
            sketchbook ? prepared.Select(line => line.Clone()).ToList() : prepared;
        public static bool BeginOutput(DrawModule m, int op)
        {
            var b = _board;
            if (!Owns(m) || b.Invoking)
                return true;
            if (b.Incomplete || b.Frozen || b.Replacing ||
                (!string.IsNullOrEmpty(b.Error) && b.Attempted == b.Revision && b.Accepted != b.Revision) ||
                (op != 1 && _saving != null))
                return false;
            if (DrawingEditCoordinator.Line.GetValue(m) is DrawableLine active && active != null)
                Finish.Invoke(m, new object[] { true });
            if (DrawingEditCoordinator.Shape.GetValue(m) is DrawableShape shape && !shape.ShapeCreator.Finished)
                shape.ShapeCreator.FinishShape();
            if (op == 1 && b.Output != null && b.Accepted == b.Revision && !b.NeedsScan &&
                !PressureBridge.HasPendingVirtualStroke && b.Background == DrawingEditCoordinator.ReadBackground(m))
                return true;
            b.PendingSave = op;
            b.Frozen = true;
            return false;
        }
        private static void Resume(Board b)
        {
            int op = b.PendingSave;
            b.PendingSave = 0;
            b.Invoking = true;
            try
            {
                if (b.Module == null || b.Module.HasSubmitted || !ReferenceEquals(DrawModule.DrawModuleInstance, b.Module))
                    return;
                if (op != 1)
                {
                    _pendingSketch = Freeze(b);
                    _pendingSketch.CapturedLocal = DateTimeOffset.Now.ToString("O");
                    _storageError = "";
                }
                if (op == 1 && b.Module is ComicDrawModule comic)
                    comic.SubmitDrawing();
                else if (op == 1)
                    ((ChainDrawModule)b.Module).SubmitDrawing();
                else if (op == 2)
                    ((SketchbookDrawModule)b.Module).Save();
                else if (op == 3)
                    ((SketchbookDrawModule)b.Module).SaveDuplicate();
                else if (op == 4)
                {
                    ((SketchbookDrawModule)b.Module).SaveAndExit();
                    if (_pendingSketch != null)
                        _storageError = "原生佳作尚未确认写入，保留分层原稿";
                }
            }
            finally
            {
                b.Invoking = false;
                b.Frozen = false;
            }
        }
    }
}
