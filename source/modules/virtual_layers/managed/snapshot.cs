using System;
using System.Collections.Generic;
using System.IO;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal sealed class LayerDocument
    {
        public string Schema = DrawingSnapshotFiles.ConSchema;
        public string Version = DrawingSnapshotFiles.ConVersion;
        public string LayerMode = DrawingSnapshotFiles.ConNativeMode;
        public string CapturedLocal = "";
        public string Source;
        public int BackgroundColor;
        public int SelectedLayerId;
        public List<CapturedLayer> LayerSnapshots;
        public List<DrawingElement> Elements;
        public List<int> EnhancedFillIds;
        public List<CapturedAction> Actions;
    }

    internal sealed class CapturedLayer
    {
        public int Id, Rank;
        public bool IsVisible;
        public int? Opacity;
        public bool? AlphaLocked;
    }

    internal sealed class CapturedAction
    {
        public int LayerId;
        public bool Eraser;
        public DrawingPoint[][] Mask;
    }

    internal static class DrawingSnapshotFiles
    {
        internal const string ConSchema = "strokora-drawing-snapshot";
        internal const string ConVersion = "Standard";
        internal const string ConNativeMode = "NativeThree";
        internal const string ConVirtualMode = "Virtual";
        internal const int ConMaximumBytes = 32 * 1024 * 1024;
        internal const int ConMaximumElements = 8192;
        internal const int ConMaximumPoints = 524288;
        internal const int ConMaximumMaskPoints = 262144;

        internal static void ValidateLayers(LayerDocument snapshot)
        {
            if (snapshot == null || snapshot.Schema != ConSchema || snapshot.Version != ConVersion ||
                (snapshot.LayerMode != ConNativeMode && snapshot.LayerMode != ConVirtualMode))
                throw new InvalidDataException("不支持的 Standard 画作快照");
            bool editable = snapshot.LayerMode == ConVirtualMode;
            if (snapshot.BackgroundColor < 0 || snapshot.BackgroundColor > 0xffffff || snapshot.LayerSnapshots == null ||
                snapshot.LayerSnapshots.Count < 1 || snapshot.LayerSnapshots.Count > (editable ? 16 : 3) ||
                (!editable && (snapshot.LayerSnapshots.Count != 3 || snapshot.Actions != null)))
                throw new InvalidDataException("图层数量、模式或背景色无效");
            var ids = new HashSet<int>();
            var ranks = new HashSet<int>();
            foreach (var layer in snapshot.LayerSnapshots)
                if (layer == null || layer.Id < 1 || !ids.Add(layer.Id) || layer.Rank < 0 ||
                    layer.Rank >= snapshot.LayerSnapshots.Count || !ranks.Add(layer.Rank) ||
                    (editable ? !layer.Opacity.HasValue || layer.Opacity < 0 || layer.Opacity > 100 || !layer.AlphaLocked.HasValue
                              : layer.Rank != layer.Id - 1 || layer.AlphaLocked.HasValue || layer.Opacity.HasValue))
                    throw new InvalidDataException("图层身份、属性或层序无效");
            if (!ids.Contains(snapshot.SelectedLayerId)) throw new InvalidDataException("当前选层无效");
            ValidateLines(snapshot.Elements);
            if (editable) {
                if (snapshot.Actions == null || snapshot.Actions.Count != snapshot.Elements.Count)
                    throw new InvalidDataException("虚拟图元归属不完整");
                int total = 0;
                foreach (var action in snapshot.Actions) {
                    if (action == null || !ids.Contains(action.LayerId)) throw new InvalidDataException("虚拟图元所属层无效");
                    if (action.Mask == null) continue;
                    foreach (var path in action.Mask) {
                        if (path == null || path.Length < 3 || path.Length > ConMaximumMaskPoints - total)
                            throw new InvalidDataException("虚拟蒙版大小无效");
                        total += path.Length;
                        foreach (var p in path)
                            if (p == null || !Finite(p.x) || !Finite(p.y) || Math.Abs(p.x) > 16 || Math.Abs(p.y) > 16)
                                throw new InvalidDataException("虚拟蒙版坐标无效");
                    }
                }
            }
            if (snapshot.EnhancedFillIds != null) {
                var fills = new HashSet<int>();
                var shapes = new HashSet<int>(snapshot.Elements.FindAll(line => line.DrawElementType == 2).ConvertAll(line => line.Ident));
                if (snapshot.EnhancedFillIds.Count > shapes.Count)
                    throw new InvalidDataException("快照填色来源数量无效");
                foreach (int id in snapshot.EnhancedFillIds)
                    if (!shapes.Contains(id) || !fills.Add(id))
                        throw new InvalidDataException("快照填色来源必须指向唯一的 Shape 图元");
            }
        }

        internal static void ValidateLines(IReadOnlyList<DrawingElement> lines)
        {
            if (lines == null || lines.Count > ConMaximumElements)
                throw new InvalidDataException("快照图元缺失或超过数量限制");
            int points = 0;
            var identities = new HashSet<int>();
            foreach (var line in lines)
            {
                if (line == null || line.Points == null || line.Points.Length == 0 ||
                    (line.DrawElementType == 0 && line.Points.Length < 2) || (line.DrawElementType >= 2 && line.Points.Length < 3) ||
                    line.Points.Length > ConMaximumPoints - points || line.DrawElementType > 3 ||
                    !line.IsNormalized || line.Ident < 0 || !identities.Add(line.Ident) ||
                    line.Color < 0 || line.Color > 0xffffff || line.Layer < 0 || line.Layer > 2 ||
                    !Finite(line.AspectRatio) || line.AspectRatio <= 0 || line.AspectRatio > 100 ||
                    !Finite(line.ScaleFactorWidth) || line.ScaleFactorWidth <= 0 || line.ScaleFactorWidth > 100 ||
                    (line.Owner?.Length ?? 0) > 1024)
                    throw new InvalidDataException("快照含无效、重复或超限图元");
                points += line.Points.Length;
                foreach (var point in line.Points)
                    if (point == null || !Finite(point.x) || !Finite(point.y) || Math.Abs(point.x) > 16 || Math.Abs(point.y) > 16)
                        throw new InvalidDataException("快照含无效坐标");
            }
        }

        private static bool Finite(float value) => !float.IsNaN(value) && !float.IsInfinity(value);

        internal static LayerDocument Read(string path)
        {
            using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            return DrawingSnapshotBinary.Read(file);
        }

        internal static void WriteExact(LayerDocument snapshot, string path)
        {
            ValidateLayers(snapshot);
            using var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
            DrawingSnapshotBinary.Write(snapshot, file);
            file.Flush(true);
        }
    }
}
