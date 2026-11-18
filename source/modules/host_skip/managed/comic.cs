using System.Reflection;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class ComicPresentationBridge
    {
        private static readonly FieldInfo PresentationTimer = ReflectionHelper.FindField(
            typeof(ComicRoundManager), "_presentationToCurateAwaiter", typeof(Coroutine));

        public static bool BindingsReady() => PresentationTimer != null;

        public static bool Skip()
        {
            var room = ComicRoundManager.Instance;
            var player = ComicDGPlayer.ComicLocalPlayer;
            if (room == null || !ReferenceEquals(room, RoundManager.ActiveRM) || !ModeScenes.IsInComicMatchScene() ||
                player == null || DGPlayer.IsDisconnected || room.GameIsEnding || !room.IsHost) return false;
            var state = room.SyncedState;
            if (state?.RoundPhase != ComicModeRoundPhase.RoundEndPresentation || state.PresentationState?.RoundEndPhase !=
                ComicModeMessages.ComicRoundEndPresentationState.RoundEndPresentationSubPhase.Presentation) return false;
            var timer = (Coroutine)PresentationTimer.GetValue(room);
            if (timer != null) {
                room.StopCoroutine(timer);
                PresentationTimer.SetValue(room, null);
            }
            room.GoFromPresentationToCuratorPick();
            return true;
        }
    }
}
