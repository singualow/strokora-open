using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal sealed class PressureGeometryInput
    {
        internal readonly PressureSample[] Samples;
        internal readonly PressureJoinStyle Join;
        internal readonly float ChordError;
        internal readonly bool OptimizeStart, OptimizeEnd, FillEndGap, NativeStroke;
        private readonly List<PressurePolygon>[] _windows;
        internal bool IsPrepared => Samples.Length >= 2 &&
            _windows.Length == (Samples.Length - 2) / PressureGeometry.ConWindowStep + 1;

        internal PressureGeometryInput(IReadOnlyList<PressureSample> samples,
            PressureJoinStyle join, float chordError, bool optimizeStart, bool optimizeEnd, bool fillEndGap,
            IReadOnlyList<List<PressurePolygon>> windows = null, bool nativeStroke = false)
        {
            Samples = new PressureSample[samples.Count];
            for (int index = 0; index < samples.Count; ++index) Samples[index] = samples[index];
            Join = join; ChordError = chordError;
            OptimizeStart = optimizeStart; OptimizeEnd = optimizeEnd; FillEndGap = fillEndGap;
            NativeStroke = nativeStroke;
            _windows = new List<PressurePolygon>[windows?.Count ?? 0];
            for (int index = 0; index < _windows.Length; ++index) _windows[index] = windows[index];
        }

        internal List<PressurePolygon> Compute(CancellationToken cancellation)
        {
            var result = new List<PressurePolygon>();
            for (int start = 0, index = 0; start < Samples.Length - 1;
                 start += PressureGeometry.ConWindowStep, ++index) {
                cancellation.ThrowIfCancellationRequested();
                var window = index < _windows.Length ? _windows[index] :
                    PressureGeometry.CreateWindow(Samples, start, Join, ChordError, OptimizeStart, OptimizeEnd, FillEndGap, NativeStroke);
                if (window.Count == 0) throw new InvalidOperationException("Pressure geometry contains an empty window.");
                result.AddRange(window);
            }
            cancellation.ThrowIfCancellationRequested();
            if (result.Count == 0 || result[result.Count - 1].EndSampleIndex != Samples.Length - 1)
                throw new InvalidOperationException("Pressure geometry did not cover the complete stroke.");
            return result;
        }
    }

    internal sealed class PressureContour
    {
        private readonly List<PressureSample> _samples = new List<PressureSample>();
        private readonly List<List<PressurePolygon>> _windows = new List<List<PressurePolygon>>();
        private readonly PressureJoinStyle _join;
        private readonly float _chordError;
        private readonly bool _start, _end, _gap, _nativeStroke;
        private int _dirtyWindow, _endReach;

        internal PressureContour(PressureJoinStyle join, float chordError, bool start, bool end, bool gap,
            bool nativeStroke = false)
        { _join = join; _chordError = chordError; _start = start; _end = end; _gap = gap; _nativeStroke = nativeStroke; }

        internal IReadOnlyList<List<PressurePolygon>> Windows => _windows;
        internal IReadOnlyList<PressureSample> Samples => _samples;
        internal int BuiltWindows { get; private set; }

        internal void ReplaceTail(int first, IReadOnlyList<PressureSample> tail, float maximumRadius)
        {
            int affected = Math.Max(0, Math.Min(first, _endReach) - 2);
            _dirtyWindow = Math.Min(_dirtyWindow, affected / PressureGeometry.ConWindowStep);
            _samples.RemoveRange(first, _samples.Count - first);
            for (int index = 0; index < tail.Count; ++index) _samples.Add(tail[index]);
            _endReach = Math.Max(0, _samples.Count - 1);
            float reach = 0;
            while (_endReach > 0 && reach <= maximumRadius) {
                reach += Vector2.Distance(_samples[_endReach].Point, _samples[_endReach - 1].Point);
                --_endReach;
            }
        }

        internal int Rebuild()
        {
            int first = _dirtyWindow;
            if (first < _windows.Count) _windows.RemoveRange(first, _windows.Count - first);
            for (int start = first * PressureGeometry.ConWindowStep; start < _samples.Count - 1;
                 start += PressureGeometry.ConWindowStep) {
                var window = PressureGeometry.CreateWindow(_samples, start, _join, _chordError, _start, _end, _gap, _nativeStroke);
                if (window.Count == 0) throw new InvalidOperationException("Pressure preview contains an empty window.");
                _windows.Add(window);
                ++BuiltWindows;
            }
            _dirtyWindow = _windows.Count;
            return first;
        }

        internal PressureGeometryInput Freeze()
        {
            var current = _windows.GetRange(0, Math.Min(_dirtyWindow, _windows.Count));
            return new PressureGeometryInput(_samples, _join, _chordError, _start, _end, _gap, current, _nativeStroke);
        }
    }

    internal sealed class PressureGeometryWork : IDisposable
    {
        private readonly CancellationTokenSource _cancellation = new CancellationTokenSource();
        internal readonly Task<List<PressurePolygon>> Task;
        internal CancellationToken Cancellation => _cancellation.Token;

        internal PressureGeometryWork(PressureGeometryInput input,
            Func<Func<List<PressurePolygon>>, Task<List<PressurePolygon>>> schedule = null)
        {
            var cancellation = _cancellation.Token;
            Func<List<PressurePolygon>> compute = () => input.Compute(cancellation);
            try {
                Task = schedule != null ? schedule(compute) :
                    input.IsPrepared ? System.Threading.Tasks.Task.FromResult(compute()) :
                    System.Threading.Tasks.Task.Run(compute, cancellation);
            }
            catch { _cancellation.Dispose(); throw; }
        }

        internal void Cancel() => _cancellation.Cancel();
        public void Dispose()
        {
            try { Task.GetAwaiter().GetResult(); }
            catch {  }
            finally { _cancellation.Dispose(); }
        }
    }

    internal sealed class PressureWorkQueue<T>
    {
        private struct Entry
        {
            internal T Context;
            internal PressureGeometryWork Work;
        }
        private readonly Queue<Entry> _pending = new Queue<Entry>();
        private readonly object _gate = new object();
        private readonly Func<Func<List<PressurePolygon>>, Task<List<PressurePolygon>>> _schedule;
        private bool _stopping;

        internal PressureWorkQueue(Func<Func<List<PressurePolygon>>, Task<List<PressurePolygon>>> schedule = null)
        { _schedule = schedule; }
        internal int Count { get { lock (_gate) return _pending.Count; } }
        internal bool IsStopping { get { lock (_gate) return _stopping; } }
        internal T Peek() { lock (_gate) return _pending.Peek().Context; }
        internal void Resume() { lock (_gate) _stopping = false; }

        internal PressureGeometryWork Enqueue(T context, PressureGeometryInput input)
        {
            lock (_gate) {
                if (_stopping) throw new InvalidOperationException("Pressure work is stopping.");
                var work = new PressureGeometryWork(input, _schedule);
                _pending.Enqueue(new Entry { Context = context, Work = work });
                return work;
            }
        }

        internal void Retire()
        {
            Entry entry;
            lock (_gate) entry = _pending.Dequeue();
            entry.Work.Cancel();
            entry.Work.Dispose();
        }

        internal List<T> DiscardWhere(Predicate<T> matches)
        {
            var removed = new List<Entry>();
            lock (_gate) {
                int count = _pending.Count;
                for (int i = 0; i < count; ++i) {
                    var entry = _pending.Dequeue();
                    if (matches(entry.Context)) { entry.Work.Cancel(); removed.Add(entry); }
                    else _pending.Enqueue(entry);
                }
            }
            foreach (var entry in removed) entry.Work.Dispose();
            return removed.ConvertAll(entry => entry.Context);
        }

        internal void Stop()
        {
            PressureGeometryWork[] work;
            lock (_gate) {
                _stopping = true;
                work = new PressureGeometryWork[_pending.Count];
                int index = 0;
                foreach (var entry in _pending) work[index++] = entry.Work;
                foreach (var item in work) item.Cancel();
            }
            foreach (var item in work) { try { item.Task.GetAwaiter().GetResult(); } catch { } }
        }
    }
}
