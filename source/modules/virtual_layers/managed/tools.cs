using System;
using System.Collections.Generic;
using System.Linq;

namespace Strokora.GameBridge
{
    internal sealed class VirtualLayerTools<T>
        where T : class
    {
        private readonly IEnumerable<T> _canvas;
        private readonly Func<T, bool> _editable;

        internal VirtualLayerTools(IEnumerable<T> canvas, Func<T, bool> editable)
        {
            _canvas = canvas;
            _editable = editable;
        }

        internal List<T> Owned(IEnumerable<T> native, bool physicalLayerFiltered) =>
            (physicalLayerFiltered ? _canvas : native ?? _canvas).Where(_editable).ToList();

        internal bool HasContent => _canvas.Any(_editable);
    }
}
