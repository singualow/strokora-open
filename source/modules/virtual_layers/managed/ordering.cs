using System;
using System.Collections.Generic;
using System.Linq;

namespace Strokora.GameBridge
{
    internal sealed class VirtualPaintOrder
    {
        private const int ConBandSize = 28672;
        private sealed class Range
        {
            internal int Next, End;
        }
        private sealed class Entry
        {
            internal CapturedAction Action;
            internal bool Fill;
            internal int Slot;
        }
        private readonly Dictionary<CapturedAction, Entry> _entries = new Dictionary<CapturedAction, Entry>();
        private readonly List<Entry> _chronology = new List<Entry>();
        private readonly HashSet<CapturedAction> _committed = new HashSet<CapturedAction>();
        private readonly Dictionary<(int, bool), Range> _ranges = new Dictionary<(int, bool), Range>();
        private int _size;
        internal int Revision { get; private set; }

        internal void Register(CapturedAction action, bool fill, List<CapturedLayer> layers)
        {
            if (_entries.ContainsKey(action))
                return;
            var entry = new Entry { Action = action, Fill = fill };
            _entries.Add(action, entry);
            _chronology.Add(entry);
            if (_ranges.TryGetValue((action.LayerId, fill), out var range) && range.Next < range.End)
                entry.Slot = range.Next++;
            else
                Rebuild(layers);
        }

        internal void Commit(CapturedAction action) => _committed.Add(action);
        internal void CancelUnpublished(CapturedAction action)
        {
            if (_committed.Contains(action) || !_entries.TryGetValue(action, out var entry))
                return;
            _entries.Remove(action);
            _chronology.Remove(entry);
        }

        internal void Rebuild(List<CapturedLayer> layers)
        {
            var counts = _chronology.GroupBy(e => (e.Action.LayerId, e.Fill)).ToDictionary(g => g.Key, g => g.Count());
            _size = 0;
            _ranges.Clear();
            foreach (var layer in layers)
            {
                AddBand(layer.Id, true);
                AddBand(layer.Id, false);
            }
            foreach (var entry in _chronology)
                if (_ranges.TryGetValue((entry.Action.LayerId, entry.Fill), out var range))
                    entry.Slot = range.Next++;
            ++Revision;
            void AddBand(int layer, bool fill)
            {
                counts.TryGetValue((layer, fill), out int count);
                int start = _size;
                _size = checked(_size + count + Math.Max(16, count / 4));
                _ranges[(layer, fill)] = new Range { Next = start, End = _size };
            }
        }

        internal (int Layer, int Order) Position(CapturedAction action, bool outline = false)
        {
            int slot = _entries[action].Slot;
            long extent = 2L * _size, address = 2L * slot + (outline ? 1 : 0);
            if (extent <= ConBandSize)
                return (1, (int)address - ConBandSize + 1);
            if (extent > 3L * ConBandSize)
                address = address * (3L * ConBandSize) / extent;
            return ((int)(address / ConBandSize), (int)(address % ConBandSize) - ConBandSize + 1);
        }
    }
}
