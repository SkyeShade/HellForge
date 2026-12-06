using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// Mod presets (the Mods page's PRESETS card, HellForge.Cli's mod-preset; docs/mods.md "Presets"): named mod sets in
// <installation>/mods/hellforge-presets.json. A preset only switches and orders the installed mods: it never installs or
// deletes one, and a mod it has on that is not installed is listed as missing. The file is not one of a kept version's
// swapped data entries (KeptVersions.DataEntries), so every version sees the same presets.
public static class ModPresets
{
    public const string FileName = "hellforge-presets.json";
    public const int MaxName = 64;
    // Presets and lists come from other players too (ModList): far more than anyone has installed is not a mod list.
    public const int MaxMods = 2000;

    // A mod as a preset or a mod list names it: enough to find it again when it is missing (Url: the manifest's "url").
    public sealed record Entry(string Id, string Name, string Version, bool On, string? Url = null);

    public sealed record Preset(string Name, IReadOnlyList<Entry> Mods)
    {
        public int On => Mods.Count(m => m.On);
    }

    // What switching to a preset changes, shown before it is done. Order is the whole new order, top first.
    public sealed record Plan(Preset Preset, List<ModManifest> TurnOn, List<ModManifest> TurnOff, List<Entry> Missing, bool Reorders, List<string> Order)
    {
        public bool Changes => TurnOn.Count > 0 || TurnOff.Count > 0 || Reorders;
    }

    // An unreadable file throws rather than reading as empty: the next save would otherwise write over the player's presets.
    public static List<Preset> Read(string modsFolder)
    {
        var path = Path.Combine(modsFolder, FileName);
        if (!File.Exists(path)) return [];
        try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            if (!document.RootElement.TryGetProperty("presets", out var list) || list.ValueKind != JsonValueKind.Array)
                throw new InvalidDataException("it has no \"presets\" list");
            var presets = new List<Preset>();
            foreach (var item in list.EnumerateArray())
                if (ReadPreset(item) is { } preset && Find(presets, preset.Name) == null) presets.Add(preset);
            return presets;
        }
        catch (JsonException error) { throw new InvalidDataException($"{path} could not be read ({error.Message}). Fix or delete it to use presets.", error); }
        catch (InvalidDataException error) { throw new InvalidDataException($"{path} could not be read ({error.Message}). Fix or delete it to use presets.", error); }
    }

    static Preset? ReadPreset(JsonElement item)
    {
        if (item.ValueKind != JsonValueKind.Object || Text(item, "name") is not { } name || Clean(name) is not { Length: > 0 } clean) return null;
        return new(clean, ReadEntries(item, defaultOn: false));
    }

    // A preset's or a list's "mods": each with a mod id; the rest is left out.
    internal static List<Entry> ReadEntries(JsonElement owner, bool defaultOn)
    {
        var entries = new List<Entry>();
        if (!owner.TryGetProperty("mods", out var mods) || mods.ValueKind != JsonValueKind.Array) return entries;
        foreach (var e in mods.EnumerateArray())
        {
            if (entries.Count == MaxMods) throw new InvalidDataException($"it lists more than {MaxMods} mods");
            if (e.ValueKind != JsonValueKind.Object || Text(e, "id") is not { } id || !ModCatalog.IsModId(id) || entries.Any(x => x.Id == id)) continue;
            var on = e.TryGetProperty("on", out var o) ? o.ValueKind == JsonValueKind.True : defaultOn;
            entries.Add(new(id, Clean(Text(e, "name") ?? id), Clean(Text(e, "version") ?? ""), on, ModCatalog.WebAddress(Text(e, "url"))));
        }
        return entries;
    }

    static string? Text(JsonElement owner, string name) =>
        owner.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    // Names from another player's file are shown on the page: one line, and not too long for a row.
    internal static string Clean(string text)
    {
        var line = new string([.. text.Select(c => char.IsControl(c) ? ' ' : c)]).Trim();
        return line.Length > MaxName ? line[..MaxName].TrimEnd() : line;
    }

    public static Preset? Find(IEnumerable<Preset> presets, string name) =>
        presets.FirstOrDefault(p => p.Name.Equals(name.Trim(), StringComparison.OrdinalIgnoreCase));

    // The name as saved: trimmed, 1 to MaxName characters, one line.
    public static string CheckName(string name)
    {
        var trimmed = name.Trim();
        if (trimmed.Length == 0) throw new ArgumentException("A preset needs a name.");
        if (trimmed.Length > MaxName) throw new ArgumentException($"A preset's name is at most {MaxName} characters.");
        if (trimmed.Any(char.IsControl)) throw new ArgumentException("A preset's name is one line of text.");
        return trimmed;
    }

    // The mods as they are now (top first, as ModCatalog.Load lists them), under a name; a preset of that name is replaced
    // in its place. Local Stats is left out: it is always on.
    public static Preset Save(string modsFolder, string name, IReadOnlyList<ModManifest> mods)
    {
        var preset = new Preset(CheckName(name), [.. mods.Where(m => m.Id != ModCatalog.LocalStatsId)
            .Select(m => new Entry(m.Id, m.Name, m.Version, m.Enabled, m.Url))]);
        var presets = Read(modsFolder);
        var at = presets.FindIndex(p => p.Name.Equals(preset.Name, StringComparison.OrdinalIgnoreCase));
        if (at >= 0) presets[at] = preset;
        else presets.Add(preset);
        Write(modsFolder, presets);
        return preset;
    }

    // A preset made elsewhere (an imported mod list), under its own name or, when that is taken, "<name> (2)" and so on.
    public static Preset Add(string modsFolder, Preset preset)
    {
        var presets = Read(modsFolder);
        var basis = CheckName(preset.Name);
        var name = basis;
        for (var n = 2; Find(presets, name) != null; n++)
        {
            var suffix = $" ({n})";
            name = (basis.Length + suffix.Length > MaxName ? basis[..(MaxName - suffix.Length)].TrimEnd() : basis) + suffix;
        }
        var added = preset with { Name = name };
        presets.Add(added);
        Write(modsFolder, presets);
        return added;
    }

    public static void Rename(string modsFolder, string from, string to)
    {
        var presets = Read(modsFolder);
        var preset = Find(presets, from) ?? throw new ArgumentException($"No preset named {from}.");
        var name = CheckName(to);
        if (Find(presets, name) is { } other && other != preset) throw new ArgumentException($"A preset named {other.Name} exists already.");
        presets[presets.IndexOf(preset)] = preset with { Name = name };
        Write(modsFolder, presets);
    }

    public static void Delete(string modsFolder, string name)
    {
        var presets = Read(modsFolder);
        var preset = Find(presets, name) ?? throw new ArgumentException($"No preset named {name}.");
        presets.Remove(preset);
        Write(modsFolder, presets);
    }

    // What switching to the preset would change in the installed mods (top first, as ModCatalog.Load lists them): the mods
    // it has on are on and every other one off, in its order; mods it never knew go below its own, as they are now.
    // Local Stats and mods HellForge never loads (Unsupported) keep their state.
    public static Plan Compare(Preset preset, IReadOnlyList<ModManifest> mods)
    {
        var wanted = preset.Mods.ToDictionary(e => e.Id, StringComparer.Ordinal);
        var installed = mods.Select(m => m.Id).ToHashSet(StringComparer.Ordinal);
        var turnOn = new List<ModManifest>();
        var turnOff = new List<ModManifest>();
        foreach (var mod in mods.Where(m => m.Id != ModCatalog.LocalStatsId && m.Unsupported == null))
        {
            var on = wanted.TryGetValue(mod.Id, out var entry) && entry.On;
            if (on && !mod.Enabled) turnOn.Add(mod);
            else if (!on && mod.Enabled) turnOff.Add(mod);
        }
        var missing = preset.Mods.Where(e => e.On && !installed.Contains(e.Id)).ToList();
        var order = preset.Mods.Select(e => e.Id).Where(installed.Contains).Concat(mods.Select(m => m.Id).Where(id => !wanted.ContainsKey(id))).ToList();
        var reorders = !ModCatalog.Ordered(mods, order).Select(m => m.Id).SequenceEqual(mods.Select(m => m.Id));
        return new(preset, turnOn, turnOff, missing, reorders, order);
    }

    // Switches to the preset as the mods folder is now (not as a plan shown earlier found it): one write of
    // hellforge-mods.json (ModSettings.SetList). Returns what changed.
    public static Plan Apply(string modsFolder, string name)
    {
        var preset = Find(Read(modsFolder), name) ?? throw new ArgumentException($"No preset named {name}.");
        var plan = Compare(preset, ModCatalog.Load(modsFolder).Mods);
        if (plan.Changes)
            ModSettings.SetList(modsFolder, plan.TurnOn.Select(m => m.Id), plan.TurnOff.Select(m => m.Id), plan.Reorders ? plan.Order : null);
        return plan;
    }

    static void Write(string modsFolder, List<Preset> presets)
    {
        var root = new JsonObject
        {
            ["format"] = 1,
            ["presets"] = new JsonArray([.. presets.Select(p => (JsonNode?)new JsonObject
            {
                ["name"] = p.Name,
                ["mods"] = new JsonArray([.. p.Mods.Select(e => (JsonNode?)EntryJson(e, withOn: true))])
            })])
        };
        WriteAtomically(Path.Combine(modsFolder, FileName), root);
    }

    internal static JsonObject EntryJson(Entry e, bool withOn)
    {
        var json = new JsonObject { ["id"] = e.Id, ["name"] = e.Name, ["version"] = e.Version };
        if (withOn) json["on"] = e.On;
        if (e.Url != null) json["url"] = e.Url;
        return json;
    }

    internal static void WriteAtomically(string path, JsonObject root)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!);
        // a friend reads a mod list: apostrophes and accented names as they are, not as \u escapes
        var text = root.ToJsonString(new JsonSerializerOptions { WriteIndented = true, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
        File.WriteAllText(path + ".tmp", text + "\n");
        File.Move(path + ".tmp", path, overwrite: true);
    }
}
