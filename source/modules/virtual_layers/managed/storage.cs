using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static partial class VirtualBoard
    {
        private static Task _saving;
        private sealed class Draft
        {
            internal LayerDocument Source;
            internal long DateTicks;
            internal volatile string Digest;
        }
        private static readonly Dictionary<string, Draft> Retained =
            new Dictionary<string, Draft>(StringComparer.OrdinalIgnoreCase);
        private static string _savingPath;
        private static LayerDocument _pendingSketch;
        private static Task<LayerDocument> _loading;
        private static IEnumerator<string> _restore;
        private static long _loadGeneration;
        private static string _storageError = "";
        internal static void BindLayerServices()
        {
            PressureBridge.CompleteVirtualStroke = FinishPenDisplay;
            FillBridge.VirtualLayer = m => {
                if (!Owns(m)) return null;
                var b = _board;
                return !b.Closed && !b.Frozen && !b.Replacing && !b.Incomplete && b.Layers.Any(l => l.Id == b.Selected && l.IsVisible)
                    ? b.Selected : 0;
            };
            FillBridge.VirtualBoundaries = ReadFillBoundaries;
            FillBridge.VirtualHitTest = ResolveBucketHit;
        }
        private static IEnumerable<string> ReplayStrokes(LayerDocument doc, Func<bool> current,
            Action<DrawingElement, CapturedAction, bool> restore, int endPercent)
        {
            var fills = new HashSet<int>(doc.EnhancedFillIds ?? Enumerable.Empty<int>());
            return LayerCanvas.ReplayInSlices(doc.Elements.Count, current, index => {
                var element = doc.Elements[index];
                var action = doc.Actions?[index] ?? new CapturedAction { LayerId = element.Layer + 1 };
                restore(element, action, fills.Contains(element.Ident));
            }, endPercent);
        }

        private static IEnumerable<string> RestoreSketch(Board b, LayerDocument doc)
        {
            DrawingSnapshotFiles.ValidateLayers(doc);
            var m = b.Module;
            bool SameBoard() => ReferenceEquals(_board, b) && m is SketchbookDrawModule && m.isActiveAndEnabled &&
                !m.HasSubmitted && !m.IsPixelArt && ReferenceEquals(DrawModule.DrawModuleInstance, m) &&
                ReferenceEquals(m.DrawSurface, b.Surface) && ReferenceEquals(m.UndoSystem, b.History) &&
                ReferenceEquals(Sketch.GetValue(m), b.Sketch);
            if (!SameBoard() || b.Frozen || b.Closed || b.Replacing || DrawHelpers.Instance == null)
            {
                yield return "佳作画布已变化";
                yield break;
            }
            var parent = m.GetLineParent();
            var mode = m.SpecialMode;
            int background = DrawingEditCoordinator.ReadBackground(m);
            bool Current() => SameBoard() && ReferenceEquals(m.GetLineParent(), parent) && m.SpecialMode == mode &&
                DrawingEditCoordinator.ReadBackground(m) == background;
            var lease = DrawingEditCoordinator.TryReplace(m);
            if (lease == null)
            {
                yield return "画布正在变化";
                yield break;
            }
            bool complete = false;
            b.Replacing = true;
            try
            {
                Changed(b);
                _clearing = true;
                try
                {
                    PressureBridge.ClearForBoardReplacement(m, () => LayerCanvas.ClearEntire(m));
                }
                finally
                {
                    _clearing = false;
                }
                if (!Current()) throw new InvalidOperationException("清空期间画布已变化");
                StopDisplays(b);
                b.Layers.Clear();
                b.Objects.Clear();
                b.ById.Clear();
                b.Strokes.Clear();
                b.Counts.Clear();
                b.Undo.Clear();
                b.UndoIndices.Clear();
                StopMask(b);
                b.Masks.Clear();
                b.InkVersions.Clear();
                b.OriginalOrder.Clear();
                b.PaintOrder = new VirtualPaintOrder();
                b.AppliedPaintOrder = 0;
                b.Published.Clear();
                b.NeedsSyncClear = false;
                b.Output = null;
                b.Accepted = 0;
                b.Archive.Clear();
                b.Repairs.Clear();
                b.Requested.Clear();
                b.Moved.Clear();
                b.NeedsScan = false;
                b.Incomplete = false;
                b.Background = background;
                b.Error = "";
                b.LastStarted = null;
                foreach (var l in doc.LayerSnapshots.OrderBy(x => x.Rank))
                {
                    var layer = Copy(l);
                    layer.Opacity ??= 100;
                    layer.AlphaLocked ??= false;
                    b.Layers.Add(layer);
                }
                b.Selected = doc.SelectedLayerId;
                int highest = b.Layers.Max(x => x.Id);
                b.NextLayer = highest == int.MaxValue ? int.MaxValue : highest + 1;
                var owned = DrawingEditCoordinator.Elements(m);
                var owner = (string)DrawingEditCoordinator.Owner.GetValue(m);
                void RestoreElement(DrawingElement original, CapturedAction action, bool enhanced)
                {
                    var info = DrawingGameValues.CopyForGame(original);
                    info.Ident = NewId();
                    info.Owner = owner;
                    if (!DrawHelpers.SpawnDrawElement(out var d, m, info, m.GetLineParent(), 0,
                                                      DrawHelpers.SortLayerType.Normal, m.DrawSurface, m is ComicDrawModule) || d == null)
                        throw new InvalidOperationException("无法恢复虚拟图元");
                    if (enhanced)
                        FillOrigins.Mark(d);
                    owned.Add(d);
                    d.InitGravityEnabled(false, false);
                    m.OnFinishDrawingCurrent(d);
                    if (!Current()) throw new InvalidOperationException("登记虚拟图元时画布已变化");
                    Register(b, d, action);
                    if (b.Incomplete) throw new InvalidOperationException(b.Error);
                    var stroke = b.Objects[d];
                    ApplyAppearance(b, stroke);
                }
                foreach (var progress in ReplayStrokes(doc, Current, RestoreElement, 95))
                    yield return progress;
                if (!Current() || b.Strokes.Count != doc.Elements.Count) throw new InvalidOperationException("虚拟图元未全部恢复");
                LayerCanvas.ResetDrawingHistory(m);
                Changed(b);
                b.Replacing = false;
                RefreshToolButtons(b);
                lease.CompleteReplacement();
                b.Generation = ++_sequence;
                complete = true;
            }
            finally
            {
                b.Replacing = false;
                try {
                    if (!complete && SameBoard()) {
                        b.Incomplete = true;
                        Changed(b);
                        if (string.IsNullOrEmpty(b.Error))
                            b.Error = "画布替换未完成，请重新打开佳作簿原稿";
                        DrawingEditCoordinator.Fault(m);
                    }
                }
                finally { lease.Dispose(); }
            }
            yield return "OK:已恢复 " + b.Layers.Count + " 层虚拟画板，共 " + doc.Elements.Count + " 个图元";
        }
        private static string Digest(string path)
        {
            using var stream = File.OpenRead(path);
            using var hash = SHA256.Create();
            return BitConverter.ToString(hash.ComputeHash(stream)).Replace("-", "");
        }
        private static string Sidecar(string path, string digest, string root)
        {
            using var hash = SHA256.Create();
            var name =
                BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(Path.GetFullPath(path).ToUpperInvariant())))
                    .Replace("-", "");
            root ??= Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Strokora",
                                  "sketches");
            return Path.Combine(root, name, digest + ".stkcap");
        }
        internal static void WriteSketch(string path, string digest, LayerDocument doc, string root = null)
        {
            string target = Sidecar(path, digest, root);
            Directory.CreateDirectory(Path.GetDirectoryName(target));
            string temporary = target + "." + Guid.NewGuid().ToString("N") + ".stkcap";
            try
            {
                DrawingSnapshotFiles.WriteExact(doc, temporary);
                DrawingSnapshotFiles.Read(temporary);
                if (File.Exists(target))
                    File.Replace(temporary, target, null);
                else
                    File.Move(temporary, target);
            }
            finally
            {
                if (File.Exists(temporary))
                    File.Delete(temporary);
            }
        }
        internal static LayerDocument ReadSketch(string path, string digest, string root = null)
        {
            string target = Sidecar(path, digest, root);
            if (!File.Exists(target))
                return null;
            var doc = DrawingSnapshotFiles.Read(target);
            if (doc.Source != typeof(SketchbookDrawModule).FullName || doc.LayerMode != DrawingSnapshotFiles.ConVirtualMode)
                throw new InvalidDataException("分层副本的画板来源不匹配");
            return doc;
        }
        public static void Saved(SavedDrawing drawing)
        {
            if (_board == null || !_board.Invoking || _pendingSketch == null || drawing == null || drawing.IsPixelArt)
                return;
            var path = DGIO.DrawingPath(drawing.Title, out bool exists);
            if (!exists)
                return;
            var doc = _pendingSketch;
            _pendingSketch = null;
            var draft = new Draft { Source = doc, DateTicks = drawing.DateTicks };
            Retained[path] = draft;
            FileStream file;
            try
            {
                file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
            }
            catch (IOException e)
            {
                _storageError = "原生佳作已保存，分层原稿保留在本次游戏中。重新打开佳作并保存可重试：" + e.Message;
                return;
            }
            _savingPath = path;
            _saving = Task.Run(() =>
                               {
                                   using (file) using (var hash = SHA256.Create())
                                   {
                                       draft.Digest = BitConverter.ToString(hash.ComputeHash(file)).Replace("-", "");
                                       WriteSketch(path, draft.Digest, doc);
                                   }
                               });
        }
        private static bool TryRestoreSketch(Board b, SavedDrawing saved)
        {
            string path = DGIO.DrawingPath(saved.Title, out bool exists);
            if (!exists)
                return false;
            if (_loading != null)
            {
                b.Replacing = true;
                return true;
            }
            _loadGeneration = b.Generation;
            b.Replacing = true;
            Retained.TryGetValue(path, out var retained);
            long ticks = saved.DateTicks;
            _loading = Task.Run(() =>
                                {
                                    var digest = Digest(path);
                                    if (retained != null && retained.DateTicks == ticks &&
                                        (retained.Digest == null || retained.Digest == digest))
                                        return retained.Source;
                                    return ReadSketch(path, digest);
                                });
            return true;
        }
        private static void StorageTick(Board b)
        {
            if (_saving?.IsCompleted == true)
            {
                try
                {
                    _saving.GetAwaiter().GetResult();
                    Retained.Remove(_savingPath);
                }
                catch (Exception e)
                {
                    _storageError = "原生佳作已保存，分层原稿保留在本次游戏中。重新打开佳作并保存可重试：" + e.Message;
                }
                _saving = null;
            }
            if (_loading?.IsCompleted == true)
            {
                try
                {
                    var doc = _loading.GetAwaiter().GetResult();
                    if (b != null && b.Generation == _loadGeneration)
                    {
                        b.Replacing = false;
                        if (doc != null)
                            _restore = RestoreSketch(b, doc).GetEnumerator();
                        else
                            ImportNative(b);
                    }
                }
                catch (Exception e)
                {
                    if (b?.Generation == _loadGeneration)
                    {
                        _storageError = "分层副本读取失败，已使用原生佳作：" + e.Message;
                        b.Replacing = false;
                        ImportNative(b);
                    }
                }
                finally
                {
                    _loading = null;
                    if (b != null && b.Replacing && b.Generation != _loadGeneration && b.Sketch is SavedDrawing current)
                    {
                        b.Replacing = TryRestoreSketch(b, current);
                        if (!b.Replacing)
                            ImportNative(b);
                    }
                }
            }
            if (_restore != null)
            {
                bool more = false;
                try
                {
                    more = b?.Generation == _loadGeneration && _restore.MoveNext();
                }
                finally
                {
                    if (!more)
                    {
                        _restore.Dispose();
                        _restore = null;
                    }
                }
            }
        }
        private static void StopStorage()
        {
            _restore?.Dispose();
            _restore = null;
            try
            {
                _saving?.GetAwaiter().GetResult();
            }
            catch (Exception e)
            {
                _storageError = e.Message;
            }
            try
            {
                _loading?.GetAwaiter().GetResult();
            }
            catch (Exception)
            {
            }
            _saving = null;
            _loading = null;
            _pendingSketch = null;
            Retained.Clear();
        }
    }
}
