using System;
using System.Reflection;
using UnityEngine;
using UnityEngine.UI;

namespace Strokora.GameBridge
{
    internal static class BrushBridge
    {
        private static readonly FieldInfo PersistentIntSanitizerField =
            ReflectionHelper.FindField(typeof(PersistentInt), "_sanitize", typeof(global::System.Func<System.Int32,System.Int32>));
        private static readonly FieldInfo ScrollBrushPausedField =
            ReflectionHelper.FindField(typeof(ScrollBrushSize), "Paused", typeof(global::System.Boolean));
        private static readonly Func<int, int> ExtendedSanitizer =
            value => Mathf.Clamp(value, 1, 99);
        private const float ConKeyboardRepeatDelaySeconds = 0.35f;
        private const float ConKeyboardRepeatIntervalSeconds = 0.06f;
        private static PersistentInt _target;
        private static Func<int, int> _nativeSanitizer;
        private static WeakReference<Slider> _slider;
        private static bool _isConfigured;
        private static bool _isExtended;
        internal static bool Extended => _isExtended;
        private static float _nextIncreaseRepeatTime;
        private static float _nextDecreaseRepeatTime;

        public static bool BindingsReady() => PersistentIntSanitizerField != null && ScrollBrushPausedField != null;

        public static bool ConfigureRange(
            PersistentInt brushSize,
            Slider slider,
            bool isEnabled)
        {
            if (brushSize == null || PersistentIntSanitizerField == null)
                return false;
            try
            {
                if (!ReferenceEquals(_target, brushSize))
                {
                    if (_target != null && _nativeSanitizer != null)
                        RestoreNativeRange(_target);
                    _target = brushSize;
                    _nativeSanitizer =
                        PersistentIntSanitizerField.GetValue(brushSize)
                            as Func<int, int>;
                    _isConfigured = false;
                    _isExtended = false;
                    ResetKeyboardRepeat();
                }
                if (_nativeSanitizer == null)
                    return false;
                if (slider != null)
                    RememberSlider(slider);

                Func<int, int> sanitizer = isEnabled
                    ? ExtendedSanitizer
                    : _nativeSanitizer;
                bool hasSanitizerChanged = !ReferenceEquals(
                    PersistentIntSanitizerField.GetValue(brushSize),
                    sanitizer);
                int normalized;
                if (!_isConfigured ||
                    _isExtended != isEnabled ||
                    hasSanitizerChanged)
                {
                    ResetKeyboardRepeat();
                    PersistentIntSanitizerField.SetValue(brushSize, sanitizer);
                    normalized = sanitizer(brushSize.Value);
                    brushSize.Value = normalized;
                    _isConfigured = true;
                    _isExtended = isEnabled;
                }
                else
                {
                    normalized = brushSize.Value;
                }

                int minimum = isEnabled
                    ? 1
                    : _nativeSanitizer(int.MinValue);
                int maximum = isEnabled
                    ? 99
                    : _nativeSanitizer(int.MaxValue);
                Slider activeSlider = ResolveSlider(slider);
                if (activeSlider != null)
                {
                    activeSlider.minValue = minimum;
                    activeSlider.maxValue = maximum;
                    activeSlider.value = normalized;
                }

                return ReferenceEquals(
                           PersistentIntSanitizerField.GetValue(brushSize),
                           sanitizer) &&
                       brushSize.Value >= minimum &&
                       brushSize.Value <= maximum;
            }
            catch (Exception exception)
            {
                try
                {
                    if (_target != null && _nativeSanitizer != null)
                        RestoreNativeRange(_target);
                }
                catch
                {
                }
                Debug.LogError(
                    "[咕咕插件] Brush range configuration failed: " +
                    exception);
                return false;
            }
        }

        public static void ApplyKeyboardShortcuts(
            ScrollBrushSize scrollBrush,
            Slider slider)
        {
            if (scrollBrush == null || slider == null ||
                ScrollBrushPausedField == null)
            {
                return;
            }
            try
            {
                if ((bool)ScrollBrushPausedField.GetValue(scrollBrush))
                {
                    ResetKeyboardRepeat();
                    return;
                }

                bool increase = ShouldApplyKeyboardShortcut(
                    KeyboardConfiguration.ShortcutType.IncreaseBrushSize,
                    ref _nextIncreaseRepeatTime);
                bool decrease = ShouldApplyKeyboardShortcut(
                    KeyboardConfiguration.ShortcutType.DecreaseBrushSize,
                    ref _nextDecreaseRepeatTime);
                if (increase)
                {
                    slider.value = Mathf.Min(
                        slider.value + 2f,
                        slider.maxValue);
                }
                else if (decrease)
                {
                    slider.value = Mathf.Max(
                        slider.value - 2f,
                        slider.minValue);
                }
            }
            catch (Exception exception)
            {
                ResetKeyboardRepeat();
                Debug.LogError(
                    "[咕咕插件] Brush keyboard shortcut update failed: " +
                    exception);
            }
        }

        private static bool ShouldApplyKeyboardShortcut(
            KeyboardConfiguration.ShortcutType shortcut,
            ref float nextRepeatTime)
        {
            if (KeyboardConfiguration.IsInputUsingMouseWheel(shortcut))
            {
                nextRepeatTime = 0f;
                return false;
            }

            bool pressed = KeyboardConfiguration.IsInputTriggered(shortcut);
            bool held = KeyboardConfiguration.IsInputTriggered(shortcut, true);
            float now = Time.unscaledTime;
            if (pressed)
            {
                nextRepeatTime = now + ConKeyboardRepeatDelaySeconds;
                return true;
            }
            if (!held)
            {
                nextRepeatTime = 0f;
                return false;
            }
            if (nextRepeatTime <= 0f)
            {
                nextRepeatTime = now + ConKeyboardRepeatDelaySeconds;
                return false;
            }
            if (now < nextRepeatTime)
                return false;

            nextRepeatTime = now + ConKeyboardRepeatIntervalSeconds;
            return true;
        }

        private static void ResetKeyboardRepeat()
        {
            _nextIncreaseRepeatTime = 0f;
            _nextDecreaseRepeatTime = 0f;
        }

        private static Slider ResolveSlider(Slider current)
        {
            if (current != null)
                return current;
            Slider remembered;
            return _slider != null &&
                   _slider.TryGetTarget(out remembered) &&
                   remembered != null
                ? remembered
                : null;
        }

        private static void RememberSlider(Slider slider)
        {
            Slider remembered;
            if (_slider != null &&
                _slider.TryGetTarget(out remembered) &&
                ReferenceEquals(remembered, slider))
            {
                return;
            }
            _slider = new WeakReference<Slider>(slider);
        }

        private static void RestoreNativeRange(PersistentInt brushSize)
        {
            ResetKeyboardRepeat();
            PersistentIntSanitizerField.SetValue(brushSize, _nativeSanitizer);
            int normalized = _nativeSanitizer(brushSize.Value);
            brushSize.Value = normalized;
            _isConfigured = true;
            _isExtended = false;
            Slider slider = ResolveSlider(null);
            if (slider != null)
            {
                slider.minValue = _nativeSanitizer(int.MinValue);
                slider.maxValue = _nativeSanitizer(int.MaxValue);
                slider.value = normalized;
            }
        }
    }
}
