using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// Where the Mods page's settings live: each profile's list, and the settings every profile shares. An installation from
// before profiles keeps its one list in mods/hellforge-mods.json; reading it moves the list into the selected profile.
public static partial class ModSettings
{
    // The selected profile's folder (launcher-settings.json's selectedProfile), or null when the installation has no such
    // profile folder: a bare mods folder in a test, or a build in the repository. Its list then stays in the shared file, as
    // it did before profiles, so callers with only a mods folder keep working.
    public static string? ProfileFolder(string modsFolder)
    {
        var root = Path.GetDirectoryName(Path.GetFullPath(modsFolder));
        if (root == null) return null;
        var name = ProfileStore.DefaultName;
        if (SessionFiles.ReadJson(Path.Combine(root, "launcher-settings.json")) is { } settings &&
            SessionFiles.Text(settings, "selectedProfile") is { Length: > 0 } selected) name = selected;
        if (!ProfileStore.IsValidName(name)) return null;
        var folder = Path.Combine(root, "profiles", name);
        if (Directory.Exists(folder)) return folder;
        // The selected profile may not have been created yet, while an earlier one is the installation's only profile:
        // its list is then the one to use, as an installation's first list is.
        var folders = ProfileFolders(modsFolder).Take(2).ToList();
        return folders.Count == 1 ? folders[0] : null;
    }

    // Every profile folder of the installation: a mod that appeared during a session is switched off in all of them.
    public static IEnumerable<string> ProfileFolders(string modsFolder)
    {
        var root = Path.GetDirectoryName(Path.GetFullPath(modsFolder));
        if (root == null) yield break;
        var profiles = Path.Combine(root, "profiles");
        if (!Directory.Exists(profiles)) yield break;
        foreach (var folder in Directory.GetDirectories(profiles))
            if (ProfileStore.IsValidName(Path.GetFileName(folder))) yield return folder;
    }

    // The selected profile's list and the installation's shared settings.
    public static State Read(string modsFolder) => Read(modsFolder, ProfileFolder(modsFolder));

    // profileFolder: the profile whose list to read; null reads the list from the shared file (an installation without
    // profiles, or a bare mods folder). An existing installation's single list moves into its selected profile here, once,
    // and the shared file keeps only the settings every profile shares.
    public static State Read(string modsFolder, string? profileFolder)
    {
        var state = new State(new HashSet<string>(StringComparer.Ordinal), [], new Dictionary<string, CosmeticPacks.Choice>(StringComparer.Ordinal));
        var shared = ReadFile(SharedPath(modsFolder));
        if (shared is { } root)
        {
            AddTexts(root, "blocked", state.Blocked);
            ReadTrusted(root, state);
            ReadSwitches(root, state);
        }
        var list = shared;
        if (profileFolder != null)
        {
            var profilePath = Path.Combine(profileFolder, ProfileFileName);
            if (File.Exists(profilePath)) list = ReadFile(profilePath);
            else if (shared is { } old && HasList(old))
            {
                // Only a profile without a list of its own takes the old one, so a profile made later keeps its own.
                ReadList(old, state);
                Migrate(modsFolder, profileFolder, state);
                list = null;
            }
            else list = null;
        }
        if (list is { } source) ReadList(source, state);
        return state;
    }

    static void ReadList(JsonElement root, State state)
    {
        AddTexts(root, "disabled", state.Disabled);
        ReadOrder(root, state);
        ReadPacks(root, state);
        state.ImportDone = root.TryGetProperty("importDone", out var imported) && imported.ValueKind == JsonValueKind.True;
    }

    // A settings file as an object; a missing, unreadable or malformed one is none.
    static JsonElement? ReadFile(string path)
    {
        try
        {
            if (!File.Exists(path)) return null;
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            return document.RootElement.ValueKind == JsonValueKind.Object ? document.RootElement.Clone() : null;
        }
        catch (Exception error) when (error is JsonException or IOException or UnauthorizedAccessException) { return null; }
    }

    // The file the installation's settings are in: the current name, or the one from before the rename.
    static string SharedPath(string modsFolder)
    {
        var path = Path.Combine(modsFolder, FileName);
        return File.Exists(path) || !File.Exists(Path.Combine(modsFolder, LegacyFileName)) ? path : Path.Combine(modsFolder, LegacyFileName);
    }

    // Whether a file still holds a mod list (a version from before profiles).
    static bool HasList(JsonElement root) =>
        root.TryGetProperty("disabled", out _) || root.TryGetProperty("order", out _) ||
        root.TryGetProperty("packs", out _) || root.TryGetProperty("importDone", out _);

    // An installation from before profiles: its one list becomes the selected profile's, and the shared file loses it.
    // Called only for a profile without a mods.json; the shared file keeps the shared settings either way.
    static void Migrate(string modsFolder, string profileFolder, State state)
    {
        try
        {
            WriteProfile(profileFolder, state);
            WriteShared(modsFolder, state, includeList: false);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }

    static void Change(string modsFolder, Action<State> change) => Change(modsFolder, ProfileFolder(modsFolder), change);

    static void Change(string modsFolder, string? profileFolder, Action<State> change)
    {
        var state = Read(modsFolder, profileFolder);
        change(state);
        Directory.CreateDirectory(modsFolder);
        WriteShared(modsFolder, state, includeList: profileFolder == null);
        if (profileFolder != null) WriteProfile(profileFolder, state);
    }

    // The installation's settings, without the list when a profile holds it.
    static void WriteShared(string modsFolder, State state, bool includeList)
    {
        var path = Path.Combine(modsFolder, FileName);
        var root = new JsonObject { ["format"] = 1 };
        if (includeList) AddList(root, state);
        root["blocked"] = new JsonArray([.. state.Blocked.Order(StringComparer.Ordinal).Select(id => (JsonNode?)id)]);
        root["trusted"] = new JsonArray([.. state.Trusted.Select(t => (JsonNode?)t.ToJson())]);
        root["share"] = state.Share;
        root["showEditedStats"] = state.ShowEditedStats;
        root["listPublic"] = state.ListPublic;
        root["hostStats"] = state.HostStats;
        // Written only when the player chose, so "never chosen" survives a round trip and the sandbox default applies. The
        // old playWithStrangers key is not written; a legacy value is migrated to "on"/"off" by the next save.
        if (state.PlayWithStrangers is { } chosen) root["strangers"] = chosen ? "on" : "off";
        if (state.LiveChanges) root["liveChanges"] = true;
        if (state.StrangersWarned) root["strangersWarned"] = true;
        if (state.ForgeCreditChance is { } forgeCredits) root["forgeCreditChance"] = forgeCredits;
        var text = root.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
        File.WriteAllText(path + ".tmp", text);
        LastWritten = text;
        File.Move(path + ".tmp", path, overwrite: true);
        File.Delete(Path.Combine(modsFolder, LegacyFileName));
    }

    // One profile's list; the settings every profile shares stay in the installation's file.
    static void WriteProfile(string profileFolder, State state)
    {
        Directory.CreateDirectory(profileFolder);
        var path = Path.Combine(profileFolder, ProfileFileName);
        var root = new JsonObject { ["format"] = 1 };
        AddList(root, state);
        var text = root.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
        File.WriteAllText(path + ".tmp", text);
        File.Move(path + ".tmp", path, overwrite: true);
    }

    static void AddList(JsonObject root, State state)
    {
        root["disabled"] = new JsonArray([.. state.Disabled.Order(StringComparer.Ordinal).Select(id => (JsonNode?)id)]);
        root["order"] = new JsonArray([.. state.Order.Select(id => (JsonNode?)id)]);
        root["packs"] = new JsonObject(state.Choices.OrderBy(c => c.Key, StringComparer.Ordinal).Select(c => KeyValuePair.Create(c.Key, (JsonNode?)new JsonObject
        {
            ["off"] = new JsonArray([.. c.Value.Off.Order(StringComparer.Ordinal).Select(o => (JsonNode?)o)]),
            ["sub"] = new JsonObject(c.Value.Sub.OrderBy(s => s.Key, StringComparer.Ordinal).Select(s => KeyValuePair.Create(s.Key, (JsonNode?)s.Value)))
        })));
        if (state.ImportDone) root["importDone"] = true;
    }
}
