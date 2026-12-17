using System;
using UnityEngine;
using UnityEngine.UI;
using Object = UnityEngine.Object;

namespace Strokora.GameBridge
{
    internal static partial class BrushPaletteBridge
    {
        private static NativeWidth _width;
    }

    internal sealed class NativeWidth : IDisposable
    {

        private const float MaxScale = 2.65f;
        private readonly Slider _native;
        private readonly Transform[] _samples;
        private readonly Vector3[] _original;
        private readonly GameObject _hit;

        internal NativeWidth(Slider native, Transform[] samples)
        {
            _native=native;
            _samples=samples;
            _original=new Vector3[samples.Length];

            _hit=new GameObject("Strokora Width Hit",typeof(RectTransform)) {
                hideFlags=HideFlags.DontSave, layer=native.gameObject.layer, tag="DrawingTool"
            };
            var rect=(RectTransform)_hit.transform;
            rect.SetParent(native.transform,false);
            rect.SetAsFirstSibling();
            rect.anchorMin=Vector2.zero;
            rect.anchorMax=Vector2.one;
            rect.sizeDelta=rect.anchoredPosition=Vector2.zero;
            var hit=_hit.AddComponent<Image>();
            hit.color=Color.clear;
            hit.raycastTarget=true;
            native.onValueChanged.AddListener(LimitDots);
            LimitDots(native.value);
        }

        private void LimitDots(float value)
        {
            for (int i=0;i<_samples.Length;i++) {
                var sample=_samples[i];
                if (sample==null) continue;
                var scale=sample.localScale;
                _original[i]=scale;
                if (value>=_native.maxValue || scale.x>MaxScale) sample.localScale=Vector3.one*MaxScale;
            }
        }

        public void Dispose()
        {
            if (_native!=null) _native.onValueChanged.RemoveListener(LimitDots);
            for (int i=0;i<_samples.Length;i++)
                if (_samples[i]!=null && _samples[i].localScale.x==MaxScale) _samples[i].localScale=_original[i];
            if (_hit!=null) { _hit.SetActive(false); Object.Destroy(_hit); }
        }
    }
}
