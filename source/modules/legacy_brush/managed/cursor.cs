using System.Reflection;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class LegacyBrushBridge
    {
        private static readonly FieldInfo Instance = ReflectionHelper.FindField(
            typeof(BrushCursor), "_instance", typeof(BrushCursor), true);
        private static readonly FieldInfo Shape = ReflectionHelper.FindField(
            typeof(BrushCursor), "ColorShape", typeof(ShapeRenderer));
        private static BrushCursor _owner;
        private static GameObject _ring;
        private static bool _ringWasActive;

        public static bool BindingsReady() => Instance != null && Shape != null;

        public static bool Apply(bool enabled)
        {
            if (!enabled) {
                Restore();
                return true;
            }
            var current = (BrushCursor)Instance.GetValue(null);
            if (current == null || !ReferenceEquals(current, _owner)) Restore();
            if (current == null || ReferenceEquals(current, _owner) || !current.enabled) return true;
            var shape = (ShapeRenderer)Shape.GetValue(current);
            if (shape == null) return false;
            _owner = current;
            _ring = shape.gameObject;
            _ringWasActive = _ring.activeSelf;
            float zoom = BrushCursor.Zoom;
            current.enabled = false;
            BrushCursor.Zoom = zoom;
            if (_ringWasActive) _ring.SetActive(false);
            return true;
        }

        private static void Restore()
        {
            if (_owner != null) {
                if (_ring != null && _ringWasActive) _ring.SetActive(true);
                _owner.enabled = true;
            }
            _owner = null;
            _ring = null;
        }
    }
}
