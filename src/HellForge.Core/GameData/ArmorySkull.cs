using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;

namespace HellForge.Core.GameData;

// Only the fixed stock texture enters this local cache. The session ticket contains its key, never its pixels.
public static class ArmorySkull
{
    internal const ulong Texture = 0x58cd7f22ecb74160;
    public const string TicketName = "armory-skull.ref";
    const int Side = 64, ChainBytes = 5488, TopBytes = 4096;

    public static bool Prepare(string gameData, string cache, string session, string build)
    {
        var ticket = Path.Combine(session, TicketName);
        try
        {
            File.Delete(ticket);
            using var data = new GameDataReader(gameData);
            var key = new ResourceKey(ResourceTypes.Texture, Texture);
            if (!data.Find([key]).TryGetValue(key, out var at) || at.MainSize != 0xC0 + 148 ||
                at.GpuSize != ChainBytes - TopBytes || at.StreamSize != ChainBytes) return false;
            var parts = data.Read(at);
            if (Pixels(parts) is not { } pixels) return false;
            using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            hash.AppendData(Encoding.UTF8.GetBytes("ArmorySkull/1:" + build + "\0"));
            hash.AppendData(parts.Main);
            hash.AppendData(parts.Gpu);
            hash.AppendData(parts.Stream);
            var tag = Convert.ToHexString(hash.GetHashAndReset());
            Directory.CreateDirectory(cache);
            var art = Path.Combine(cache, tag + ".rgba");
            if (!File.Exists(art) || new FileInfo(art).Length != pixels.Length || !File.ReadAllBytes(art).AsSpan().SequenceEqual(pixels))
                WriteAtomic(art, pixels);
            WriteAtomic(ticket, Encoding.ASCII.GetBytes(tag));
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or OverflowException or IndexOutOfRangeException)
        {
            return false;
        }
    }

    internal static byte[]? Pixels(ResourceParts parts)
    {
        if (parts.Main.Length != 0xC0 + 148 || parts.Stream.Length != ChainBytes || parts.Gpu.Length != ChainBytes - TopBytes) return null;
        var dds = parts.Main.AsSpan(0xC0);
        if (!dds[..4].SequenceEqual("DDS "u8) || BinaryPrimitives.ReadUInt32LittleEndian(dds[4..]) != 124 ||
            BinaryPrimitives.ReadUInt32LittleEndian(dds[12..]) != Side || BinaryPrimitives.ReadUInt32LittleEndian(dds[16..]) != Side ||
            BinaryPrimitives.ReadUInt32LittleEndian(dds[28..]) != 7 || !dds.Slice(84, 4).SequenceEqual("DX10"u8) ||
            BinaryPrimitives.ReadUInt32LittleEndian(dds[128..]) != 77 || BinaryPrimitives.ReadUInt32LittleEndian(dds[132..]) != 3 ||
            BinaryPrimitives.ReadUInt32LittleEndian(dds[140..]) != 1 || !parts.Stream.AsSpan(TopBytes).SequenceEqual(parts.Gpu)) return null;
        // The GPU part starts at the 32x32 mip. Only the full stream contains the stock 64x64 image.
        var pixels = EditorIcons.Decode(new EditorIcons.Page(parts.Stream, Side, Side, 77), 0, 0, Side, Side);
        if (pixels != null)
            for (var i = 3; i < pixels.Length; i += 4) if (pixels[i] != 0) return pixels;
        return null;
    }

    static void WriteAtomic(string path, byte[] bytes)
    {
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try { File.WriteAllBytes(temporary, bytes); File.Move(temporary, path, true); }
        finally { File.Delete(temporary); }
    }
}
