using System;
using System.Threading;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class FillBridge
    {
        internal static void ResetCursorAppearance() => _appearance?.Reset();

        private sealed class GameFillAppearance
        {
            private readonly int _thread = Thread.CurrentThread.ManagedThreadId;
            private readonly ColoredFillCursor _cursor = new ColoredFillCursor();
            private DrawModule _module;
            private bool _failed, _updating, _resetting, _resetRequested;

            private void CheckThread()
            {
                if (Thread.CurrentThread.ManagedThreadId != _thread)
                    throw new InvalidOperationException("Fill appearance belongs to its game main thread.");
            }
            internal void Update(DrawModule module, bool enabled)
            {
                CheckThread();
                if (_resetting) return;
                if (_updating) {
                    if (!enabled || !ReferenceEquals(_module, module)) _resetRequested = true;
                    return;
                }
                if (_resetRequested) Reset();
                if (!enabled || module == null || !module.isActiveAndEnabled || module.HasSubmitted) {
                    if (!ReferenceEquals(_module, null)) Reset();
                    return;
                }
                if (!ReferenceEquals(_module, module)) { Reset(); _module = module; }
                _updating = true;
                try {
                    if (!_failed) {
                        try { _cursor.Update(module.GetActiveColorToUse()); }
                        catch (Exception exception) {
                            _failed = true; _cursor.Dispose();
                            Debug.LogError("[咕咕插件] Fill cursor unavailable: " + exception.GetType().Name);
                        }
                    }
                }
                finally {
                    _updating = false;
                    if (_resetRequested) Reset();
                }
            }

            internal void Reset()
            {
                CheckThread();
                if (_resetting) return;
                if (_updating) { _resetRequested = true; return; }
                _resetting = _resetRequested = true;
                try {
                    _cursor.Dispose();
                    _module = null; _failed = _resetRequested = false;
                }
                finally { _resetting = false; }
            }
        }
    }
}
