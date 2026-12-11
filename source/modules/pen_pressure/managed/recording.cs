using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;

namespace Strokora.GameBridge
{
    internal static partial class PressureBridge
    {
        private static readonly FieldInfo SyncCurrentLines = ReflectionHelper.FindField(
            typeof(SyncDrawModule), "CurrentLines", typeof(Dictionary<int, DrawableElement>));
        private static readonly FieldInfo SyncSavedMatch = ReflectionHelper.FindField(
            typeof(MatchDAO), "Current", typeof(SavedMatch), true);

        private sealed class SyncRecord
        {
            internal SavedSyncMatch Match;
            internal SavedSyncMatchMeta Entry;
            internal List<LineInformation> Lines;
            internal List<LineInformation> SavedLines;
            internal readonly HashSet<int> Ids = new HashSet<int>();
            internal DrawModule Module;
            internal object Controller;
            internal int DrawingId;
            internal uint Round;
            internal long ChangedAt;
            internal bool Dirty;
            internal bool SaveFailed;
            internal string TemporaryPath;
        }
        private static SyncRecord _syncRecord;
        private static readonly List<SyncRecord> UnsavedSyncRecords = new List<SyncRecord>();

        public static bool RecordSyncLine(DrawModule module, PartyMessage message)
        {
            DrawingEditCoordinator.CheckThread();
            if (!(module is SyncDrawModule) || module.IsPixelArt ||
                !(message is CommonGameModeMessages.AddSingleLine add) || add.Line == null) return true;
            var round = SyncRoundManager.Instance;
            var state = round?.SyncedState;
            var local = SyncDGPlayer.SyncLocalPlayer;
            if (state?.RoundPhase != SyncModeRoundPhase.RoundEnding || local == null ||
                !ReferenceEquals(local.DrawModule, module) || round.SyncController == null) return true;
            var drawer = round.IdxToPlayer(state.RoundEndingState.DrawerIdx);
            if (drawer == null || !drawer.TryGenDrawingId(out int drawingId) || drawingId != add.DrawId ||
                drawer.ObjectOwnerPlayfabUserId != add.Line.Owner) return true;
            var drawables = SyncCurrentLines.GetValue(module) as Dictionary<int, DrawableElement>;
            if (drawables == null || !drawables.TryGetValue(add.Line.Ident, out var drawable) ||
                drawable == null || drawable.IsMarkedAsDeleted || !drawable.gameObject.activeSelf) return true;
            var match = SyncSavedMatch.GetValue(null) as SavedSyncMatch;
            if (match?.Content == null || !match.Content.TryGetValue((int)state.CurrentGameRound, out var entries) ||
                entries == null || entries.Count == 0) return true;
            var entry = entries[entries.Count - 1];
            if (entry == null || entry.ByID != add.Line.Owner || entry.DrawMode == GameSpecialMode.PixelArt ||
                entry.Drawing == null) return true;
            if (_syncRecord == null || !ReferenceEquals(_syncRecord.Match, match) ||
                !ReferenceEquals(_syncRecord.Entry, entry) || !ReferenceEquals(_syncRecord.SavedLines, entry.Drawing)) {
                FlushSyncRecord(_syncRecord);
                if (_syncRecord?.SaveFailed == true) {
                    _syncRecord.Module = null;
                    _syncRecord.Controller = null;
                }
                _syncRecord = new SyncRecord {
                    Match = match, Entry = entry, SavedLines = entry.Drawing, Module = module,
                    Controller = round.SyncController, DrawingId = drawingId, Round = state.CurrentGameRound };
                foreach (var line in entry.Drawing) if (line != null) _syncRecord.Ids.Add(line.Ident);
            }
            if (_syncRecord.Ids.Contains(add.Line.Ident)) return true;
            var completed = drawable.ToLineInformation(module.SpecialMode == GameSpecialMode.Weight);
            if (completed?.Points == null || completed.Points.Length == 0) return true;
            if (!_syncRecord.Dirty || ReferenceEquals(_syncRecord.Lines, _syncRecord.SavedLines))
                _syncRecord.Lines = new List<LineInformation>(_syncRecord.SavedLines);
            _syncRecord.Lines.Add(completed);
            _syncRecord.Ids.Add(completed.Ident);
            _syncRecord.ChangedAt = Stopwatch.GetTimestamp();
            _syncRecord.Dirty = true;
            return true;
        }

        private static void TickSyncRecord()
        {
            var record = _syncRecord;
            if (record == null) return;
            var round = SyncRoundManager.Instance;
            bool current = round?.SyncedState?.RoundPhase == SyncModeRoundPhase.RoundEnding &&
                round.SyncedState.CurrentGameRound == record.Round &&
                ReferenceEquals(round.SyncController, record.Controller) &&
                ReferenceEquals(SyncDGPlayer.SyncLocalPlayer?.DrawModule, record.Module) &&
                ReferenceEquals(SyncSavedMatch.GetValue(null), record.Match) &&
                ReferenceEquals(record.Entry.Drawing, record.SavedLines) &&
                round.IdxToPlayer(round.SyncedState.RoundEndingState.DrawerIdx)?.TryGenDrawingId(out int id) == true &&
                id == record.DrawingId;
            if (!record.SaveFailed && (!current || Stopwatch.GetTimestamp() - record.ChangedAt >= Stopwatch.Frequency / 4))
                FlushSyncRecord(record);
            if (!current) {
                record.Module = null; record.Controller = null;
                _syncRecord = null;
            }
        }

        private static void FlushSyncRecord(SyncRecord record, bool retryFailed = false)
        {
            if (record == null || !record.Dirty) return;
            if (record.SaveFailed && !retryFailed) return;
            try {
                if (!ReferenceEquals(record.Entry.Drawing, record.SavedLines))
                    throw new InvalidOperationException("Guessing record was replaced before its pending save.");
                record.Entry.Drawing = record.Lines;
                record.SavedLines = record.Lines;
                if (!Bootstrap.IsTestClient) {
                    string path = DGIO.MatchPath(record.Match.Id, out bool exists);
                    if (record.TemporaryPath != null) {
                        File.Delete(record.TemporaryPath);
                        record.TemporaryPath = null;
                    }
                    record.TemporaryPath = path + "." + Guid.NewGuid().ToString("N") + ".partial";
                    try {
                        using (var stream = new FileStream(record.TemporaryPath, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                            ProtoBuf.Serializer.Serialize<SavedMatch>(stream, record.Match);
                            stream.Flush(true);
                        }
                        if (exists) File.Replace(record.TemporaryPath, path, null);
                        else File.Move(record.TemporaryPath, path);
                        record.TemporaryPath = null;
                    }
                    finally {
                        if (record.TemporaryPath != null) {
                            File.Delete(record.TemporaryPath);
                            record.TemporaryPath = null;
                        }
                    }
                }
                record.Dirty = record.SaveFailed = false;
                UnsavedSyncRecords.Remove(record);
            }
            catch (Exception exception) {
                record.SaveFailed = true;
                if (!UnsavedSyncRecords.Contains(record)) UnsavedSyncRecords.Add(record);
                UnityEngine.Debug.LogError("[咕咕插件] Guessing record remains unsaved: " + exception.GetType().Name);
            }
        }

        private static void StopSyncRecords()
        {
            var pending = new List<SyncRecord>(UnsavedSyncRecords);
            if (_syncRecord?.Dirty == true && !pending.Contains(_syncRecord)) pending.Add(_syncRecord);
            foreach (var record in pending) {
                FlushSyncRecord(record, true);
                record.Module = null; record.Controller = null;
            }
            _syncRecord = null;
        }
    }
}
