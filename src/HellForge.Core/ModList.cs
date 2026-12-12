using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// A mod list to send a friend (the Mods page's Export list, HellForge.Cli's mod-list; docs/mods.md "Presets"): the
// enabled mods, top first, with where each comes from when its manifest says (its "url") or that HellForge ships it.
// Imported, it becomes a preset with every listed mod on. The file comes from another player, so it is read as
// untrusted: only valid ids, one-line names, https:// links (ModPresets.ReadEntries).
public static class ModList
{
    public const string Kind = "hellforge-mod-list";
    public const string Extension = ".hellforge-mods.json";
    const long MaxBytes = 1024 * 1024;

    // The mods a list holds: the enabled ones HellForge loads, without Local Stats (the player's own editor changes).
    public static List<ModManifest> Exported(IEnumerable<ModManifest> mods) =>
        [.. mods.Where(m => m.Enabled && m.Unsupported == null && m.Id != ModCatalog.LocalStatsId)];

    public static void Write(string path, string name, IReadOnlyList<ModManifest> mods)
    {
        var root = new JsonObject
        {
            ["format"] = 1,
            ["kind"] = Kind,
            ["about"] = "A HellForge mod list, top first. HellForge's Mods page imports it as a preset (Presets, Import list); mods you lack show as missing.",
            ["name"] = ModPresets.CheckName(name),
            ["mods"] = new JsonArray([.. Exported(mods).Select(m =>
            {
                var entry = ModPresets.EntryJson(new(m.Id, m.Name, m.Version, true, m.Url), withOn: false);
                if (BundledMods.ShippedFiles(m.Folder) != null) entry["bundled"] = true;
                return (JsonNode?)entry;
            })])
        };
        ModPresets.WriteAtomically(path, root);
    }

    // The list as a preset (not saved yet), named as the list says, else after its file.
    public static ModPresets.Preset Read(string path)
    {
        if (new FileInfo(path).Length > MaxBytes) throw new InvalidDataException($"{Path.GetFileName(path)} is too big for a mod list.");
        try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("kind", out var kind) || kind.ValueKind != JsonValueKind.String || kind.GetString() != Kind)
                throw new InvalidDataException($"{Path.GetFileName(path)} is not a HellForge mod list.");
            var entries = ModPresets.ReadEntries(root, defaultOn: true);
            var named = root.TryGetProperty("name", out var n) && n.ValueKind == JsonValueKind.String ? n.GetString()! : "";
            var name = ModPresets.Clean(named) is { Length: > 0 } line ? line : ModPresets.Clean(FileStem(path));
            return new(name.Length > 0 ? name : "Imported list", entries);
        }
        catch (JsonException error) { throw new InvalidDataException($"{Path.GetFileName(path)} is not a HellForge mod list ({error.Message}).", error); }
    }

    static string FileStem(string path)
    {
        var name = Path.GetFileName(path);
        return name.EndsWith(Extension, StringComparison.OrdinalIgnoreCase) ? name[..^Extension.Length] : Path.GetFileNameWithoutExtension(name);
    }
}
