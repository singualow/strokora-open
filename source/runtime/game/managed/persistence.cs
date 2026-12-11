using System;
using System.Globalization;
using System.Text;
using UnityEngine;
using UnityEngine.InputSystem;

namespace Strokora.GameBridge
{
    internal static class PersistenceBridge
    {
        public static int HasKey(string key)
        {
            return !string.IsNullOrEmpty(key) && PlayerPrefs.HasKey(key)
                ? 1
                : 0;
        }

        public static int LoadInt(string key, int fallback)
        {
            return string.IsNullOrEmpty(key)
                ? fallback
                : PlayerPrefs.GetInt(key, fallback);
        }

        public static string LoadString(string key)
        {
            return string.IsNullOrEmpty(key)
                ? string.Empty
                : PlayerPrefs.GetString(key, string.Empty);
        }

        public static int StoreInt(string key, int value)
        {
            if (string.IsNullOrEmpty(key))
                return 0;
            PlayerPrefs.SetInt(key, value);
            return 1;
        }

        public static int StoreString(string key, string value)
        {
            if (string.IsNullOrEmpty(key) || value == null)
                return 0;
            PlayerPrefs.SetString(key, value);
            return 1;
        }

        public static int Flush()
        {
            PlayerPrefs.Save();
            return 1;
        }

        public static string ReadGameShortcuts()
        {
            StringBuilder result = new StringBuilder("1|");
            foreach (KeyboardConfiguration.ShortcutType action in
                     Enum.GetValues(typeof(KeyboardConfiguration.ShortcutType)))
            {
                try
                {
                    ComplexInput input = KeyboardConfiguration.CurrentSetKey(action);
                    if (input == null || input.Empty || input.IsMouseInput ||
                        input.KeyCode == Key.None)
                    {
                        continue;
                    }

                    int modifiers = 0;
                    if (input.CtrlKey)
                        modifiers |= 1;
                    if (input.ShiftKey)
                        modifiers |= 2;
                    if (input.AltKey)
                        modifiers |= 4;

                    result.Append(((int)action).ToString(
                        CultureInfo.InvariantCulture));
                    result.Append(',');
                    result.Append(((int)input.KeyCode).ToString(
                        CultureInfo.InvariantCulture));
                    result.Append(',');
                    result.Append(modifiers.ToString(
                        CultureInfo.InvariantCulture));
                    result.Append(';');
                }
                catch (Exception)
                {
                }
            }
            return result.ToString();
        }
    }
}
