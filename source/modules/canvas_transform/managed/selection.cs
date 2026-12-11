using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal sealed class CanvasFillSelection
    {
        private static readonly FieldInfo Module = ReflectionHelper.FindField(
            typeof(AbstractLineSelect), "myDrawModule", typeof(DrawModule));
        private static readonly FieldInfo Overlap = ReflectionHelper.FindField(
            typeof(AbstractLineSelect), "overlapPointForCollider", typeof(global::System.Func<UnityEngine.Vector2,System.Boolean>));
        private static readonly FieldInfo Hover = ReflectionHelper.FindField(
            typeof(AbstractLineSelect), "mouseIsOverLine", typeof(global::System.Boolean));
        private static readonly FieldInfo RayPosition = ReflectionHelper.FindField(
            typeof(AcureusPhysics2DRaycaster), "lastPos", typeof(global::UnityEngine.Vector2));
        private static readonly FieldInfo RayCollider = ReflectionHelper.FindField(
            typeof(AcureusPhysics2DRaycaster), "lastColl", typeof(global::UnityEngine.Collider2D));
        internal static bool BindingsReady => Module != null && Overlap != null && Hover != null &&
            RayPosition != null && RayCollider != null;
        internal static void InvalidatePointer()
        {
            var raycaster = AcureusPhysics2DRaycaster.Instance;
            if (raycaster == null || !raycaster.enabled || !BindingsReady) return;
            var previous = RayCollider.GetValue(raycaster) as Collider2D;
            var eraser = previous == null ? null : previous.GetComponent<SelectiveLineErase>();
            if (eraser != null && eraser.enabled && (bool)Hover.GetValue(eraser)) eraser.OnPointerExit(null);
            var dropper = previous == null ? null : previous.GetComponent<SelectiveDropperableLine>();
            if (dropper != null && dropper.enabled && (bool)Hover.GetValue(dropper)) dropper.OnPointerExit(null);
            RayCollider.SetValue(raycaster, null);
            RayPosition.SetValue(raycaster, new Vector2(float.NaN, float.NaN));
        }

        private sealed class Binding
        {
            internal Func<Vector2, bool> Original, Mapped;
        }
        private readonly Dictionary<SelectiveFillableLine, Binding> _bindings = new Dictionary<SelectiveFillableLine, Binding>();
        private readonly List<SelectiveFillableLine> _retired = new List<SelectiveFillableLine>();
        private DrawModule _module;
        private AcureusPhysics2DRaycaster _raycaster;
        private bool _raycasterEnabled;
        private AbstractLineSelect _hovered;
        private DrawModule.DrawTool _tool;

        internal void Update(DrawModule module, bool transformed)
        {
            if (!ReferenceEquals(module, _module) || module != null && module.ActiveDrawTool != _tool) Reset();
            if (!transformed || module == null || module.HasSubmitted ||
                !UsesSelection(module.ActiveDrawTool))
            { Reset(); return; }
            _module = module;
            _tool = module.ActiveDrawTool;
            if (_tool == DrawModule.DrawTool.Fill) RefreshBindings(module);

            var raycaster = AcureusPhysics2DRaycaster.Instance;
            if (!ReferenceEquals(raycaster, _raycaster))
            {
                RestoreRaycaster();
                _raycaster = raycaster;
                _raycasterEnabled = raycaster != null && raycaster.enabled;
                var previousCollider = raycaster == null ? null : RayCollider.GetValue(raycaster) as Collider2D;
                if (previousCollider != null)
                    foreach (var selector in previousCollider.GetComponents<AbstractLineSelect>())
                        if (selector != null && (bool)Hover.GetValue(selector)) selector.OnPointerExit(null);
            }
            if (_raycaster != null)
            {
                _raycasterEnabled |= _raycaster.enabled;
                _raycaster.enabled = false;
            }
            AbstractLineSelect target = null;
            if (!GamePause.Paused && !GlobalVars.IsMobile && DrawModule.IsDirectlyOverDrawSurface())
            {
                if (_tool == DrawModule.DrawTool.Fill)
                {
                    SelectiveFillableLine.AnyShapeUnderPointer(out var fill);
                    target = fill;
                }
                else
                {
                    Vector2 point = DrawHelpers.PointerPosition(out bool error, true);
                    var collider = error ? null : Physics2D.OverlapPoint(CanvasTransformBridge.MapDisplayToSource(module, point));
                    if (collider != null)
                        target = _tool == DrawModule.DrawTool.Eraser
                            ? (AbstractLineSelect)collider.GetComponent<SelectiveLineErase>()
                            : collider.GetComponent<SelectiveDropperableLine>();
                }
            }
            if (target != null && (!target.enabled || !ReferenceEquals(Module.GetValue(target), module))) target = null;
            if (_hovered != null && !ReferenceEquals(_hovered, target)) _hovered.OnPointerExit(null);
            foreach (var selector in _bindings.Keys)
                if (selector != null && !ReferenceEquals(selector, target) && (bool)Hover.GetValue(selector))
                    selector.OnPointerExit();
            _hovered = target;
            if (target != null && !(bool)Hover.GetValue(target)) target.OnPointerEnter(null);
        }

        private void RefreshBindings(DrawModule module)
        {
            var registry = SelectiveFillableLine.SelectiveFillableLines;
            foreach (var selector in _bindings.Keys)
                if (selector == null || !ReferenceEquals(Module.GetValue(selector), module) ||
                    !registry.Contains(selector)) _retired.Add(selector);
            foreach (var selector in _retired) Release(selector);
            _retired.Clear();
            foreach (var selector in registry) {
                if (selector == null || !ReferenceEquals(Module.GetValue(selector), module)) continue;
                var current = Overlap.GetValue(selector) as Func<Vector2, bool>;
                if (_bindings.TryGetValue(selector, out var previous) && ReferenceEquals(current, previous.Mapped)) continue;
                if (current == null) continue;
                var binding = new Binding { Original = current };
                binding.Mapped = point => binding.Original(CanvasTransformBridge.MapDisplayToSource(module, point));
                _bindings[selector] = binding;
                Overlap.SetValue(selector, binding.Mapped);
            }
        }

        internal static bool UsesSelection(DrawModule.DrawTool tool) => tool == DrawModule.DrawTool.Fill ||
            tool == DrawModule.DrawTool.Eraser || tool == DrawModule.DrawTool.Dropper;

        private void Release(SelectiveFillableLine selector)
        {
            var binding = _bindings[selector];
            if (selector != null)
            {
                if ((bool)Hover.GetValue(selector)) selector.OnPointerExit();
                if (ReferenceEquals(Overlap.GetValue(selector), binding.Mapped))
                    Overlap.SetValue(selector, binding.Original);
            }
            _bindings.Remove(selector);
        }

        private void RestoreRaycaster()
        {
            if (_raycaster != null)
            {
                RayPosition.SetValue(_raycaster, new Vector2(float.NaN, float.NaN));
                RayCollider.SetValue(_raycaster, null);
                if (_module != null && UsesSelection(_module.ActiveDrawTool) && !_raycaster.enabled)
                    _raycaster.enabled = _raycasterEnabled;
            }
            _raycaster = null;
        }

        internal void Reset()
        {
            if (_hovered != null) _hovered.OnPointerExit(null);
            _hovered = null;
            foreach (var selector in _bindings.Keys.ToArray()) Release(selector);
            RestoreRaycaster();
            _module = null;
        }
    }
}
