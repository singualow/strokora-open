using System;
using System.Reflection;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class StrokeSmoothingBridge
    {
        private static readonly FieldInfo LineInProgress = ReflectionHelper.FindField(
            typeof(DrawModule), "LineInProgress", typeof(DrawableLine));
        private static readonly StrokeSmoothingWindow Window = new StrokeSmoothingWindow();

        private static DrawModule _module;
        private static DrawableSurface _surface;
        private static DrawableLine _line;
        private static Polyline _polyline;
        private static int _acceptedCount;
        private static float _strength;

        public static bool BindingsReady() => LineInProgress != null &&
            ReflectionHelper.FindProperty(typeof(DrawModule), "ActiveDrawTool", typeof(DrawModule.DrawTool)) != null &&
            ReflectionHelper.FindProperty(typeof(DrawModule), "IsPixelArt", typeof(bool)) != null &&
            ReflectionHelper.FindProperty(typeof(DrawModule), "DrawSurface", typeof(DrawableSurface)) != null &&
            ReflectionHelper.FindProperty(typeof(DrawableLine), "PolylineRenderer", typeof(Polyline)) != null &&
            ReflectionHelper.FindProperty(typeof(Polyline), "Count", typeof(int)) != null &&
            ReflectionHelper.FindMethod(typeof(Polyline), "get_Item", typeof(PolylinePoint), new[] { typeof(int) }) != null &&
            ReflectionHelper.FindMethod(typeof(Polyline), "SetPointPosition", typeof(void),
                new[] { typeof(int), typeof(Vector3) }) != null;

        public static bool Begin(DrawModule module, int strengthPercent)
        {
            Reset();
            var style = BrushStyle.For(module);
            if (style.Configured && style.Smoothing >= 0) strengthPercent = style.Smoothing;
            if (strengthPercent <= 0 || strengthPercent > 100 || !IsFreehandBrush(module) || module.IsPixelArt)
                return false;

            var line = CurrentLine(module);
            var polyline = line == null ? null : line.PolylineRenderer;
            var surface = module.DrawSurface;
            if (surface == null || polyline == null || polyline.Count != 0 || StraightLineBridge.OwnsStroke(line))
                return false;

            _module = module;
            _surface = surface;
            _line = line;
            _polyline = polyline;
            _strength = strengthPercent / 50f;
            Window.Reset(_strength);
            return true;
        }

        public static bool Observe(DrawModule module, bool observeAppend)
        {
            if (_module == null || !ReferenceEquals(module, _module))
                return false;

            if (!IsFreehandBrush(module) || _surface == null || !ReferenceEquals(_surface, module.DrawSurface) ||
                _line == null || _polyline == null ||
                !ReferenceEquals(_line, CurrentLine(module)) || !ReferenceEquals(_polyline, _line.PolylineRenderer))
            {
                Reset();
                return false;
            }
            if (!observeAppend)
                return true;

            var polyline = _polyline;
            int count = polyline.Count;
            if (count == _acceptedCount)
                return true;
            if (count != _acceptedCount + 1)
            {
                Reset();
                return false;
            }

            Vector2 newest = polyline[count - 1].point;
            if (!Window.Append(newest))
            {
                Reset();
                return false;
            }
            if (count >= 4)
            {
                int first = Math.Max(2, count - Window.TailPoints - 1);
                for (int index = first; index < count - 1; ++index)
                {
                    Vector2 position = Window.Position(index - (count - Window.Count), _strength);
                    Vector3 previous = polyline[index].point;
                    if (((Vector2)previous - position).sqrMagnitude > 0.000000000001f)
                    {
                        polyline.SetPointPosition(index, new Vector3(position.x, position.y, previous.z));
                        PressureBridge.InvalidatePreview(_line, index);
                    }
                }
            }
            _acceptedCount = count;
            return true;
        }

        public static void Reset()
        {
            _module = null;
            _surface = null;
            _line = null;
            _polyline = null;
            _acceptedCount = 0;
            Window.Reset();
        }

        private static bool IsFreehandBrush(DrawModule module) => module != null &&
            module.isActiveAndEnabled && Application.isFocused && module.ActiveDrawTool == DrawModule.DrawTool.Brush;

        private static DrawableLine CurrentLine(DrawModule module) => LineInProgress.GetValue(module) as DrawableLine;
    }

}
