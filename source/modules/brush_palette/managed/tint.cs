using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class PressureBridge
    {

        private sealed class TintIndex : IDisposable
        {
            private readonly long _generation = DrawingEditCoordinator.Generation;
            private readonly ObservableCollection<DrawableElement> _items;
            private readonly BrushScene _grid;
            private readonly Dictionary<DrawableElement, BrushScene.Entry> _entries = new Dictionary<DrawableElement, BrushScene.Entry>();
            private readonly HashSet<BrushScene.Entry> _unbounded = new HashSet<BrushScene.Entry>();
            private HashSet<DrawableElement> _added;
            private bool _reset;

            internal TintIndex(TintStroke pending)
            {
                _items = pending.Elements;
                _grid = new BrushScene(pending.Module);
                _added = new HashSet<DrawableElement>(_items);
                _items.CollectionChanged += Changed;
            }

            internal bool Current(TintStroke pending) => !_reset &&
                _generation == DrawingEditCoordinator.Generation && ReferenceEquals(_items, pending.Elements);

            public void Dispose() => _items.CollectionChanged -= Changed;

            private void Changed(object sender, NotifyCollectionChangedEventArgs change)
            {
                if (change.Action == NotifyCollectionChangedAction.Reset) _reset = true;
                if (_reset || change.Action == NotifyCollectionChangedAction.Move) return;
                if (change.OldItems != null)
                    foreach (DrawableElement item in change.OldItems) Remove(item);
                if (change.NewItems != null)
                    foreach (DrawableElement item in change.NewItems) _added.Add(item);
            }

            private void Remove(DrawableElement item)
            {
                _added.Remove(item);
                if (ReferenceEquals(item, null) || !_entries.TryGetValue(item, out var entry)) return;
                _entries.Remove(item);
                if (!_unbounded.Remove(entry)) _grid.Retire(entry);
            }

            private void Insert(DrawableElement item)
            {
                if (item == null || !(item is DrawableShape || item is DrawableLine || item is DrawableDisc) ||
                    _entries.ContainsKey(item)) return;
                var renderer = item.GetGenericRenderer();
                if (renderer == null) return;
                var entry = new BrushScene.Entry { Item = item };
                _entries.Add(item, entry);
                var mesh = renderer.GetComponent<MeshRenderer>();
                var extent = mesh != null ? mesh.bounds : renderer.GetWorldBounds();
                if (extent.size.sqrMagnitude < 1e-12f) extent = renderer.GetWorldBounds();
                if (extent.size.sqrMagnitude == 0) {
                    _unbounded.Add(entry);
                    return;
                }
                entry.Bounds = Rect.MinMaxRect(extent.min.x, extent.min.y, extent.max.x, extent.max.y);
                _grid.Insert(entry, entry.Bounds);
            }

            private sealed class RemoteInk
            {
                internal Dictionary<int, DrawableElement> Items;
                internal Dictionary<int, DrawableElement>.Enumerator Version;
                internal HashSet<DrawableElement> Members = new HashSet<DrawableElement>();

                internal bool Current(Dictionary<int, DrawableElement> items)
                {
                    if (!ReferenceEquals(items, Items) || Members.Count != items.Count) return false;
                    var probe = Version;
                    try { probe.MoveNext(); return true; }
                    catch (InvalidOperationException) { return false; }
                }
            }

            private readonly Dictionary<string, RemoteInk> _remote = new Dictionary<string, RemoteInk>();

            private void RefreshRemote(Dictionary<string, Dictionary<int, DrawableElement>> players, string owner)
            {
                foreach (var player in players) {
                    if (player.Key == owner) continue;
                    if (!_remote.TryGetValue(player.Key, out var ink))
                        _remote.Add(player.Key, ink = new RemoteInk());
                    if (ink.Current(player.Value)) continue;
                    var current = new HashSet<DrawableElement>(player.Value.Values);
                    foreach (var old in ink.Members) if (!current.Contains(old)) Remove(old);
                    foreach (var item in current) if (!ink.Members.Contains(item)) Insert(item);
                    ink.Items = player.Value;
                    ink.Version = player.Value.GetEnumerator();
                    ink.Members = current;
                }
                foreach (var key in new List<string>(_remote.Keys)) {
                    if (players.ContainsKey(key)) continue;
                    foreach (var item in _remote[key].Members) Remove(item);
                    _remote.Remove(key);
                }
            }

            internal HashSet<BrushScene.Entry> Query(TintStroke pending, Bounds box)
            {
                var board = pending.Module;
                var live = LineInProgressField.GetValue(board);
                var shape = DrawingEditCoordinator.Shape.GetValue(board);
                var deferred = new HashSet<DrawableElement>();
                foreach (var item in _added) {
                    if (ReferenceEquals(item, live) || ReferenceEquals(item, shape))
                        deferred.Add(item);
                    else Insert(item);
                }
                _added = deferred;
                var players = board is LobbyDrawModule
                    ? (Dictionary<string, Dictionary<int, DrawableElement>>)LobbyInk.GetValue(board) : null;
                if (players != null) RefreshRemote(players, pending.Preview.Owner);
                var result = new HashSet<BrushScene.Entry>(_unbounded);
                _grid.Query(Rect.MinMaxRect(box.min.x-.02f, box.min.y-.02f, box.max.x+.02f, box.max.y+.02f), result);
                if (players != null)
                    result.RemoveWhere(entry => entry.Item == null || entry.Item.Owner == null ||
                        !players.TryGetValue(entry.Item.Owner, out var items) ||
                        !items.TryGetValue(entry.Item.Ident, out var member) || !ReferenceEquals(entry.Item, member));
                return result;
            }
        }

        private static TintIndex _tintIndex;


        internal static void ClearTintIndex()
        {
            _tintIndex?.Dispose();
            _tintIndex = null;
        }

        private sealed class TintStroke
        {
            internal DrawModule Module;
            internal DrawableLine Preview;
            internal List<PressurePolygon> Polygons;
            internal BrushStyle Style;
            internal Color Color;
            internal int Layer => Preview.Layer;
            internal System.Collections.ObjectModel.ObservableCollection<DrawableElement> Elements => DrawingEditCoordinator.Elements(Module);
        }
        private static void ApplyTint(TintStroke pending)
        {
            var board = pending.Module;
            var line = pending.Preview;
            var world = line.transform.localToWorldMatrix;
            var local = line.transform.worldToLocalMatrix;
            const double scale = PushGeometry.ConScale;
            var footprint = new Paths64();
            foreach (var piece in pending.Polygons) {
                var ring = new Path64(piece.Points.Count);
                foreach (var point in piece.Points)
                    ring.Add(new Point64(point.x * scale, point.y * scale));
                if (!Clipper.IsPositive(ring)) ring.Reverse();
                footprint.Add(ring);
            }
            var remaining = Clipper.Union(footprint, FillRule.NonZero);
            var bounds = Clipper.GetBounds(remaining);
            var box = new Bounds(world.MultiplyPoint3x4(
                new Vector3((float)(bounds.left/scale), (float)(bounds.top/scale), 0)), Vector3.zero);
            foreach (var x in new[] { bounds.left, bounds.right })
                foreach (var y in new[] { bounds.top, bounds.bottom }) {
                    var point = world.MultiplyPoint3x4(new Vector3((float)(x/scale), (float)(y/scale), 0));
                    box.Encapsulate(point);
                }

            var candidates = new List<(DrawableElement Item, int Rank, int Order)>();
            if (_tintIndex == null || !_tintIndex.Current(pending)) {
                ClearTintIndex();
                _tintIndex = new TintIndex(pending);
            }
            foreach (var entry in _tintIndex.Query(pending, box)) {
                var item = entry.Item;
                if (item == null || item.IsMarkedAsDeleted) continue;
                int rank = item.Layer;
                if (rank < 0 || (rank > pending.Layer || !item.gameObject.activeInHierarchy ||
                    !NativeLayerBridge.BrushLayerVisible(board, rank))) continue;
                var renderer = item.GetGenericRenderer();
                if (renderer == null) continue;
                int order = renderer.SortingOrder;
                candidates.Add((item, rank, order));
            }
            candidates.Sort((a,b) => {
                int cmp = b.Rank.CompareTo(a.Rank);
                if (cmp == 0)
                    cmp = (a.Item.DrawType == DrawElementT.Fill).CompareTo(b.Item.DrawType == DrawElementT.Fill);
                if (cmp == 0) cmp = b.Order.CompareTo(a.Order);
                return cmp != 0 ? cmp : b.Item.Ident.CompareTo(a.Item.Ident);
            });

            var regions = new Dictionary<int, Paths64>();
            float amount = pending.Style.D * .01f;
            void Store(Paths64 paths, Color under)
            {
                int key = ColorExt.ToHex(Color.Lerp(under, pending.Color, amount));
                if (!regions.TryGetValue(key, out var group)) regions.Add(key, group = new Paths64());
                group.AddRange(paths);
            }

            foreach (var candidate in candidates) {
                if (remaining.Count == 0) break;
                var mask = BrushScene.ReadOutline(board, candidate.Item);
                foreach (var ring in mask)
                    for (int i = 0; i < ring.Count; ++i) {
                        var point = local.MultiplyPoint3x4(new Vector3((float)(ring[i].X/scale),
                            (float)(ring[i].Y/scale), 0));
                        ring[i] = new Point64(point.x * scale, point.y * scale);
                    }
                var overlap = Clipper.Intersect(remaining, mask, FillRule.NonZero);
                if (overlap.Count == 0) continue;
                Store(overlap, candidate.Item.RGBColor);
                remaining = Clipper.Difference(remaining, mask, FillRule.NonZero);
            }
            if (remaining.Count != 0) Store(remaining, ColorExt.FromHex(DrawingEditCoordinator.ReadBackground(board)));

            var result = new List<PressurePolygon>();
            foreach (var pair in regions) {
                var area = Clipper.Union(pair.Value, FillRule.NonZero);
                var pieces = PressureGeometry.SplitTint(area);
                var color = ColorExt.FromHex(pair.Key);
                foreach (var piece in pieces) piece.Tint = color;
                result.AddRange(pieces);
            }

            if (result.Count == 0) throw new InvalidOperationException("透色未生成有效轮廓");
            pending.Polygons = result;
        }
    }
}
