using System.Reflection;
using UnityEngine.EventSystems;
using System;
using System.Collections.Generic;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class NativeLayerBridge
    {
        internal static bool BrushLayerVisible(DrawModule module, int layer) =>
            !ReferenceEquals(module,_module) || layer>=0 && layer<3 &&
            (_hub != null ? _hub.GetLayerVisible(layer) : Visible[layer]);
    }

    internal static partial class PressureBridge
    {
        internal static readonly FieldInfo LobbyInk = ReflectionHelper.FindField(typeof(LobbyDrawModule),
            "ExistingLinesInMulti",typeof(Dictionary<string,Dictionary<int,DrawableElement>>));
    }
    internal sealed class SelectionHint : MonoBehaviour, IPointerEnterHandler, IPointerExitHandler, IPointerDownHandler
    {
        internal bool Hovered { get; private set; }
        public void OnPointerEnter(PointerEventData e) => Hovered=true;
        public void OnPointerExit(PointerEventData e) => Hovered=false;
        public void OnPointerDown(PointerEventData e) => Hovered=false;
        private void OnDisable() => Hovered=false;

        internal static int PackHint(int index,float x,float y,int width,int height)
        {
            if ((uint)index>=2 || width<=0 || height<=0 || !(x>=0 && x<=width && y>=0 && y<=height)) return 0;
            return ((index+1)<<28) | ((int)Math.Round(x/width*16383)<<14) | (int)Math.Round(y/height*16383);
        }

    }
}
