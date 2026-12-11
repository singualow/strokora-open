using System;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class FillAppearancePolicy
    {
        internal static void ColorizePixels(Color[] pixels, int width, int height, Color color)
        {
            const float ConNativeSize = 64f, ConPaintTop = 17f, ConPaintTailRight = 15f, ConPaintEdge = 51f;
            for (int y = 0; y < height; ++y) {
                float nativeY = (height - y - 0.5f) * ConNativeSize / height;
                if (nativeY < ConPaintTop) continue;
                float right = Math.Max(ConPaintTailRight, ConPaintEdge - nativeY);
                for (int x = 0; x < width; ++x) {
                    if ((x + 0.5f) * ConNativeSize / width > right) continue;
                    int index = y * width + x;
                    Color pixel = pixels[index];
                    if (pixel.a == 0f) continue;
                    Color tinted = Color.Lerp(color, Color.white, (pixel.r + pixel.g + pixel.b) / 3f);
                    tinted.a = pixel.a;
                    pixels[index] = tinted;
                }
            }
        }
    }

    internal sealed class ColoredFillCursor : IDisposable
    {
        private static readonly FieldInfo InstanceField =
            ReflectionHelper.FindField(typeof(GameCursors), "instance", typeof(GameCursors), true);
        private static readonly FieldInfo FillTextureField =
            ReflectionHelper.FindField(typeof(GameCursors), "FillCursor", typeof(global::UnityEngine.Texture2D));
        private GameCursors _owner;
        private Texture2D _original, _colored;
        private Color[] _pixels;
        private Color? _color;

        internal void Update(Color color)
        {
            var owner = InstanceField?.GetValue(null) as GameCursors;
            if (_owner != owner) Dispose();
            if (owner == null || FillTextureField == null) return;
            var current = FillTextureField.GetValue(owner) as Texture2D;
            if (_original == null) {
                if (current == null || !current.isReadable || current.format != TextureFormat.RGBA32 || current.mipmapCount != 1)
                    return;
                _owner = owner;
                _original = current;
                _pixels = current.GetPixels();
            }
            if (current != _original && current != _colored) return;
            bool changed = !_color.HasValue || _color.Value != color;
            if (changed) {
                var pixels = (Color[])_pixels.Clone();
                FillAppearancePolicy.ColorizePixels(pixels, _original.width, _original.height, color);
                Texture2D replacement = null;
                try {
                    replacement = UnityEngine.Object.Instantiate(_original);
                    replacement.name = "咕咕插件 Fill Cursor";
                    replacement.hideFlags = HideFlags.HideAndDontSave;
                    replacement.SetPixels(pixels);
                    replacement.Apply(false, false);
                    FillTextureField.SetValue(owner, replacement);
                }
                catch {
                    if (replacement != null) UnityEngine.Object.Destroy(replacement);
                    throw;
                }
                var previous = _colored;
                _colored = replacement;
                _color = color;
                try {
                    if (GameCursors.Current == GameCursors.DGCursor.Fill)
                        GameCursors.SetCursor(GameCursors.DGCursor.Fill, true);
                }
                finally { if (previous != null) UnityEngine.Object.Destroy(previous); }
                return;
            }
            if (current == _original) FillTextureField.SetValue(owner, _colored);
            if (current == _original && GameCursors.Current == GameCursors.DGCursor.Fill)
                GameCursors.SetCursor(GameCursors.DGCursor.Fill, true);
        }

        public void Dispose()
        {
            try {
                if (_owner != null && _colored != null && FillTextureField.GetValue(_owner) as Texture2D == _colored) {
                    FillTextureField.SetValue(_owner, _original);
                    if (InstanceField.GetValue(null) as GameCursors == _owner && GameCursors.Current == GameCursors.DGCursor.Fill)
                        GameCursors.SetCursor(GameCursors.DGCursor.Fill, true);
                }
            }
            finally {
                if (_colored != null) UnityEngine.Object.Destroy(_colored);
                _owner = null;
                _original = _colored = null;
                _pixels = null;
                _color = null;
            }
        }
    }
}
