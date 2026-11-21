using System;
using System.IO;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class EndingGuardIcon
    {
        internal static byte[] Png()
        {
            using var source = typeof(EndingGuardIcon).Assembly.GetManifestResourceStream("Strokora.PluginIcon");
            if (source == null || source.Length > 1024 * 1024)
                throw new InvalidOperationException("插件图标资源不可用");
            using var reader = new BinaryReader(source);
            if (reader.ReadUInt16() != 0 || reader.ReadUInt16() != 1)
                throw new InvalidOperationException("插件图标格式无效");
            int count = reader.ReadUInt16();
            for (int index = 0; index < count; ++index)
            {
                source.Position = 6 + index * 16;
                int width = reader.ReadByte(), height = reader.ReadByte();
                source.Position += 6;
                uint length = reader.ReadUInt32(), offset = reader.ReadUInt32();
                if (width != 0 || height != 0) continue;
                if (length < 8 || (long)offset + length > source.Length)
                    throw new InvalidOperationException("插件图标数据不完整");
                source.Position = offset;
                var bytes = reader.ReadBytes((int)length);
                if (bytes[0] != 137 || bytes[1] != 80 || bytes[2] != 78 || bytes[3] != 71)
                    throw new InvalidOperationException("插件图标缺少 PNG 图层");
                return bytes;
            }
            throw new InvalidOperationException("插件图标缺少 256 像素图层");
        }

        internal static Sprite Create(out Texture2D texture)
        {
            texture = new Texture2D(2, 2, TextureFormat.RGBA32, false);
            texture.name = "咕咕插件 Ending Icon";
            texture.hideFlags = HideFlags.HideAndDontSave;
            if (!ImageConversion.LoadImage(texture, Png(), true) || texture.width != 256 || texture.height != 256)
                throw new InvalidOperationException("无法载入插件图标");
            return Sprite.Create(texture, new Rect(0, 0, texture.width, texture.height), new Vector2(.5f, .5f));
        }
    }
}
