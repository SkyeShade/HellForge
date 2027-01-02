using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace HellForge.Core;

// Narrow bridge for the editor's item snapshots. The session gets copies. It returns new snapshots and explicit
// tombstones; an omitted file (for example, a file skipped by the native sandbox transport) never means deletion.
public static class SandboxItemPresets
{
    const int MaxFields = 4096, MaxFileBytes = (64 << 20) - 1;
    const long MaxBytes = 512L << 20;
    const double MaxStoredStatusStrength = 3.4e38; // Matches the editor status JSON decoder.
    const string Format = "hellforge-item-preset", StatusRows = "custom_status_overrides";
    static readonly UTF8Encoding Utf8 = new(false, true);

    public sealed record Seeded(IReadOnlyDictionary<string, string> Files, int Refused);
    public sealed record Applied(int Saved, int Deleted, int Refused);

    sealed record Field(string Category, string Target, string Key, double Value, string? Reference = null);

    sealed record Snapshot(string Item, string Name, List<Field> Fields, JsonElement? Statuses)
    {
        public byte[] Bytes()
        {
            // Write UTF-8 names directly, including supplementary characters; the native JSON reader decodes
            // one \u escape at a time rather than folding a surrogate pair into a single code point.
            var text = new StringBuilder("{\"format\":\"" + Format + "\",\"version\":")
                .Append(Statuses.HasValue ? "2" : "1").Append(",\"item\":")
                .Append(Quote(Item)).Append(",\"name\":").Append(Quote(Name)).Append(",\"fields\":[");
            for (int i = 0; i < Fields.Count; i++)
            {
                if (i != 0) text.Append(',');
                var f = Fields[i];
                text.Append("{\"category\":").Append(Quote(f.Category)).Append(",\"target\":").Append(Quote(f.Target))
                    .Append(",\"key\":").Append(Quote(f.Key)).Append(",\"value\":")
                    .Append(f.Reference == null ? f.Value.ToString("R", CultureInfo.InvariantCulture) : Quote(f.Reference)).Append('}');
            }
            text.Append(']');
            if (Statuses is { } typed) text.Append(",\"").Append(StatusRows).Append("\":").Append(typed.GetRawText());
            return Utf8.GetBytes(text.Append("}\n").ToString());
        }
    }

    static string Quote(string value)
    {
        var text = new StringBuilder("\"");
        foreach (char c in value)
        {
            if (c is '"' or '\\') text.Append('\\').Append(c);
            else if (c < ' ') text.Append("\\u").Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
            else text.Append(c);
        }
        return text.Append('"').ToString();
    }

    sealed class Budget
    {
        long bytes;
        public int Refused { get; private set; }
        public bool Take(byte[] content)
        {
            if (content.Length > MaxFileBytes || content.Length > MaxBytes - bytes) { Refused++; return false; }
            bytes += content.Length;
            return true;
        }
    }

    public static Seeded Seed(string mods, string sandboxStats)
    {
        var source = InstalledItems(mods);
        var destination = SessionItems(sandboxStats);
        var seeded = new Dictionary<string, string>(StringComparer.Ordinal);
        var budget = new Budget();
        int refused = 0;
        foreach (var group in Groups(LocalInstall.NoLinks(source, mods)))
            foreach (var file in group.Where(file => !file.Deleted))
            {
                var content = Read(file.Path, mods, file.Item, file.Typed)?.Bytes();
                if (content == null) { refused++; continue; }
                if (!budget.Take(content)) continue;
                var directory = SafeDirectory(destination, sandboxStats, file.Segment);
                var name = file.SavedName;
                if (WriteNew(Path.Combine(directory, name), content)) seeded.Add(file.Key, Digest(content));
                else refused++;
            }
        return new(seeded, refused + budget.Refused);
    }

    public static Applied Apply(string sandboxStats, string mods, Seeded seeded)
    {
        var batch = new ApplyBatch(sandboxStats, mods, seeded);
        foreach (var group in Groups(LocalInstall.NoLinks(SessionItems(sandboxStats), sandboxStats)))
            batch.ApplyGroup(group);
        return batch.Result();
    }

    sealed class ApplyBatch(string sandboxStats, string mods, Seeded seeded)
    {
        readonly Budget budget = new();
        int saved, deleted, refused;

        public Applied Result() => new(saved, deleted, refused + budget.Refused);

        public void ApplyGroup(List<PresetFile> group)
        {
            // Ordinary saves create new IDs, never edit an existing snapshot. No work for the usual unchanged item.
            var changes = group.Where(file => file.Deleted == seeded.Files.ContainsKey(file.Key));
            GroupWriter? writer = null;
            bool lockBusy = false;
            try
            {
                foreach (var file in changes.OrderByDescending(file => file.Deleted))
                {
                    if (lockBusy) { refused++; continue; }
                    var snapshot = Read(file.Path, sandboxStats, file.Item, file.Typed);
                    if (snapshot == null) { refused++; continue; }
                    var content = snapshot.Bytes();
                    if (!budget.Take(content)) continue;
                    writer ??= GroupWriter.TryOpen(mods, file);
                    if (writer == null) { lockBusy = true; refused++; continue; }
                    if (!writer.Apply(file, snapshot.Name, content, seeded.Files.GetValueOrDefault(file.Key))) refused++;
                    else if (file.Deleted) deleted++;
                    else saved++;
                }
            }
            finally { writer?.Dispose(); }
        }
    }

    sealed class GroupWriter : IDisposable
    {
        readonly string mods, directory;
        readonly FileStream writer;
        readonly HashSet<string> names;

        GroupWriter(string mods, string directory, FileStream writer, HashSet<string> names)
        {
            this.mods = mods;
            this.directory = directory;
            this.writer = writer;
            this.names = names;
        }

        public static GroupWriter? TryOpen(string mods, PresetFile first)
        {
            const int WindowsSharingViolation = unchecked((int)0x80070020), LinuxWouldBlock = 11;
            var directory = SafeDirectory(InstalledItems(mods), mods, first.Segment);
            var path = LocalInstall.NoLinks(Path.Combine(directory, "write.lock"), mods);
            FileStream writer;
            try { writer = File.Open(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
            catch (IOException error) when (OperatingSystem.IsWindows() && error.HResult == WindowsSharingViolation ||
                OperatingSystem.IsLinux() && error.HResult == LinuxWouldBlock) { return null; }
            try { return new GroupWriter(mods, directory, writer, ExistingNames(directory, mods, first.Item)); }
            catch { writer.Dispose(); throw; }
        }

        public bool Apply(PresetFile file, string name, byte[] content, string? original)
        {
            var destination = Path.Combine(directory, file.SavedName);
            if (file.Deleted) return original != null && Delete(file, destination, mods, original, content, names);
            if (names.Contains(name) || !WriteNew(destination, content)) return false;
            names.Add(name);
            return true;
        }

        public void Dispose() => writer.Dispose();
    }

    static bool Delete(PresetFile file, string destination, string mods, string original, byte[] tombstone, HashSet<string> names)
    {
        // Same ID and contents as when seeded; never remove a file replaced by another process or infer deletion
        // from a missing saved copy. In a real session the editor atomically renames p-<id>.json to d-<id>.json.
        if (Digest(tombstone) != original || EntryExists(Path.Combine(Path.GetDirectoryName(file.Path)!, file.SavedName)))
            return false;
        var existing = Read(destination, mods, file.Item, file.Typed);
        if (existing == null || Digest(existing.Bytes()) != original) return false;
        File.Delete(destination);
        names.Remove(existing.Name);
        return true;
    }

    static HashSet<string> ExistingNames(string directory, string mods, string item)
    {
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var file in LocalInstall.FilesNoLinks(directory, "*.json", recursive: false)
            .Select(path => ClassifyFile(path, "", item)).OfType<PresetFile>().Where(file => !file.Deleted).Take(SandboxFolders.MaxFiles))
            if (Read(file.Path, mods, item, file.Typed) is { } snapshot) names.Add(snapshot.Name);
        return names;
    }

    sealed record PresetFile(string Path, string Item, string Segment, string Id, bool Deleted, bool Typed)
    {
        public string Key => Segment + "/" + (Typed ? "q-" : "") + Id;
        public string SavedName => FileName(Typed ? 'q' : 'p', Id);
    }

    // Only two fixed levels and the editor's encoded names. No arbitrary traversal or copy of files such as locks.
    static IEnumerable<List<PresetFile>> Groups(string items)
    {
        if (!Directory.Exists(items)) yield break;
        int remaining = SandboxFolders.MaxFiles;
        foreach (var folder in Directory.EnumerateDirectories(items).Take(SandboxFolders.MaxFiles))
        {
            var segment = Path.GetFileName(folder);
            var item = DecodeItem(segment);
            if (item == null) continue;
            var files = FilesOf(folder, segment, item, ref remaining);
            if (files.Count > 0) yield return files;
            if (remaining <= 0) yield break;
        }
    }

    static List<PresetFile> FilesOf(string folder, string segment, string item, ref int remaining)
    {
        var files = new List<PresetFile>();
        foreach (var path in LocalInstall.FilesNoLinks(folder, recursive: false))
        {
            if (remaining-- <= 0) break;
            if (ClassifyFile(path, segment, item) is { } file) files.Add(file);
        }
        return files;
    }

    static PresetFile? ClassifyFile(string path, string segment, string item)
    {
        string name = Path.GetFileName(path);
        foreach (char prefix in "pdqr")
            if (IdOf(name, prefix) is { } id)
                return new(path, item, segment, id, prefix is 'd' or 'r', prefix is 'q' or 'r');
        return null;
    }

    static string? DecodeItem(string segment)
    {
        if (segment.Length is < 4 or > 242 || !segment.StartsWith("i-", StringComparison.Ordinal) ||
            segment.Length % 2 != 0 || !Hex(segment.AsSpan(2))) return null;
        try { return Utf8.GetString(Convert.FromHexString(segment.AsSpan(2))); }
        catch (DecoderFallbackException) { return null; }
    }

    static string? IdOf(string name, char prefix) => name.Length == 39 && name[0] == prefix && name[1] == '-' &&
        name.EndsWith(".json", StringComparison.Ordinal) && Hex(name.AsSpan(2, 32)) ? name.Substring(2, 32) : null;

    static bool Hex(ReadOnlySpan<char> value)
    {
        foreach (char c in value)
            if (c is not (>= '0' and <= '9' or >= 'a' and <= 'f')) return false;
        return true;
    }

    static Snapshot? Read(string path, string root, string item, bool typed)
    {
        try
        {
            using var doc = JsonDocument.Parse(ReadText(path, root));
            var node = doc.RootElement;
            if (node.ValueKind != JsonValueKind.Object || node.EnumerateObject().Count() != (typed ? 6 : 5) ||
                TextOf(node, "format") != Format || TextOf(node, "item") != item ||
                !node.TryGetProperty("version", out var version) || version.ValueKind != JsonValueKind.Number ||
                !version.TryGetDouble(out double number) || number != (typed ? 2 : 1) ||
                !node.TryGetProperty("fields", out var rows) || rows.ValueKind != JsonValueKind.Array)
                return null;
            var name = TextOf(node, "name");
            var fields = ParseFields(rows, typed);
            if (!ValidName(name) || fields == null) return null;
            if (!typed) return new(item, name, fields, null);
            return node.TryGetProperty(StatusRows, out var statuses) && ValidStatuses(statuses, MaxFields - fields.Count)
                ? new(item, name, fields, statuses.Clone()) : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or
            InvalidOperationException or JsonException or DecoderFallbackException or EncoderFallbackException) { return null; }
    }

    static List<Field>? ParseFields(JsonElement rows, bool typed)
    {
        if (rows.GetArrayLength() > MaxFields || (!typed && rows.GetArrayLength() == 0)) return null;
        var seen = new HashSet<(string, string, string)>();
        var fields = new List<Field>();
        foreach (var row in rows.EnumerateArray())
        {
            if (row.ValueKind != JsonValueKind.Object || row.EnumerateObject().Count() != 4) return null;
            var category = TextOf(row, "category");
            var target = TextOf(row, "target");
            var key = TextOf(row, "key");
            if (category.Length == 0 || target.Length == 0 || key.Length == 0 || !seen.Add((category, target, key)) ||
                !row.TryGetProperty("value", out var value)) return null;
            if (ParseFieldValue(category, target, key, value) is not { } field) return null;
            fields.Add(field);
        }
        return fields;
    }

    static Field? ParseFieldValue(string category, string target, string key, JsonElement value)
    {
        if (value.ValueKind == JsonValueKind.Number && value.TryGetDouble(out double number) && double.IsFinite(number))
            return new(category, target, key, number);
        if (value.ValueKind == JsonValueKind.String && StatsData.IsExplosionReference(key) &&
            value.GetString() is { } reference && Qualified(reference))
            return new(category, target, key, 0, reference);
        return null;
    }

    // Item presets transport exact typed identities, not an executable or a new Local Stats schema.
    // The native reader handles the same slot modes; keep stock spray hashes lossless and scoped.
    static bool ValidStatuses(JsonElement rows, int limit)
    {
        if (rows.ValueKind != JsonValueKind.Array || rows.GetArrayLength() == 0 || rows.GetArrayLength() > limit) return false;
        var seen = new HashSet<(string, string, uint)>();
        foreach (var row in rows.EnumerateArray())
        {
            if (row.ValueKind != JsonValueKind.Object || !DistinctStatusFields(row)) return false;
            string delivery = TextOf(row, "delivery");
            if (delivery is not ("hit" or "splash" or "area" or "native-area" or "beam" or "arc" or "spray") ||
                !UIntOf(row, "slot", out uint slot) || slot > 3 || ReadStatusSource(row, delivery) is not { } source ||
                !seen.Add((delivery, source, slot)) || !ValidStatusChoice(row, delivery)) return false;
        }
        return true;
    }

    static bool DistinctStatusFields(JsonElement row)
    {
        var keys = new HashSet<string>(StringComparer.Ordinal);
        return row.EnumerateObject().All(p =>
            (p.Name is "delivery" or "slot" or "stock_source" or "mod_source" or "mode" or "name" or "stock_status" or "strength") &&
            keys.Add(p.Name));
    }

    static bool UIntOf(JsonElement node, string key, out uint id)
    {
        id = 0;
        if (!node.TryGetProperty(key, out var field) || field.ValueKind != JsonValueKind.Number ||
            !field.TryGetDouble(out double n) || !double.IsFinite(n) || n < 0 || n > uint.MaxValue || Math.Truncate(n) != n) return false;
        id = (uint)n;
        return true;
    }

    internal static bool Qualified(string name)
    {
        int colon = name.IndexOf(':');
        return name.Length <= 191 && colon > 0 && colon < name.Length - 1 && name.LastIndexOf(':') == colon &&
            name.All(c => char.IsAsciiLetterOrDigit(c) || c is ':' or '.' or '-' or '_');
    }

    static string? ReadStatusSource(JsonElement row, string delivery)
    {
        bool mod = row.TryGetProperty("mod_source", out _), stock = row.TryGetProperty("stock_source", out _);
        if (mod == stock) return null;
        if (mod)
        {
            string name = TextOf(row, "mod_source");
            return Qualified(name) ? name : null;
        }
        if (delivery != "spray")
            return UIntOf(row, "stock_source", out uint id) && id > 0 ? id.ToString(CultureInfo.InvariantCulture) : null;
        string hex = TextOf(row, "stock_source");
        return hex.Length == 18 && hex.StartsWith("0x", StringComparison.Ordinal) &&
            ulong.TryParse(hex.AsSpan(2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out ulong resource) && resource != 0
            ? resource.ToString("x16", CultureInfo.InvariantCulture) : null;
    }

    static bool ValidStatusChoice(JsonElement row, string delivery)
    {
        if (!row.TryGetProperty("strength", out var number) || number.ValueKind != JsonValueKind.Number ||
            !number.TryGetDouble(out double strength) || !double.IsFinite(strength)) return false;
        string name = TextOf(row, "name");
        bool named = row.TryGetProperty("name", out var label), stock = row.TryGetProperty("stock_status", out _);
        bool namedStrength = strength > 0 && strength <= 1000 && (float)strength > 0;
        if (!row.TryGetProperty("mode", out _))
            return !stock && named && label.ValueKind == JsonValueKind.String && (name.Length == 0 ? strength == 0 : namedStrength && Qualified(name));
        if (delivery == "area") return false;
        return TextOf(row, "mode") switch
        {
            "inherit" or "empty" => !named && !stock && strength == 0,
            "stock" => !named && stock && UIntOf(row, "stock_status", out uint id) && id > 0 &&
                ValidStockStrength(delivery, id, number, strength),
            "custom" => named && !stock && namedStrength && Qualified(name),
            _ => false
        };
    }

    static bool ValidStockStrength(string delivery, uint id, JsonElement number, double strength) =>
        delivery == "native-area"
            ? id < 128 && strength is >= 0 and <= 1000 && Math.Truncate(strength) == strength
            : Math.Abs(strength) <= MaxStoredStatusStrength && number.TryGetSingle(out float stockStrength) &&
                float.IsFinite(stockStrength);

    static string TextOf(JsonElement node, string key) =>
        node.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : "";

    static bool ValidName(string name) => Utf8.GetByteCount(name) is > 0 and <= 96 &&
        name == name.Trim(' ', '\t', '\r', '\n') && name.All(c => c >= ' ' && c != '\u007f');

    static string ReadText(string path, string root)
    {
        if (OperatingSystem.IsLinux()) return SandboxFiles.ReadText(path, root, MaxFileBytes);
        using var file = File.OpenRead(LocalInstall.NoLinks(path, root));
        if (file.Length > MaxFileBytes) throw new InvalidDataException("The item preset is larger than the editor reads.");
        using var reader = new StreamReader(file, Utf8, detectEncodingFromByteOrderMarks: false);
        return reader.ReadToEnd();
    }

    static string SafeDirectory(string items, string root, string segment) =>
        Directory.CreateDirectory(LocalInstall.NoLinks(Path.Combine(items, segment), root)).FullName;
    static string InstalledItems(string mods) => Path.Combine(mods, BundledMods.EditorFolder, SandboxStats.PresetsName, "items");
    static string SessionItems(string stats) => Path.Combine(stats, SandboxStats.PresetsName, "items");
    static string FileName(char prefix, string id) => $"{prefix}-{id}.json";
    static string Digest(byte[] content) => Convert.ToHexString(SHA256.HashData(content));

    static bool EntryExists(string path)
    {
        try { File.GetAttributes(path); return true; }
        catch (FileNotFoundException) { return false; }
        catch (DirectoryNotFoundException) { return false; }
    }

    static bool WriteNew(string path, byte[] content)
    {
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var file = File.Open(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None)) file.Write(content);
            File.Move(temporary, path, overwrite: false);
            return true;
        }
        catch (IOException) when (EntryExists(path)) { return false; }
        finally { File.Delete(temporary); }
    }
}
