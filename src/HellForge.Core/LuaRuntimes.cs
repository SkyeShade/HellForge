using System.Text.Json;
using HellForge.Core.GameData;
using Requires = HellForge.Core.LuaDependencyOrder.Requires;

namespace HellForge.Core;

// The Lua runtimes Lua mods need, which players install themselves (HellForge bundles neither): Bingus Shared Loader runs
// every Lua mod, HD2Runtime the mods made for it (docs/lua-bridge.md). An enabled Lua mod without them does nothing, so
// the Mods page says so. HD2Runtime runs on HellForge only through HellForge's Lua bridge: one from before the bridge
// writes the game itself, over HellForge's own changes, and is reported too.
public static class LuaRuntimes
{
    public const string HD2RuntimeResource = "mods/skyeshade/hd2runtime";
    // The bridge an HD2Runtime build is made for ("hellforge": {"bridge": n} in its hd2runtime.json; hellforge_lua.h's
    // HF_LUA_BRIDGE_VERSION): one older than this HellForge's is refused by the engine's exports it binds.
    public const int Bridge = 3;

    // HD2R Editor (SkyeShade/HD2Runtime-Editor), HD2Runtime's own in-game editor, is a Lua mod made for HD2Runtime. It is not
    // supported on HellForge: it binds F8 like HellForge's editor, builds HD2Runtime's whole catalogue while the game loads,
    // and replays its saved session over HellForge's live edits. HellForge keeps it switched off (ModCatalog.LoadOne) and
    // says so; HD2Runtime and the other mods made for it still run. It is known by its hd2runtime.json resource or its guid.
    public const string EditorResource = "mods/skyeshade/hd2runtime_editor";
    public const string EditorGuid = "e4b62702-7e11-557e-8413-2b0facb4c1ff";
    public const string EditorUnsupported = "HD2R Editor is not supported on HellForge, so HellForge keeps it switched off. " +
        "Use HellForge's own editor instead: press F8 in game (the HellForge editor mod must be on). HD2Runtime and the Lua mods made for it still run.";

    public static bool IsEditor(string folder)
    {
        static string? Text(JsonElement root, string name) =>
            root.ValueKind == JsonValueKind.Object && root.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;
        static bool Guid(string? text) => System.Guid.TryParse(text, out var g) && g == System.Guid.Parse(EditorGuid);
        try
        {
            var spec = Path.Combine(folder, "hd2runtime.json");
            if (File.Exists(spec))
            {
                using var document = JsonDocument.Parse(File.ReadAllText(spec));
                if (Text(document.RootElement, "resource") == EditorResource || Guid(Text(document.RootElement, "guid"))) return true;
            }
            var manifest = Path.Combine(folder, CosmeticPacks.ManifestName);
            if (File.Exists(manifest))
            {
                using var document = JsonDocument.Parse(File.ReadAllText(manifest), new JsonDocumentOptions { AllowTrailingCommas = true, CommentHandling = JsonCommentHandling.Skip });
                if (Guid(Text(document.RootElement, "Guid"))) return true;
            }
        }
        catch (Exception error) when (error is JsonException or IOException or UnauthorizedAccessException) { }
        return false;
    }

    // A Lua mod's identity: Bingus Shared Loader (its BingusSharedLoader-manifest.json), HD2Runtime itself, or a mod made
    // for HD2Runtime (hd2runtime.json); none for any other.
    public sealed record Identity(bool Bingus, bool Runtime, bool NeedsRuntime, int Bridge);

    public static Identity Identify(string folder) => ReadMetadata(folder).Identity;

    internal static (Identity Identity, Requires Requires) ReadMetadata(string folder)
    {
        var requirements = LuaDependencyOrder.ReadStandaloneRequires(folder);
        var bingus = File.Exists(Path.Combine(folder, "BingusSharedLoader-manifest.json"));
        (Identity, Requires) Result(bool runtime = false, int bridge = 0)
        {
            var needs = requirements.HasFlag(Requires.Runtime);
            return (new Identity(bingus, runtime && !needs, needs, bridge), requirements);
        }

        var spec = Path.Combine(folder, "hd2runtime.json");
        if (!File.Exists(spec)) return Result();
        try
        {
            // This existing runtime manifest read also supplies the dependency fields.
            using var document = JsonDocument.Parse(File.ReadAllText(spec));
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object) return Result();
            requirements |= LuaDependencyOrder.ReadRequires(root);
            var runtime = root.TryGetProperty("resource", out var resource) && resource.ValueKind == JsonValueKind.String &&
                resource.GetString() == HD2RuntimeResource;
            var bridge = root.TryGetProperty("hellforge", out var hellforge) && hellforge.ValueKind == JsonValueKind.Object &&
                hellforge.TryGetProperty("bridge", out var b) && b.ValueKind == JsonValueKind.Number && b.TryGetInt32(out var n) ? n : 0;
            return Result(runtime, bridge);
        }
        catch (Exception error) when (error is JsonException or IOException or UnauthorizedAccessException)
        {
            return Result();
        }
    }

    public sealed record LaunchSkip(string Id, string Name, string Reason);

    public static List<LaunchSkip> IncompatibleForLaunch(IReadOnlyList<ModManifest> mods, string buildId, bool skipIncompatible,
        IReadOnlySet<string> hostMods)
    {
        // Keep the local runtime when the accepted host set explicitly needs it; the digest counts the host mod,
        // not this machine's Lua runtime.
        if (!skipIncompatible || mods.Any(m => Available(m) && hostMods.Contains(m.Id) && Identify(m.Folder).NeedsRuntime)) return [];
        var skipped = new List<LaunchSkip>();
        foreach (var mod in mods)
        {
            if (!Available(mod) || !mod.Lua || hostMods.Contains(mod.Id)) continue;
            try
            {
                var identity = Identify(mod.Folder);
                // The bridge declaration is evidence for HD2Runtime itself, not a compatibility list for its add-ons.
                if (!identity.Runtime || identity.Bingus || identity.Bridge <= 0 || identity.Bridge >= Bridge || !StagesOnlyRuntime(mod)) continue;
                skipped.Add(new(mod.Id, mod.Name, $"This HD2Runtime declares HellForge Lua bridge {identity.Bridge}, " +
                    $"but HellForge uses bridge {Bridge} for game build {buildId}. Update HD2Runtime."));
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
            {
                // Unknown is not incompatible; an unreadable advisory check must not change the selected mods.
            }
        }
        return skipped;
    }

    static bool StagesOnlyRuntime(ModManifest mod)
    {
        if (mod.NeedsLoader || mod.HasSource || mod.HasDataSpec || mod.GeneratedData != null || mod.AssetOutputs.Count > 0 || mod.HasRewards ||
            File.Exists(Path.Combine(mod.Folder, ModWarbonds.FileName))) return false;

        var runtime = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash(HD2RuntimeResource));
        var found = false;
        foreach (var (folder, files) in ModStaging.Sources(mod))
        {
            // A selected option can be empty or can contain non-Lua assets. Do not use the catalogue's broad Lua tag
            // to drop those assets, or a different Lua module in the same pack.
            var patches = files.ToHashSet(StringComparer.Ordinal);
            foreach (var file in patches)
            {
                var suffix = ModCatalog.PatchFile().Match(file).Groups[2].Value;
                if (suffix.Length != 0)
                {
                    if (!patches.Contains(file[..^suffix.Length])) return false;
                    continue;
                }
                if (!ResourceArchive.ContainsOnly(Path.Combine(folder, file), runtime)) return false;
                found = true;
            }
        }
        return found;
    }

    static bool Available(ModManifest mod) => mod.Enabled && mod.Unsupported == null;

    // Warnings do not decide whether a mod should be skipped.
    public static List<string> Problems(IEnumerable<ModManifest> enabled)
    {
        var mods = enabled.Where(Available).Select(m =>
        {
            var (identity, requirements) = ReadMetadata(m.Folder);
            return (Mod: m, Is: identity, Requirements: requirements);
        }).ToList();
        var problems = new List<string>();
        var bingus = mods.Any(m => m.Is.Bingus);
        var runtime = mods.FirstOrDefault(m => m.Is.Runtime);
        var lua = mods.Where(m => !m.Is.Bingus && (m.Mod.Lua || m.Is.Runtime || m.Requirements != Requires.None))
            .Select(m => m.Mod.Name).ToList();
        if (!bingus && lua.Count > 0)
            problems.Add($"{Names(lua)} {(lua.Count == 1 ? "needs" : "need")} Bingus Shared Loader, a Lua mod you add yourself (Nexus Mods); without it their Lua does not run.");
        var forRuntime = mods.Where(m => m.Is.NeedsRuntime).Select(m => m.Mod.Name).ToList();
        if (runtime.Mod == null && forRuntime.Count > 0)
            problems.Add($"{Names(forRuntime)} {(forRuntime.Count == 1 ? "needs" : "need")} HD2Runtime, a Lua mod you add yourself.");
        if (runtime.Mod != null && runtime.Is.Bridge < Bridge)
            problems.Add($"{runtime.Mod.Name}: this HD2Runtime {(runtime.Is.Bridge == 0 ? "has no HellForge bridge" : $"was made for HellForge's bridge {runtime.Is.Bridge}, this HellForge has {Bridge}")}; " +
                "it would change the game itself, over HellForge's changes. Use an HD2Runtime made for this HellForge.");
        return problems;
    }

    static string Names(List<string> names) => names.Count <= 3 ? string.Join(", ", names) : $"{string.Join(", ", names.Take(3))} and {names.Count - 3} more";
}
