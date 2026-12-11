using System;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class PrivacyBridge
    {
        public static int ApplyRoomCodeSetting(int hideRoomCode)
        {
            try
            {
                bool isHidden = hideRoomCode != 0;
                if (SafetySettings.HideLobbyCode.Value != isHidden)
                    SafetySettings.HideLobbyCode.Value = isHidden;
                return 1;
            }
            catch (Exception exception)
            {
                Debug.LogError(
                    "[咕咕插件] Could not apply the hide-room-code setting: " +
                    exception);
                return 0;
            }
        }
    }
}
