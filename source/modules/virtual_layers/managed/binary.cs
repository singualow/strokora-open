using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static class DrawingSnapshotBinary
    {
        internal const string ConExtension = ".stkcap";
        private static readonly byte[] Magic = Encoding.ASCII.GetBytes("STKCAP\r\n");
        private static readonly byte[] EncodingVersion = Encoding.ASCII.GetBytes("Standard");
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        private const int ConMaximumLegacyImageBytes = 16 + 256 * 256 * 4;
        private const int ConHeaderSize = 62, ConMaximumMetadata = 4096 + 4 + ConMaximumLegacyImageBytes +
            4 + DrawingSnapshotFiles.ConMaximumElements * 4, ConMaximumString = 65536;

        private sealed class Header
        {
            internal byte[] Metadata, Digest;
            internal int Expanded, Compressed;
            internal string Local, Source;
            internal bool Virtual;
            internal List<int> EnhancedFillIds;
        }

        internal static void Write(LayerDocument snapshot, Stream file)
        {
            DrawingSnapshotFiles.ValidateLayers(snapshot);
            bool hasFillOrigins = snapshot.EnhancedFillIds != null;
            byte[] metadata;
            using (var memory = new MemoryStream())
            {
                using var writer = new BinaryWriter(memory, Utf8, true);
                WriteString(writer, snapshot.CapturedLocal); WriteString(writer, snapshot.Source);
                if (memory.Length > 4096) throw new InvalidDataException("快照来源信息过长");
                writer.Write(-1);
                if (hasFillOrigins) {
                    writer.Write(snapshot.EnhancedFillIds.Count);
                    foreach (int id in snapshot.EnhancedFillIds) writer.Write(id);
                }
                metadata = memory.ToArray();
            }
            if (metadata.Length > ConMaximumMetadata) throw new InvalidDataException("快照来源信息过长");
            using var header = new BinaryWriter(file, Utf8, true);
            header.Write(Magic); header.Write(EncodingVersion); header.Write((byte)1);
            header.Write((byte)((hasFillOrigins ? 1 : 0) | (snapshot.LayerMode == DrawingSnapshotFiles.ConVirtualMode ? 2 : 0)));
            header.Write(metadata.Length); header.Write(0); header.Write(0); header.Write(new byte[32]); header.Write(metadata);
            using var hash = SHA256.Create();
            hash.TransformBlock(metadata, 0, metadata.Length, metadata, 0);
            int expanded;
            using (var packed = new CheckedStream(file, false, DrawingSnapshotFiles.ConMaximumBytes - ConHeaderSize - metadata.Length, hash))
            using (var deflate = new DeflateStream(packed, CompressionLevel.Optimal, true))
            using (var raw = new CheckedStream(deflate, false, DrawingSnapshotFiles.ConMaximumBytes))
            {
                using (var buffer = new BufferedStream(raw, 32768))
                using (var writer = new BinaryWriter(buffer, Utf8, true)) WritePayload(writer, snapshot);
                expanded = raw.Count;
            }
            int compressed = checked((int)file.Position - ConHeaderSize - metadata.Length);
            hash.TransformFinalBlock(Array.Empty<byte>(), 0, 0);
            long end = file.Position;
            file.Position = 22; header.Write(expanded); header.Write(compressed); header.Write(hash.Hash);
            file.Position = end;
        }

        private static Header ReadHeader(Stream file)
        {
            using var reader = new BinaryReader(file, Utf8, true);
            if (!ReadBytes(reader, Magic.Length).SequenceEqual(Magic)) throw new InvalidDataException("不支持的二进制快照格式");
            if (!ReadBytes(reader, EncodingVersion.Length).SequenceEqual(EncodingVersion) ||
                reader.ReadByte() != 1) throw new InvalidDataException("仅支持 Standard 二进制快照编码");
            byte flags = reader.ReadByte();
            if ((flags & ~3) != 0) throw new InvalidDataException("不支持的 Standard 二进制快照标志");
            int metadataLength = Count(reader, ConMaximumMetadata);
            var header = new Header {Virtual = (flags & 2) != 0, Expanded = Count(reader, DrawingSnapshotFiles.ConMaximumBytes),
                Compressed = Count(reader, DrawingSnapshotFiles.ConMaximumBytes), Digest = ReadBytes(reader, 32)};
            if (header.Expanded == 0 || header.Compressed == 0 || file.Length > DrawingSnapshotFiles.ConMaximumBytes ||
                file.Length != ConHeaderSize + (long)metadataLength + header.Compressed)
                throw new InvalidDataException("二进制快照长度无效或文件不完整");

            header.Metadata = ReadBytes(reader, metadataLength);
            using var metadata = new MemoryStream(header.Metadata, false);
            using var fields = new BinaryReader(metadata, Utf8, true);
            long metadataEnd = metadataLength;
            string MetadataString() => ReadString(fields, (int)Math.Min(4096, metadataEnd - fields.BaseStream.Position - 4));
            header.Local = MetadataString(); header.Source = MetadataString();
            if (fields.BaseStream.Position > 4096) throw new InvalidDataException("快照来源信息过长");
            {
                int count = Count(fields, ConMaximumLegacyImageBytes, true);
                if (count > metadataEnd - fields.BaseStream.Position) throw new InvalidDataException("内嵌图片长度超过元数据");
                if (count >= 0) fields.BaseStream.Position += count;
            }
            if ((flags & 1) != 0) {
                int count = Count(fields, DrawingSnapshotFiles.ConMaximumElements);
                if (count > (metadataEnd - fields.BaseStream.Position) / 4)
                    throw new InvalidDataException("快照填色来源超过元数据");
                header.EnhancedFillIds = new List<int>(count);
                for (int i = 0; i < count; ++i) header.EnhancedFillIds.Add(fields.ReadInt32());
            }
            if (fields.BaseStream.Position != metadataEnd || !DateTimeOffset.TryParseExact(header.Local, "O", CultureInfo.InvariantCulture,
                DateTimeStyles.None, out _)) throw new InvalidDataException("二进制快照本地时间或来源信息无效");
            return header;
        }

        internal static LayerDocument Read(Stream file)
        {
            var header = ReadHeader(file);
            using var hash = SHA256.Create();
            hash.TransformBlock(header.Metadata, 0, header.Metadata.Length, header.Metadata, 0);
            using var packed = new CheckedStream(file, true, header.Compressed, hash);
            using var deflate = new DeflateStream(packed, CompressionMode.Decompress, true);
            using var raw = new CheckedStream(deflate, true, header.Expanded);
            using var buffer = new BufferedStream(raw, 32768);
            using var reader = new BinaryReader(buffer, Utf8, true);
            var snapshot = ReadPayload(reader, header.Virtual);
            if (buffer.ReadByte() != -1 || raw.Count != header.Expanded || packed.Count != header.Compressed)
                throw new InvalidDataException("二进制快照压缩或展开长度不一致");
            hash.TransformFinalBlock(Array.Empty<byte>(), 0, 0);
            if (!hash.Hash.SequenceEqual(header.Digest)) throw new InvalidDataException("二进制快照完整性校验失败");
            snapshot.CapturedLocal = header.Local; snapshot.Source = header.Source;
            snapshot.EnhancedFillIds = header.EnhancedFillIds;
            DrawingSnapshotFiles.ValidateLayers(snapshot);
            return snapshot;
        }

        private static void WritePayload(BinaryWriter writer, LayerDocument snapshot)
        {
            writer.Write(snapshot.BackgroundColor); writer.Write(snapshot.SelectedLayerId);
            bool editable = snapshot.LayerMode == DrawingSnapshotFiles.ConVirtualMode;
            if (editable) writer.Write((byte)snapshot.LayerSnapshots.Count);
            foreach (var layer in snapshot.LayerSnapshots.OrderBy(value => value.Rank)) {
                if (editable) writer.Write(layer.Id); else writer.Write((byte)layer.Id);
                writer.Write((byte)layer.Rank); writer.Write(layer.IsVisible);
                if (editable) { writer.Write((byte)layer.Opacity.Value); writer.Write(layer.AlphaLocked.Value); }
            }
            writer.Write(snapshot.Elements.Count);
            foreach (var element in snapshot.Elements) WriteLine(writer, element);
            if (editable) foreach (var action in snapshot.Actions) {
                writer.Write(action.LayerId); writer.Write(action.Eraser); writer.Write(action.Mask?.Length ?? -1);
                if (action.Mask == null) continue;
                foreach (var path in action.Mask) {
                    writer.Write(path.Length);
                    foreach (var p in path) { writer.Write(p.x); writer.Write(p.y); }
                }
            }
        }

        private static LayerDocument ReadPayload(BinaryReader reader, bool editable)
        {
            var snapshot = new LayerDocument {BackgroundColor = reader.ReadInt32(),
                SelectedLayerId = reader.ReadInt32(),
                LayerSnapshots = new List<CapturedLayer>(3)};
            int layers = editable ? reader.ReadByte() : 3;
            if (layers < 1 || layers > 16) throw new InvalidDataException("虚拟图层数无效");
            for (int i = 0; i < layers; ++i) {
                var layer = new CapturedLayer {Id = editable ? reader.ReadInt32() : reader.ReadByte(), Rank = reader.ReadByte(), IsVisible = Boolean(reader)};
                if (editable) { layer.Opacity = reader.ReadByte(); layer.AlphaLocked = Boolean(reader); }
                snapshot.LayerSnapshots.Add(layer);
            }
            int count = Count(reader, DrawingSnapshotFiles.ConMaximumElements), points = 0;
            snapshot.Elements = new List<DrawingElement>(count);
            for (int i = 0; i < count; ++i) snapshot.Elements.Add(ReadLine(reader, ref points));
            if (editable) {
                snapshot.LayerMode = DrawingSnapshotFiles.ConVirtualMode;
                snapshot.Actions = new List<CapturedAction>(count);
                int remaining = DrawingSnapshotFiles.ConMaximumMaskPoints;
                for (int i = 0; i < count; ++i) {
                    var action = new CapturedAction {LayerId = reader.ReadInt32(), Eraser = Boolean(reader)};
                    int contours = Count(reader, remaining / 3, true);
                    if (contours >= 0) {
                        action.Mask = new DrawingPoint[contours][];
                        for (int j = 0; j < contours; ++j) {
                            int n = Count(reader, remaining);
                            if (n < 3) throw new InvalidDataException("虚拟蒙版路径无效");
                            remaining -= n;
                            var path = action.Mask[j] = new DrawingPoint[n];
                            for (int k = 0; k < n; ++k) path[k] = new DrawingPoint(reader.ReadSingle(), reader.ReadSingle());
                        }
                    }
                    snapshot.Actions.Add(action);
                }
            }
            return snapshot;
        }

        private static void WriteLine(BinaryWriter writer, DrawingElement line)
        {
            writer.Write(line.DrawElementType); writer.Write(line.BrushSize); writer.Write(line.Color); writer.Write(line.Ident);
            WriteString(writer, line.Owner); writer.Write(line.SortingOrder); writer.Write(line.Layer); writer.Write(line.IsNormalized);
            writer.Write(line.AspectRatio); writer.Write(line.ScaleFactorWidth); writer.Write(line.IsMobileLine);
            writer.Write(line.Points.Length); foreach (var point in line.Points) { writer.Write(point.x); writer.Write(point.y); }
        }

        private static DrawingElement ReadLine(BinaryReader reader, ref int points)
        {
            var line = new DrawingElement {DrawElementType = reader.ReadByte(), BrushSize = reader.ReadByte(), Color = reader.ReadInt32(),
                Ident = reader.ReadInt32(), Owner = ReadString(reader, 4096), SortingOrder = reader.ReadInt16(), Layer = reader.ReadSByte(),
                IsNormalized = Boolean(reader), AspectRatio = reader.ReadSingle(), ScaleFactorWidth = reader.ReadSingle(), IsMobileLine = Boolean(reader)};
            int count = Count(reader, DrawingSnapshotFiles.ConMaximumPoints - points); points += count;
            line.Points = new DrawingPoint[count];
            for (int i = 0; i < count; ++i) line.Points[i] = new DrawingPoint(reader.ReadSingle(), reader.ReadSingle());
            return line;
        }

        private static int Count(BinaryReader reader, int maximum, bool nullable = false)
        {
            int count = reader.ReadInt32();
            if (count < (nullable ? -1 : 0) || count > maximum) throw new InvalidDataException("二进制快照字段长度超限");
            return count;
        }
        private static bool Boolean(BinaryReader reader)
        { byte value = reader.ReadByte(); if (value > 1) throw new InvalidDataException("二进制快照布尔值无效"); return value != 0; }
        private static void WriteString(BinaryWriter writer, string value)
        {
            if (value == null) { writer.Write(-1); return; }
            int count = Utf8.GetByteCount(value);
            if (count > ConMaximumString) throw new InvalidDataException("快照文字字段超限");
            writer.Write(count); writer.Write(Utf8.GetBytes(value));
        }
        private static string ReadString(BinaryReader reader, int maximum = ConMaximumString)
        { int count = Count(reader, maximum, true); return count < 0 ? null : Utf8.GetString(ReadBytes(reader, count)); }
        private static byte[] ReadBytes(BinaryReader reader, int count)
        { var bytes = reader.ReadBytes(count); if (bytes.Length != count) throw new EndOfStreamException("快照文件不完整"); return bytes; }

        private sealed class CheckedStream : Stream
        {
            private readonly Stream _inner;
            private readonly bool _reading;
            private readonly int _maximum;
            private readonly HashAlgorithm _hash;
            internal int Count { get; private set; }
            internal CheckedStream(Stream inner, bool reading, int maximum, HashAlgorithm hash = null)
            { _inner = inner; _reading = reading; _maximum = maximum; _hash = hash; }
            public override int Read(byte[] buffer, int offset, int count)
            {
                if (count == 0) return 0;
                int read = _inner.Read(buffer, offset, Math.Min(count, _maximum - Count + 1));
                Account(buffer, offset, read); return read;
            }
            public override void Write(byte[] buffer, int offset, int count)
            { Account(buffer, offset, count); _inner.Write(buffer, offset, count); }
            private void Account(byte[] buffer, int offset, int count)
            {
                if (count > _maximum - Count) throw new InvalidDataException("压缩或展开后的快照超过长度限制");
                _hash?.TransformBlock(buffer, offset, count, buffer, offset); Count += count;
            }
            public override bool CanRead => _reading;
            public override bool CanSeek => false;
            public override bool CanWrite => !_reading;
            public override long Length => Count;
            public override long Position { get => Count; set => throw new NotSupportedException(); }
            public override void Flush() => _inner.Flush();
            public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
            public override void SetLength(long length) => throw new NotSupportedException();
        }
    }
}
