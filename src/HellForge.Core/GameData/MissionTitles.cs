using System.Buffers.Binary;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;

namespace HellForge.Core.GameData;

// A local catalogue of the stock titles the editor's mission rows reference. It is made from the player's data,
// not shipped; a missing or inconsistent translation does not become a new mission type.
public static class MissionTitles
{
    public const string FileName = "mission-titles.json";
    public const string IndexFileName = "mission-title-index.bin";
    const int MaxIndexTitles = 250_000, MaxIndexBytes = 32 << 20;
    const long MaxSourceBytes = 256L << 20;
    const uint IndexBuild = 25480438;
    const uint English = 0x03F97B57, AlternateEnglish = 0x6F4515CB;
    const int MaxTitles = 162, MaxTitleBytes = 192;
    static readonly Encoding Utf8 = new UTF8Encoding(false, true);

    // Resolve only IDs supplied by the supported mission catalogue, not unrelated game strings.
    public static IReadOnlyDictionary<uint, string> Resolve(IEnumerable<uint> titleIds, IEnumerable<byte[]> tables)
    {
        var wanted = titleIds.Where(id => id != 0).Distinct().Take(MaxTitles + 1).ToHashSet();
        if (wanted.Count == 0 || wanted.Count > MaxTitles) return new Dictionary<uint, string>();
        var values = new Dictionary<(uint Language, uint Id), string?>();
        foreach (var table in tables) Merge(table, wanted, values);
        var result = new SortedDictionary<uint, string>();
        foreach (var id in wanted)
        {
            if (!values.TryGetValue((English, id), out var title)) values.TryGetValue((AlternateEnglish, id), out title);
            if (title != null) result.Add(id, title);
        }
        return result;
    }

    static uint Number(byte[] bytes, int at) => BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(at, 4));

    static void Merge(byte[] table, HashSet<uint>? wanted, Dictionary<(uint Language, uint Id), string?> values)
    {
        if (table.Length < 16 || Number(table, 12) is not (English or AlternateEnglish)) return;
        var count = Number(table, 8);
        var start = 16L + 8L * count;
        if (count == 0 || start > table.Length) return;
        var language = Number(table, 12);
        for (var i = 0; i < count; i++)
        {
            var id = Number(table, 16 + 4 * i);
            if (id == 0 || (wanted != null && !wanted.Contains(id))) continue;
            var offset = Number(table, 16 + 4 * ((int)count + i));
            if (offset < start || offset >= table.Length || ReadTitle(table, (int)offset) is not { } text) continue;
            MergeValue(values, (language, id), text, wanted == null);
        }
    }

    static void MergeValue(Dictionary<(uint Language, uint Id), string?> values, (uint Language, uint Id) key, string text, bool indexing)
    {
        if (values.TryGetValue(key, out var prior) && prior != text) values[key] = null;
        else values.TryAdd(key, text);
        if (indexing && values.Count > 2 * MaxIndexTitles)
            throw new InvalidDataException("Too many string entries for the mission title index.");
    }

    static string? ReadTitle(byte[] bytes, int offset)
    {
        var length = bytes.AsSpan(offset, Math.Min(MaxTitleBytes, bytes.Length - offset)).IndexOf((byte)0);
        if (length < 1) return null;
        string text;
        try { text = Utf8.GetString(bytes, offset, length).Trim(); }
        catch (DecoderFallbackException) { return null; }
        return text.Length > 0 && !text.Any(char.IsControl) ? text : null;
    }

    public static int WriteIndex(IEnumerable<byte[]> tables, Stream output, CancellationToken token)
    {
        var values = new Dictionary<(uint Language, uint Id), string?>();
        long bytes = 0;
        foreach (var table in tables)
        {
            token.ThrowIfCancellationRequested();
            bytes += table.Length;
            if (bytes > MaxSourceBytes) throw new InvalidDataException("Mission title source exceeds its size limit.");
            Merge(table, null, values);
        }
        var titles = new SortedDictionary<uint, byte[]>();
        foreach (var ((language, id), text) in values)
        {
            token.ThrowIfCancellationRequested();
            if (text == null || (language == AlternateEnglish && values.ContainsKey((English, id)))) continue;
            var data = Utf8.GetBytes(text);
            if (data.Length is > 0 and < MaxTitleBytes) titles.Add(id, data);
        }
        var start = 24L + 12L * titles.Count;
        if (titles.Count is 0 or > MaxIndexTitles || start + titles.Values.Sum(data => (long)data.Length) >= MaxIndexBytes)
            throw new InvalidDataException("Mission title index exceeds its bounds or has no usable strings.");
        using var writer = new BinaryWriter(output, Utf8, leaveOpen: true);
        writer.Write("HFMTIDX\0"u8);
        writer.Write(1u);
        writer.Write(IndexBuild);
        writer.Write(titles.Count);
        writer.Write((int)start);
        foreach (var (id, data) in titles)
        {
            writer.Write(id);
            writer.Write((int)start);
            writer.Write(data.Length);
            start += data.Length;
        }
        foreach (var data in titles.Values) writer.Write(data);
        return titles.Count;
    }

    static string Fingerprint(string root)
    {
        var build = SupportedBuild.Current;
        var fingerprint = new StringBuilder("1|").Append(build.BuildId).Append('|').Append(build.GameDllSha256);
        foreach (var file in build.Files.Where(file => file.Path.StartsWith("data/", StringComparison.Ordinal)))
        {
            var path = Path.Combine(root, file.Path);
            if (File.Exists(path + GameSettings.OriginalSuffix)) path += GameSettings.OriginalSuffix;
            var info = new FileInfo(path);
            fingerprint.Append('|').Append(file.Path).Append(':').Append(info.Length).Append(':')
                .Append(info.LastWriteTimeUtc.Ticks);
        }
        return Convert.ToHexString(SHA256.HashData(Utf8.GetBytes(fingerprint.ToString())));
    }

    internal static void SyncIndex(string root, string folder, Action<string>? log)
    {
        if (SupportedBuild.Current.BuildId != IndexBuild.ToString(CultureInfo.InvariantCulture)) return;
        var index = Path.Combine(folder, IndexFileName);
        var stamp = index + ".stamp";
        var fingerprint = Fingerprint(root);
        if (File.Exists(index) && new FileInfo(index).Length is > 24 and < MaxIndexBytes &&
            File.Exists(stamp) && new FileInfo(stamp).Length == 64 && File.ReadAllText(stamp) == fingerprint) return;
        File.Delete(index);
        File.Delete(stamp);
        var suffix = "." + Guid.NewGuid().ToString("N") + ".partial";
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(20));
            using var game = new GameDataReader(Path.Combine(root, "data"));
            var tables = IndexTables(game, timeout.Token);
            int count;
            using (var output = new FileStream(index + suffix, FileMode.CreateNew))
                count = WriteIndex(tables, output, timeout.Token);
            if (Fingerprint(root) != fingerprint) return;
            File.WriteAllText(stamp + suffix, fingerprint);
            File.Move(index + suffix, index, overwrite: true);
            File.Move(stamp + suffix, stamp, overwrite: true);
            log?.Invoke($"In-game editor: {count} local string entries indexed for mission titles.");
        }
        finally
        {
            File.Delete(index + suffix);
            File.Delete(stamp + suffix);
        }
    }

    static IEnumerable<byte[]> IndexTables(GameDataReader game, CancellationToken token)
    {
        foreach (var at in game.Every(ResourceTypes.Hash("strings")).SelectMany(entry => entry.Value))
        {
            token.ThrowIfCancellationRequested();
            if (at.MainSize > 32u << 20)
                throw new InvalidDataException("A string resource exceeds the mission title input limit.");
            yield return game.Read(at with { StreamSize = 0, GpuSize = 0 }).Main;
        }
    }

    // Write an install-specific file for the editor, once the matching local title IDs are known.
    public static int Write(GameDataReader game, IEnumerable<uint> titleIds, string folder)
    {
        var type = ResourceTypes.Hash("strings");
        var tables = game.Every(type).SelectMany(entry => entry.Value).Select(at => game.Read(at).Main);
        var titles = Resolve(titleIds, tables);
        var document = new JsonObject { ["format"] = 1, ["build"] = SupportedBuild.Current.BuildId, ["titles"] = new JsonObject() };
        foreach (var (id, title) in titles) document["titles"]![id.ToString(CultureInfo.InvariantCulture)] = title;
        var file = Path.Combine(folder, FileName);
        File.WriteAllText(file + ".partial", document.ToJsonString() + "\n");
        File.Move(file + ".partial", file, overwrite: true);
        return titles.Count;
    }
}
