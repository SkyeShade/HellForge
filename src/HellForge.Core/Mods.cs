using System.Buffers.Binary;
using System.Globalization;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using HellForge.Core.AssetMigration;
using HellForge.Core.GameData;

namespace HellForge.Core;

// A HellForge mod: a folder in <installation>/mods with a hellforge-mod.json manifest, or a .zip of one (ModArchives), and optionally
//   code    a DLL written against the HellForge mod SDK (native/mod-sdk/hellforge_mod.h), loaded into the game by the mod loader;
//   data/   the game's own mod format (<bundle>.patch_<n>, .gpu_resources, .stream), staged into game/data per session;
//   hellforge-data.json  a data spec: patches HellForge builds from the player's own game data and stages like data/, so the mod ships no game bytes (GameData/ModDataBuilder.cs);
//   hellforge-recipe.json  the author's patch files as a recipe that rebuilds the game's bytes in them from the player's game (ModAssets.cs);
//   native  engine edits HellForge applies in the running game's memory (docs/modding/data.md "Native edits in the manifest"):
//     networkFieldTypes  widen a named network field type (only widen; kind, bits and min must be as expected);
//     componentWrites    set u32 fields of an entity's component record, only from their expected vanilla value.
// A gameplay mod changes how the game plays; friends must run the same shared gameplay mods to play together, while a
// per-player one (stats, and later client-only data) each player keeps their own.
public sealed record NetworkFieldTypeEdit(string Name, int ExpectKind, int ExpectBits, int ExpectMin, int Bits);
public sealed record ComponentFieldEdit(string Name, int Offset, uint Expect, uint Value);
public sealed record ComponentWrite(string Component, ulong Resource, IReadOnlyList<ComponentFieldEdit> Fields);

// Whether friends need the same copy of a gameplay mod (Shared: it changes what every machine sees or needs) or each
// player runs their own (PerPlayer: stats and client-only content, which co-op leaves to each machine).
public enum CoopTier { Shared, PerPlayer }

public sealed record ModManifest(string Id, string Name, string Version, string Description, bool Gameplay, string Folder,
    IReadOnlyList<NetworkFieldTypeEdit> NetworkFieldTypes, IReadOnlyList<ComponentWrite> ComponentWrites, IReadOnlyList<string> DataFiles)
{
    public bool HasNative => NetworkFieldTypes.Count > 0 || ComponentWrites.Count > 0;
    // The mod's code DLL (a file name in its folder), loaded by the HellForge mod loader.
    public string? CodeDll { get; init; }
    public bool HasCode => CodeDll != null;
    // A source mod (C or C++ under src/): HellForge builds it before each session (ModBuilds) and loads that build, BuiltDll;
    // a prebuilt mod's DLL is the one in its folder.
    public bool HasSource { get; init; }
    public string? BuiltDll { get; init; }
    public string? DllPath => BuiltDll ?? (CodeDll != null && !HasSource ? Path.Combine(Folder, CodeDll) : null);
    // Its code may be set up and taken out while the game runs (the manifest's "code": {"live": true}, SDK 16): a live
    // change of the session's mods takes it without a restart (LiveModPlan).
    public bool Live { get; init; }
    public IReadOnlyList<StatsEdit> Stats { get; init; } = [];
    // The in-game loader applies its code, stats and component writes, and its network field types (its nettype lines).
    public bool NeedsLoader => HasCode || Stats.Count > 0 || ComponentWrites.Count > 0 || NetworkFieldTypes.Count > 0 || Packages.Count > 0;
    // Off in the installation's hellforge-mods.json (the launcher's Mods page): listed, but not loaded.
    public bool Enabled { get; init; } = true;
    // The zip in the mods folder this mod was unpacked from (its Folder is then under mods/.unpacked), or null.
    public string? Archive { get; init; }
    // The mod has a data spec (hellforge-data.json), whose patches are generated per installation (ModDataCache).
    public bool HasDataSpec { get; init; }
    // Its data spec's own packages, which the loader may load (the plan's package lines).
    public IReadOnlyList<ModDataPackage> Packages { get; init; } = [];
    // The game packages its data spec patches ("archives"): real packages its code may need resident, so load_package
    // takes them too (the plan's archive lines), not only the catalogue's.
    public IReadOnlyList<ulong> PatchedArchives { get; init; } = [];
    // Why HellForge does not check all of the data spec's output (DataSpecs.Unchecked: a "replace", or a type outside the
    // reviewed ones), or null: mod sync takes such a spec as raw data (ModSets.ClassOf).
    public string? UncheckedSpec { get; init; }
    // The folder of the spec's generated patches for this session, set by ModDataCache.Prepare.
    public string? GeneratedData { get; init; }
    // A cosmetic pack (CosmeticPacks): its options, the player's choice, and the folders that choice stages.
    public CosmeticPacks.Pack? Pack { get; init; }
    public CosmeticPacks.Choice PackChoice { get; init; } = CosmeticPacks.Choice.Default;
    public IReadOnlyList<string> PackFolders { get; init; } = [];
    // The Mods page's groups: gameplay mods (friends need the same ones; the same order is up to them) and cosmetic ones.
    public bool Cosmetic => !Gameplay;
    // Whether friends need the same copy (CoopTier.Shared) or each player keeps their own (CoopTier.PerPlayer), from the
    // manifest's "coop" or what the mod changes (ModCatalog.Tier).
    public CoopTier Coop { get; init; } = CoopTier.Shared;
    // The mod's co-op level: changes other machines see or need raise it (the manifest's "coopLevel"). Copies of a mod with
    // the same level play together whatever their files (ModSets.MatchLines); one without it is compared by its files.
    public int? CoopLevel { get; init; }
    // The picture the Mods page shows for it (a manifest's "icon", a pack's IconPath): a file in its folder, or null.
    public string? Icon { get; init; }
    // It sets mission rewards (ModRewards: hellforge-rewards.json).
    public bool HasRewards { get; init; }
    // A patch of it holds Lua scripts (ModCatalog.HoldsLua): an HD2Runtime or Bingus Shared Loader mod, or one made for them.
    public bool Lua { get; init; }
    // Where players get it (the manifest's "url", an https:// address: ModCatalog.WebAddress), or null. The Mods page links
    // it, and mod sync's prompt offers it (GET IT) to a joiner who has to install the mod themselves.
    public string? Url { get; init; }
    // Arrowhead's premium content the mod builds on (the manifest's "premium", PremiumContent entries): a player who does
    // not own all of it gets none of the mod's weapons and stratagems, and a cosmetic mod is not loaded for them.
    public IReadOnlyList<string> Premium { get; init; } = [];
    // The game patch files its recipe makes (hellforge-recipe.json, ModAssets), relative to its folder: rebuilt from the
    // player's game, never counted or shared as the mod's files. AssetsPending says why they are not in place yet (the mod
    // does not load until they are), or null.
    public IReadOnlyList<string> AssetOutputs { get; init; } = [];
    public string? AssetsPending { get; init; }
    // Why HellForge never loads it (LuaRuntimes.EditorUnsupported: HD2R Editor), or null. Such a mod stays listed but off,
    // whatever the Mods page's switch says.
    public string? Unsupported { get; init; }
    // The manifest's "requires", "loadAfter" and "loadBefore": warnings only (ModDependencies), outside the modlist code.
    public ModNeeds Needs { get; init; } = ModNeeds.None;
}

public static partial class ModCatalog
{
    public const string ManifestName = "hellforge-mod.json";
    // The manifest name of mods made before the rename (HD2 Beyond The Stars), still read.
    public const string LegacyManifestName = "bts-mod.json";

    // A folder's manifest, under the current or the legacy name; null when it has none.
    public static string? ManifestIn(string folder) =>
        File.Exists(Path.Combine(folder, ManifestName)) ? Path.Combine(folder, ManifestName)
        : File.Exists(Path.Combine(folder, LegacyManifestName)) ? Path.Combine(folder, LegacyManifestName) : null;
    // The mod SDK version this HellForge provides (native/mod-sdk/hellforge_mod.h).
    public const int SdkVersion = 23;

    [GeneratedRegex("^[A-Za-z0-9_.-]{1,64}\\.dll$")]
    private static partial Regex DllName();

    [GeneratedRegex("^[a-z0-9][a-z0-9._-]{0,63}$")]
    private static partial Regex ModId();
    public static bool IsModId(string id) => ModId().IsMatch(id);

    // A mod's web address ("url" in its manifest; a mod set's entry from a host): https:// only, at most MaxUrl characters,
    // a host name with a dot and the default port, and nothing a browser or the shell could read as something else (no user
    // name or password, spaces, quotes, backslashes, control or non-ASCII characters). The address as given, or null.
    public const int MaxUrl = 200;
    public static string? WebAddress(string? text)
    {
        if (text == null || text.Length is < 12 or > MaxUrl || !text.StartsWith("https://", StringComparison.Ordinal)) return null;
        if (text.Any(c => c <= ' ' || c >= 0x7F || c is '"' or '\\' or '\'' or '<' or '>' or '`' or '^' or '{' or '}' or '|')) return null;
        return Uri.TryCreate(text, UriKind.Absolute, out var uri) && uri.Scheme == Uri.UriSchemeHttps && uri.HostNameType == UriHostNameType.Dns &&
            uri.Host.Contains('.') && uri.UserInfo.Length == 0 && uri.IsDefaultPort ? text : null;
    }

    [GeneratedRegex("^[0-9a-f]{16}\\.patch_([0-9]{1,4})(\\.gpu_resources|\\.stream)?$")]
    public static partial Regex PatchFile();

    // A package's archive (a data spec's "package"), or a live change's hot package: data/<16 hex> and its sidecars.
    [GeneratedRegex("^[0-9a-f]{16}(\\.gpu_resources|\\.stream)?$")]
    public static partial Regex PackageFile();

    [GeneratedRegex("^[a-z0-9_]{1,64}$")]
    private static partial Regex FieldTypeName();

    // Lua mods (HD2Runtime, Bingus Shared Loader and the mods made for them) ship as game patches holding a lua resource.
    // HellForge stages them like any patch; HD2Runtime runs on HellForge's Lua bridge there (docs/lua-bridge.md), so its
    // mods' changes are HellForge live edits. They are the player's own: client-only, never in the modlist code.

    // A patch file (<archive>.patch_<n>) whose resource table lists the lua type. Only the table at its start is read.
    public static bool HoldsLua(string patchFile)
    {
        var head = new byte[72 + 32 * 256];
        int read;
        using (var stream = new FileStream(patchFile, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            read = stream.ReadAtLeast(head, head.Length, throwOnEndOfStream: false);
        if (read < 72) return false;
        var types = BinaryPrimitives.ReadInt32LittleEndian(head.AsSpan(4));
        for (var t = 0; t < types && 72 + 32 * t + 32 <= read; t++)
            if (BinaryPrimitives.ReadUInt64LittleEndian(head.AsSpan(72 + 32 * t + 8)) == ResourceTypes.Lua) return true;
        return false;
    }

    // Every mod folder with a manifest, by id, with its on/off state. Mods that fail validation are reported, not
    // listed. Only enabled mods are checked against each other and loaded (Active).
    public static (List<ModManifest> Mods, List<string> Problems) Load(string modsFolder, EntityProfile? profile = null)
    {
        var mods = new List<ModManifest>();
        var problems = new List<string>();
        if (!Directory.Exists(modsFolder)) return (mods, problems);
        profile ??= EntityProfile.Current;
        var (folders, folderProblems) = ModSources.InModsFolder(modsFolder);
        problems.AddRange(folderProblems);
        var sources = folders.Select(folder => (Folder: folder, Archive: (string?)null)).ToList();
        foreach (var (archive, root, problem) in ModArchives.Sync(modsFolder))
            if (problem != null) problems.Add($"{Path.GetFileName(archive)}: {problem}");
            else sources.Add((root!, Path.GetFileName(archive)));
        var settings = ModSettings.Read(modsFolder);
        foreach (var (folder, archive) in sources)
        {
            try { mods.Add(LoadOne(folder, archive, settings, profile)); }
            catch (Exception error) when (error is InvalidDataException or JsonException or IOException)
            {
                problems.Add($"{archive ?? Path.GetRelativePath(modsFolder, folder)}: {error.Message}");
            }
        }
        foreach (var duplicate in mods.GroupBy(m => m.Id).Where(g => g.Count() > 1))
            problems.Add($"Two mods use the id {duplicate.Key}; neither is loaded.");
        mods.RemoveAll(m => mods.Count(other => other.Id == m.Id) > 1);
        // Network configuration conflicts retain their existing behavior. Stats follow mod order, last edit wins.
        RemoveNativeConflicts(mods, problems);
        var ordered = Ordered(mods, settings.Order);
        StatsConflicts(ordered, problems);
        problems.AddRange([.. ModRewards.Load(LoadOrder(Active(ordered))).Problems, .. LuaRuntimes.Problems(ordered.Where(m => m.Enabled))]);
        problems.AddRange(ordered.Where(m => m.Unsupported != null).Select(m => $"{m.Name}: {m.Unsupported}"));
        return (ordered, problems);
    }

    // A mod folder (or a cosmetic pack, with its saved choice), from the zip archive when it was unpacked from one, and
    // switched off when the Mods page has it off.
    static ModManifest LoadOne(string folder, string? archive, ModSettings.State settings, EntityProfile profile)
    {
        ModManifest mod;
        if (ManifestIn(folder) == null)
        {
            mod = CosmeticPacks.Parse(folder, CosmeticPacks.Choice.Default);
            if (settings.Choices.TryGetValue(mod.Id, out var choice)) mod = CosmeticPacks.Parse(folder, choice);
        }
        else mod = Parse(folder, profile);
        mod = mod with { Archive = archive };
        if (mod.Pack != null && ModAssets.Read(folder) is { HasRecipe: true } packAssets)
            mod = mod with { AssetOutputs = packAssets.Outputs, AssetsPending = packAssets.Pending };
        if (LuaRuntimes.IsEditor(folder)) return mod with { Enabled = false, Unsupported = LuaRuntimes.EditorUnsupported };
        // Local Stats (the in-game editor's saved changes) is always on: the Mods page does not list it
        return settings.Disabled.Contains(mod.Id) && mod.Id != LocalStatsId ? mod with { Enabled = false } : mod;
    }

    // Of two enabled mods that edit the same native value, the second by id is not loaded.
    static void RemoveNativeConflicts(List<ModManifest> mods, List<string> problems)
    {
        var claimed = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var mod in mods.Where(m => m.Enabled).OrderBy(m => m.Id, StringComparer.Ordinal).ToList())
        {
            var keys = mod.NetworkFieldTypes.Select(t => "type:" + t.Name).ToList();
            var conflict = keys.FirstOrDefault(claimed.ContainsKey);
            if (conflict != null)
            {
                problems.Add($"{mod.Id} edits the same native value as {claimed[conflict]}; it is not loaded.");
                mods.Remove(mod);
                continue;
            }
            foreach (var key in keys) claimed[key] = mod.Id;
        }
    }

    // Stats two enabled mods both edit: reported, the one that loads later applying.
    static void StatsConflicts(List<ModManifest> ordered, List<string> problems)
    {
        var claimed = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var mod in LoadOrder(ordered).Where(m => m.Enabled))
            foreach (var edit in StatsData.Edits(mod))
            {
                var key = StatsData.ConflictKey(edit);
                if (claimed.TryGetValue(key, out var previous))
                    problems.Add($"{mod.Id}: stats conflict on {edit.Label} with {previous}; {mod.Id} applies later.");
                claimed[key] = mod.Id;
            }
    }

    // The Mods page's order, top first: the gameplay mods, then the cosmetic ones, each in the saved order; mods new to it
    // go to the top of their group (by id). The bottom mod loads first (LoadOrder), as in the community's managers. Local
    // Stats (the in-game editor's saved changes) stays on top: what the player edits applies last.
    public static List<ModManifest> Ordered(IEnumerable<ModManifest> mods, IReadOnlyList<string> topFirst)
    {
        var index = topFirst.Select((id, i) => (id, i)).GroupBy(x => x.id).ToDictionary(g => g.Key, g => g.First().i, StringComparer.Ordinal);
        return mods.OrderBy(m => m.Cosmetic).ThenBy(m => m.Id != LocalStatsId).ThenBy(m => index.ContainsKey(m.Id)).ThenBy(m => index.GetValueOrDefault(m.Id))
            .ThenBy(m => m.Id, StringComparer.Ordinal).ToList();
    }

    // The order a session loads and stages mods in: the Mods page's from the bottom up (the top mod's data wins, and its
    // code loads last).
    public static List<ModManifest> LoadOrder(IEnumerable<ModManifest> topFirst) => topFirst.Reverse().ToList();

    public static List<ModManifest> Active(IEnumerable<ModManifest> mods) => mods.Where(m => m.Enabled).ToList();

    // A manifest of the wrong shape (a value of another JSON kind where an object, list or number belongs) is an
    // InvalidDataException, as any other bad manifest: a downloaded one comes from another machine (mod sync).
    public static ModManifest Parse(string folder, EntityProfile profile)
    {
        try { return ParseManifest(folder, profile); }
        catch (Exception error) when (error is InvalidOperationException or KeyNotFoundException or FormatException or OverflowException)
        {
            throw new InvalidDataException("the manifest is malformed: " + error.Message);
        }
    }

    static ModManifest ParseManifest(string folder, EntityProfile profile)
    {
        using var document = JsonDocument.Parse(File.ReadAllText(ManifestIn(folder) ?? Path.Combine(folder, ManifestName)));
        var root = document.RootElement;
        if (root.ValueKind != JsonValueKind.Object) throw new InvalidDataException("the manifest is not a JSON object.");
        var (id, name, version) = ReadIdentity(root);
        var description = root.TryGetProperty("description", out var text) && text.ValueKind == JsonValueKind.String ? text.GetString()! : "";
        var gameplay = !root.TryGetProperty("gameplay", out var flag) || flag.ValueKind != JsonValueKind.False;

        var (types, writes) = ReadNative(root, profile);
        var (code, source, live) = ReadCode(root, folder);
        var (data, lua) = ReadDataFiles(folder);
        var assets = WithRecipeData(folder, data);
        // A data spec is checked here; what it names in the game data when it is built (ModDataCache).
        var dataSpec = DataSpecs.Load(folder);
        var spec = dataSpec != null;
        var stats = StatsData.Load(folder, profile);
        bool warbonds = File.Exists(Path.Combine(folder, ModWarbonds.FileName)), rewards = ModRewards.In(folder); // its warbonds (ModWarbonds.Load) and mission rewards
        if (stats.Count > 0 || writes.Count > 0 || rewards) gameplay = true;
        // A mod of Lua patches alone is the player's own: client-only, outside the modlist code.
        else if (lua && code == null && types.Count == 0 && !spec) gameplay = false;
        if (types.Count == 0 && writes.Count == 0 && data.Count == 0 && code == null && !spec && stats.Count == 0 && !warbonds && !rewards) throw new InvalidDataException("The mod changes nothing.");
        var icon = ReadIcon(root, folder);
        // "url": where players get the mod; one that is not an https:// address (WebAddress) is left out
        var url = root.TryGetProperty("url", out var urlElement) && urlElement.ValueKind == JsonValueKind.String ? WebAddress(urlElement.GetString()) : null;
        var manifest = new ModManifest(id, name, version, description, gameplay, Path.GetFullPath(folder), types, writes, data)
            { CodeDll = code, HasSource = source, Live = live, HasDataSpec = spec, Packages = dataSpec?.Patches.Select(p => p.Package).OfType<ModDataPackage>().ToList() ?? [], PatchedArchives = dataSpec?.Patches.SelectMany(p => p.Archives).Distinct().Select(a => Convert.ToUInt64(a, 16)).ToList() ?? [], UncheckedSpec = dataSpec == null ? null : DataSpecs.Unchecked(dataSpec), Stats = stats, Icon = icon, Lua = lua, Url = url,
              CoopLevel = ReadCoopLevel(root), Premium = PremiumList(root), Needs = ModNeeds.Read(root, id), AssetOutputs = assets.Outputs, AssetsPending = assets.Pending ?? PastBuildsPending(folder, dataSpec) };
        return manifest with { HasRewards = rewards, Coop = DecideTier(root, manifest, new(code, source, data, lua, spec, stats, types, writes, rewards && !warbonds)) };
    }

    // The changes a tier is read from, so DecideTier keeps a short argument list.
    readonly record struct TierFacts(string? Code, bool Source, IReadOnlyList<string> Data, bool Lua, bool Spec,
        IReadOnlyList<StatsEdit> Stats, IReadOnlyList<NetworkFieldTypeEdit> Types, IReadOnlyList<ComponentWrite> Writes, bool Rewards);

    // The tier the manifest says, or the one its changes decide: a stat mod's edits are per player already
    // (docs/multiplayer.md "Stats in co-op"), so the same edits in a mod are the player's own too. A data patch whose every
    // resource is client-only (a texture, material, sound, font or strings) is too, and mission rewards are, since each
    // player's own backend pays them; anything else is shared. The wire
    // carries network field types to every machine, and a data spec's resources are numbered alike on every machine: a mod
    // with either cannot be the player's own.
    static CoopTier DecideTier(JsonElement root, ModManifest mod, TierFacts facts)
    {
        // A rearm tick is not the player's own: every machine refills every player's uses (native/mod-loader/stratagem_rearm.c),
        // so the squad needs the same mod. Local Stats stays each player's (a host may share theirs).
        var rearms = mod.Id != LocalStatsId && facts.Stats.Any(s => s.Kind == "StratagemRearm");
        var statsOnly = (facts.Stats.Count > 0 || facts.Rewards) && facts.Code == null && !facts.Source && !facts.Lua && facts.Data.Count == 0 && !facts.Spec &&
            facts.Types.Count == 0 && facts.Writes.Count == 0 && !rearms;
        var dataOnly = facts.Data.Count > 0 && facts.Code == null && !facts.Source && !facts.Lua && !facts.Spec &&
            facts.Stats.Count == 0 && facts.Types.Count == 0 && facts.Writes.Count == 0;
        var tier = ReadCoop(root) ?? (statsOnly || dataOnly && ClientOnlyPatches(mod) ? CoopTier.PerPlayer : CoopTier.Shared);
        if (tier == CoopTier.PerPlayer && facts.Types.Count > 0)
            throw new InvalidDataException("coop is per-player, but native.networkFieldTypes change the network for every player.");
        if (tier == CoopTier.PerPlayer && facts.Spec)
            throw new InvalidDataException("coop is per-player, but its data spec (hellforge-data.json) adds resources every machine numbers alike.");
        return tier;
    }

    // The resource types a client may see differently without splitting the players: pictures, sounds, fonts and text.
    static readonly HashSet<ulong> ClientOnlyTypes = [ResourceTypes.Texture, ResourceTypes.Material, ResourceTypes.Hash("wwise_bank"),
        ResourceTypes.Hash("wwise_stream"), ResourceTypes.Hash("wwise_dep"), ResourceTypes.Hash("wwise_metadata"),
        ResourceTypes.Hash("wwise_properties"), ResourceTypes.Hash("font"), ResourceTypes.Hash("strings")];

    // Answers kept by the mod's content hash, as the digest's zip hashes are: the same bytes are classified once.
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, bool> clientOnlyPatches = new(StringComparer.Ordinal);

    // Whether every resource of every data/ patch is one the client alone sees. A patch that cannot be read, has no
    // resources or holds any other type makes the mod shared.
    static bool ClientOnlyPatches(ModManifest mod)
    {
        // a recipe's patches are not there to read until they are rebuilt; asked again then (the same content hash)
        if (mod.AssetsPending != null) return false;
        string key;
        try { key = ModSets.ContentHash(mod); }
        catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException or ArgumentException or OverflowException or IndexOutOfRangeException)
        {
            return false;
        }
        if (clientOnlyPatches.TryGetValue(key, out var known)) return known;
        var result = PatchesAreClientOnly(mod);
        clientOnlyPatches[key] = result;
        return result;
    }

    static bool PatchesAreClientOnly(ModManifest mod)
    {
        var folder = Path.Combine(mod.Folder, "data");
        var patches = mod.DataFiles.Where(f => PatchFile().Match(f) is { Success: true } match && match.Groups[2].Length == 0).ToList();
        if (patches.Count == 0) return false;
        foreach (var name in patches)
        {
            try
            {
                var archive = ReadShared(Path.Combine(folder, name));
                var gpuPath = Path.Combine(folder, name + ".gpu_resources");
                var streamPath = Path.Combine(folder, name + ".stream");
                var gpu = File.Exists(gpuPath) ? ReadShared(gpuPath) : Array.Empty<byte>();
                var stream = File.Exists(streamPath) ? ReadShared(streamPath) : Array.Empty<byte>();
                var resources = ResourceArchive.Read(archive, gpu, stream);
                if (resources.Count == 0 || resources.Keys.Any(key => !ClientOnlyTypes.Contains(key.Type))) return false;
            }
            catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException or ArgumentException or OverflowException or IndexOutOfRangeException)
            {
                return false;
            }
        }
        return true;
    }

    // The manifest's "coop": shared or per-player, or null when it does not say (the mod's changes decide).
    static CoopTier? ReadCoop(JsonElement root)
    {
        if (!root.TryGetProperty("coop", out var value)) return null;
        if (value.ValueKind != JsonValueKind.String) throw new InvalidDataException("coop must be \"shared\" or \"per-player\".");
        return value.GetString() switch
        {
            "shared" => CoopTier.Shared,
            "per-player" => CoopTier.PerPlayer,
            _ => throw new InvalidDataException("coop must be \"shared\" or \"per-player\".")
        };
    }

    // The manifest's "coopLevel": a non-negative integer other machines' copies are compared by, or null
    // when the mod does not say (then its files are compared).
    static int? ReadCoopLevel(JsonElement root)
    {
        if (!root.TryGetProperty("coopLevel", out var value)) return null;
        if (value.ValueKind != JsonValueKind.Number || !value.TryGetInt32(out var level) || level < 0)
            throw new InvalidDataException("coopLevel must be a whole number of zero or more.");
        return level;
    }

    // "premium": the premium content the mod recreates or builds on (PremiumContent), each entry once.
    static List<string> PremiumList(JsonElement root)
    {
        if (!root.TryGetProperty("premium", out var list)) return [];
        if (list.ValueKind != JsonValueKind.Array) throw new InvalidDataException("premium must be a list such as [\"dlc:super-citizen-edition\"].");
        var entries = list.EnumerateArray()
            .Select(entry => entry.ValueKind == JsonValueKind.String ? PremiumContent.Normalize(entry.GetString()!) : throw new InvalidDataException("premium entries are text."))
            .Distinct(StringComparer.Ordinal).ToList();
        return entries.Sum(PremiumContent.Weight) <= PremiumContent.MaxEntries ? entries
            : throw new InvalidDataException($"premium lists at most {PremiumContent.MaxEntries} entries, each entry of an any: counted.");
    }

    // The manifest's format, id, name and version.
    static (string Id, string Name, string Version) ReadIdentity(JsonElement root)
    {
        if (Integer(root, "format") != 1) throw new InvalidDataException("format must be 1.");
        var id = Text(root, "id");
        if (!ModId().IsMatch(id)) throw new InvalidDataException("id must be 1-64 lowercase letters, digits, '.', '_' or '-'.");
        var name = Text(root, "name");
        var version = Text(root, "version");
        if (name.Length is 0 or > 80 || version.Length is 0 or > 32) throw new InvalidDataException("name and version are required.");
        return (id, name, version);
    }

    // The manifest's native edits: the network field types it widens and its component writes.
    static (List<NetworkFieldTypeEdit> Types, List<ComponentWrite> Writes) ReadNative(JsonElement root, EntityProfile profile)
    {
        var types = new List<NetworkFieldTypeEdit>();
        var writes = new List<ComponentWrite>();
        if (!root.TryGetProperty("native", out var native)) return (types, writes);
        if (native.ValueKind != JsonValueKind.Object) throw new InvalidDataException("native must be an object.");
        if (native.TryGetProperty("networkFieldTypes", out var list))
            foreach (var item in Items(list, "native.networkFieldTypes")) types.Add(ReadFieldType(item));
        if (native.TryGetProperty("componentWrites", out var components))
            foreach (var item in Items(components, "native.componentWrites")) writes.Add(ReadComponentWrite(item, profile));
        return (types, writes);
    }

    static NetworkFieldTypeEdit ReadFieldType(JsonElement item)
    {
        var typeName = Text(item, "name");
        if (!FieldTypeName().IsMatch(typeName)) throw new InvalidDataException("A network field type name is malformed.");
        var expect = item.TryGetProperty("expect", out var pinned) && pinned.ValueKind == JsonValueKind.Object ? pinned
            : throw new InvalidDataException($"{typeName}: expect is required.");
        var edit = new NetworkFieldTypeEdit(typeName, Integer(expect, "kind"), Integer(expect, "bits"), Integer(expect, "min"), Integer(item, "bits"));
        // Only an integer field may be widened, never past 31 bits (32-bit ints are not range checked).
        if (edit.ExpectKind != 1 || edit.ExpectBits is < 1 or > 31 || edit.Bits <= edit.ExpectBits || edit.Bits > 31)
            throw new InvalidDataException($"{typeName}: only an integer type can be widened, to at most 31 bits.");
        return edit;
    }

    static ComponentWrite ReadComponentWrite(JsonElement item, EntityProfile profile)
    {
        var component = Text(item, "component");
        if (!profile.Components.TryGetValue(component, out var schema))
            throw new InvalidDataException($"{component} is not a component HellForge can edit for this game build.");
        var resourceText = Text(item, "resource");
        if (!resourceText.StartsWith("0x", StringComparison.Ordinal) ||
            !ulong.TryParse(resourceText[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var resource) || resource == 0)
            throw new InvalidDataException("A component write needs a resource like 0x056DE1C5E21E723E.");
        var fields = new List<ComponentFieldEdit>();
        foreach (var field in Items(item.TryGetProperty("fields", out var listed) ? listed : default, component + " fields"))
        {
            var edit = new ComponentFieldEdit(Text(field, "name"), Integer(field, "offset"), (uint)Integer(field, "expect"), (uint)Integer(field, "value"));
            if (edit.Offset < 0 || edit.Offset % 4 != 0 || edit.Offset + 4 > schema.Stride)
                throw new InvalidDataException($"{component} field {edit.Name}: offset outside the record.");
            fields.Add(edit);
        }
        if (fields.Count == 0 || fields.Select(f => f.Offset).Distinct().Count() != fields.Count)
            throw new InvalidDataException($"{component}: fields are missing or repeated.");
        return new ComponentWrite(component, resource, fields);
    }

    // The manifest's code DLL, whether HellForge builds it from the mod's sources, and whether it may change while the game
    // runs ("live"); (null, false, false) without one.
    static (string? Code, bool Source, bool Live) ReadCode(JsonElement root, string folder)
    {
        if (!root.TryGetProperty("code", out var codeElement)) return (null, false, false);
        var dll = Text(codeElement, "dll");
        var sdk = Integer(codeElement, "sdk");
        // "live": true says the mod may be set up and taken out while the game runs, which SDK 16 defines
        var live = sdk >= 16 && codeElement.TryGetProperty("live", out var liveElement) && liveElement.ValueKind == JsonValueKind.True;
        if (sdk < 1 || sdk > SdkVersion) throw new InvalidDataException($"needs HellForge mod SDK {sdk}; this HellForge provides SDK {SdkVersion}.");
        if (!DllName().IsMatch(dll)) throw new InvalidDataException("code.dll must be a DLL file name in the mod folder.");
        // A mod with its sources is built by HellForge (ModBuilds); "prebuilt": true keeps a shipped DLL instead.
        var prebuilt = codeElement.TryGetProperty("prebuilt", out var keep) && keep.ValueKind == JsonValueKind.True;
        var source = !prebuilt && ModKit.Sources(folder).Count > 0;
        if (!source)
        {
            if (!File.Exists(Path.Combine(folder, dll))) throw new InvalidDataException($"{dll} is missing, and the mod has no sources (src/*.c or *.cpp) to build it from.");
            // A prebuilt DLL names the game build it was made for; one made for another build is refused.
            if (codeElement.TryGetProperty("game", out var game) && game.ValueKind == JsonValueKind.String && game.GetString() != SupportedBuild.Current.BuildId)
                throw new InvalidDataException($"{dll} was built for game build {game.GetString()}; HellForge runs build {SupportedBuild.Current.BuildId}. Ask its author for a new build.");
        }
        return (dll, source, live);
    }

    // The mod's data/ patch files, in order, and whether one of them holds Lua.
    // Why a data spec that takes resources from past builds cannot be built yet (they are not fetched), or null.
    static string? PastBuildsPending(string folder, DataSpec? spec)
    {
        if (spec == null || spec.Builds.Count == 0) return null;
        var missing = BuildResources.Missing(folder, spec);
        return missing.Count == 0 ? null
            : $"its data spec takes resources from {(missing.Count == 1 ? "a past build" : $"{missing.Count} past builds")} of the game that are not fetched yet ({string.Join(", ", missing)})";
    }

    // A recipe's game patch files (ModAssets) count as the mod's data before they are rebuilt: they are rebuilt before it
    // loads. Adds its data/ files to data, in order; the recipe's state.
    static ModAssets.Info WithRecipeData(string folder, List<string> data)
    {
        var assets = ModAssets.Read(folder);
        foreach (var output in assets.Outputs.Where(o => o.StartsWith("data/", StringComparison.Ordinal) && o.IndexOf('/', 5) < 0))
            if (!data.Contains(output[5..])) data.Add(output[5..]);
        data.Sort(StringComparer.Ordinal);
        return assets;
    }

    static (List<string> Data, bool Lua) ReadDataFiles(string folder)
    {
        var data = new List<string>();
        var lua = false;
        var dataFolder = Path.Combine(folder, "data");
        if (!Directory.Exists(dataFolder)) return (data, lua);
        foreach (var file in Directory.GetFiles(dataFolder).Order(StringComparer.Ordinal))
        {
            var fileName = Path.GetFileName(file);
            if (!PatchFile().IsMatch(fileName)) throw new InvalidDataException($"data/{fileName} is not a game patch file.");
            if (PatchFile().Match(fileName).Groups[2].Length == 0 && HoldsLua(file)) lua = true;
            data.Add(fileName);
        }
        return (data, lua);
    }

    // "icon": a PNG or JPEG in the mod folder, for the Mods page; one that is missing or outside the folder is left out
    static string? ReadIcon(JsonElement root, string folder)
    {
        if (!(root.TryGetProperty("icon", out var iconElement) && iconElement.ValueKind == JsonValueKind.String && iconElement.GetString() is { Length: > 0 } iconPath))
            return null;
        var full = Path.GetFullPath(Path.Combine(folder, iconPath.Replace('\\', '/')));
        return LocalInstall.Within(full, folder) && File.Exists(full) ? full : null;
    }

    // What friends compare before playing together: every gameplay mod's id, version and exact files. "none" without any.
    // Editor and build leftovers (dot folders and files such as .idea, *.user, a CMake build folder) are not part of it.
    // Nor is data generated from a spec (it is kept outside the mod folder): the spec is, with the data builder's version;
    // with the supported game build, which every player has, they determine the generated bytes.
    // Nor are the files a bundled mod keeps for its player (BundledMods.ShippedFiles: the in-game editor's settings, presets,
    // icons and fonts). Nor are the files a zipped mod writes into its unpacked folder (ModArchives.Shipped: its zip's files
    // are what counts, so a mod saving key bindings or a cache beside itself does not split friends). Nor is the Local Stats mod (the editors' saved changes): in co-op everyone plays with the host's (the
    // backend shares them), so friends with different saved changes still play together.
    public const string LocalStatsId = "zz.local.stats";
    public static string Digest(IEnumerable<ModManifest> mods) => Modlist(mods).Digest;

    // The digest, and its mods one by one so a refused join can say which differ (ModlistDiff): each gameplay mod's id,
    // name, version and a hash of its part of the digest.
    public static (string Digest, List<ModFingerprint> Mods) Modlist(IEnumerable<ModManifest> mods)
    {
        var compared = Compared(mods).Select(m => (m.Mod, Lines: ModSets.MatchLines(m.Mod, m.Lines))).ToList();
        var digest = ModSet.DigestOf(string.Concat(compared.Select(m => m.Lines)));
        return (digest, [.. compared.Select(m => new ModFingerprint(m.Mod.Id, m.Mod.Name, m.Mod.Version,
            Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(m.Lines)))[..16].ToLowerInvariant()))]);
    }

    // Each compared mod with its counted files (ModSets.Files) and its lines (ModSets.Block): the digest and the
    // fingerprints come from these lines, and mod sync's content hash is their SHA-256 (ModSets.Hash).
    internal static IEnumerable<(ModManifest Mod, List<ModFile> Files, string Lines)> Compared(IEnumerable<ModManifest> mods)
    {
        // by id, whatever the load order: friends need the same gameplay mods, not the same order. A different order is
        // the players' to sort out (which mod wins a conflict); what mods add is numbered by mod id, the same for everyone.
        foreach (var mod in mods.Where(Counted).OrderBy(m => m.Id, StringComparer.Ordinal))
        {
            var files = ModSets.Files(mod);
            yield return (mod, files, ModSets.Block(mod, files));
        }
    }

    // The mods the digest counts: shared gameplay mods except Local Stats. A per-player mod is each player's own, like the
    // stats edits it makes.
    public static bool Counted(ModManifest mod) => mod.Gameplay && mod.Id != LocalStatsId && Tier(mod) == CoopTier.Shared;

    // Whether friends need the same copy of a mod (CoopTier), as its manifest says or its changes decide (ParseManifest).
    public static CoopTier Tier(ModManifest mod) => mod.Coop;

    // The files the digest counts in a mod (relative, '/'), in order, with the SHA-256 it takes from the mod's zip (null:
    // read the file). A zipped mod by what its zip ships, not the files it writes into its unpacked folder as it runs (key
    // bindings, a cache: each player's own); a zip that cannot be read again is compared by its folder. A bundled mod (the
    // in-game editor) by the files HellForge ships for it, not what the player saved beside them. A source mod by its
    // sources: the DLL in its folder (an IDE's build) is not what loads (ModBuilds).
    // Every other file counts, documentation and pictures too: HellForge 0.3 (hellforge-mp-8) hashes them, and synced
    // copies and trusted entries are kept by this hash, so leaving them out would split 0.3 players and orphan both.
    internal static IEnumerable<(string Path, string? Sha256)> DigestFiles(ModManifest mod)
    {
        var zipped = mod.Archive != null ? ModArchives.Shipped(mod.Archive, mod.Folder) : null;
        var shipped = BundledMods.ShippedFiles(mod.Folder);
        var files = zipped?.Keys ?? Directory.GetFiles(mod.Folder, "*", SearchOption.AllDirectories).Select(f => Path.GetRelativePath(mod.Folder, f).Replace('\\', '/'));
        // the files a recipe rebuilds are the game's: the recipe counts for them (its SHA-256s pin every byte)
        var rebuilt = mod.AssetOutputs.Count == 0 ? null : mod.AssetOutputs.ToHashSet(StringComparer.OrdinalIgnoreCase);
        return files.Where(f => !IsWorkspaceFile(f))
            .Where(f => rebuilt == null || !rebuilt.Contains(f))
            .Where(f => shipped == null || shipped.Contains(f))
            .Where(f => !mod.HasSource || !SourceBuildOutput(mod, f))
            .Order(StringComparer.Ordinal)
            .Select(f => (f, zipped?[f]));
    }

    internal static bool SourceBuildOutput(ModManifest mod, string relative) =>
        relative == mod.CodeDll || relative.EndsWith(".lib", StringComparison.OrdinalIgnoreCase) || relative.EndsWith(".pdb", StringComparison.OrdinalIgnoreCase);

    // A mod's file, read while another program may have it open (a spreadsheet kept beside the mod, open in Excel:
    // File.ReadAllBytes is refused then, issue 18).
    internal static byte[] ReadShared(string path)
    {
        using var stream = OpenShared(path);
        var bytes = new byte[stream.Length];
        stream.ReadExactly(bytes);
        return bytes;
    }

    internal static FileStream OpenShared(string path) => new(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);

    // An editor's files, not the mod's: dot files and folders, an IDE's build folder and user settings, and Office's lock
    // (~$name) and temporary (.tmp) files, which it holds open with no sharing at all.
    internal static bool IsWorkspaceFile(string relative)
    {
        var parts = relative.Split('/');
        return parts.Any(p => p.StartsWith('.') || p.StartsWith("~$", StringComparison.Ordinal)) || parts[0] == "build" ||
            relative.EndsWith(".user", StringComparison.OrdinalIgnoreCase) || relative.EndsWith(".tmp", StringComparison.OrdinalIgnoreCase);
    }

    // A list's items, each an object.
    static IEnumerable<JsonElement> Items(JsonElement list, string name) =>
        list.ValueKind == JsonValueKind.Array && list.EnumerateArray().All(i => i.ValueKind == JsonValueKind.Object) ? list.EnumerateArray()
            : throw new InvalidDataException($"{name} must be a list of objects.");

    static string Text(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Object && element.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String
            ? value.GetString()! : throw new InvalidDataException($"{name} is required.");

    static int Integer(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Object && element.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out var number) && number is >= int.MinValue and <= uint.MaxValue
            ? unchecked((int)number) : throw new InvalidDataException($"{name} must be an integer.");
}

// The plan the HellForge mod loader (native/mod-loader) reads: the build's pins, the entity profile and the code mods in
// load order, as tab-separated lines (no JSON parser in the loader). Written per session next to its logs.
// Mods kept as zips: each <mods>/<name>.zip is unpacked into <mods>/.unpacked/<name>-<content hash> (once per content)
// and loaded from there; the mod may be wherever ModSources finds it (in wrapper folders, in a zip inside it). A zip removed
// or replaced takes its unpacked copy with it at the next load (a copy still in use, such as a code mod's DLL in a
// running game, is removed at a later load). No entry may be written outside the unpacked folder (no absolute or parent
// paths); a zip's size is the player's business.
public static class ModArchives
{
    public const string UnpackedFolder = ".unpacked";

    public static List<(string Archive, string? Root, string? Problem)> Sync(string modsFolder)
    {
        var results = new List<(string, string?, string?)>();
        var cache = Path.Combine(modsFolder, UnpackedFolder);
        var keep = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var archives = Directory.GetFiles(modsFolder, "*.zip").Order(StringComparer.OrdinalIgnoreCase).ToList();
        foreach (var archive in archives)
        {
            try
            {
                var target = UnpackedFolderOf(cache, archive);
                keep.Add(Path.GetFileName(target));
                // a copy holding only a zip: unpacked by a HellForge that left zips inside zips closed (OpenInner)
                if (Directory.Exists(target) && ModSources.Search(target) is [{ Zip: true }]) Directory.Delete(target, recursive: true);
                if (!Directory.Exists(target)) Unpack(archive, target);
                results.Add((archive, ManifestRoot(target), null));
            }
            catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException)
            {
                results.Add((archive, null, error.Message));
            }
        }
        if (archives.Count > 0) SaveHashes(cache, archives);
        RemoveStale(cache, keep);
        return results;
    }

    // The unpacked copies of zips no longer in the mods folder.
    static void RemoveStale(string cache, HashSet<string> keep)
    {
        if (!Directory.Exists(cache)) return;
        foreach (var stale in Directory.GetDirectories(cache).Where(d => !keep.Contains(Path.GetFileName(d)) && !Unpacking(d)))
            try { Directory.Delete(stale, recursive: true); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }

    // Another load's unpack in progress (Unpack's staging folder): the launcher's page and Add mods read the mods folder at
    // the same time, and one deleting the other's staging left an installed mod unloaded, so an update went in beside it.
    static bool Unpacking(string folder)
    {
        try { return Path.GetFileName(folder).Contains(".partial-", StringComparison.Ordinal) && DateTime.UtcNow - Directory.GetLastWriteTimeUtc(folder) < TimeSpan.FromHours(1); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }

    // Where a zip of the mods folder is unpacked: <cache>/<zip name>-<content hash> (cache: the mods folder's .unpacked).
    internal static string UnpackedFolderOf(string cache, string archive)
    {
        LoadHashes(cache);
        return Path.Combine(cache, Path.GetFileNameWithoutExtension(archive) + "-" + ContentHash(archive));
    }

    // A zip's content hash, kept while its size and time are unchanged: the Mods page loads the mods on every change, and
    // hashing a pack of hundreds of MB each time made it lag. Kept across runs too (mods/.unpacked/.zip-hashes.json): the
    // launcher and each session's mod staging are new processes, and read every zip again (678 MB on a tester's PC).
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, (long Length, DateTime Written, string Hash)> hashes = new(StringComparer.OrdinalIgnoreCase);
    const string HashesName = ".zip-hashes.json";
    static readonly HashSet<string> hashesLoaded = new(StringComparer.OrdinalIgnoreCase);

    static string ContentHash(string archive)
    {
        var info = new FileInfo(archive);
        if (hashes.TryGetValue(info.FullName, out var known) && known.Length == info.Length && known.Written == info.LastWriteTimeUtc) return known.Hash;
        string hash;
        using (var stream = File.OpenRead(archive)) hash = Convert.ToHexStringLower(SHA256.HashData(stream))[..12];
        hashes[info.FullName] = (info.Length, info.LastWriteTimeUtc, hash);
        return hash;
    }

    // The saved hashes of the zips in a mods folder, read once per process (a broken or missing file: none).
    static void LoadHashes(string cache)
    {
        lock (hashesLoaded) if (!hashesLoaded.Add(cache)) return;
        RemoveLeftPartials(cache);
        try
        {
            if (System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(Path.Combine(cache, HashesName))) is not System.Text.Json.Nodes.JsonObject saved) return;
            foreach (var (path, entry) in saved)
                if (entry is System.Text.Json.Nodes.JsonObject e && (long?)e["length"] is long length && (long?)e["written"] is long written && (string?)e["hash"] is { Length: 12 } hash)
                    hashes.TryAdd(path, (length, new DateTime(written, DateTimeKind.Utc), hash));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or FormatException) { }
    }

    // The hashes of the zips there now, written whole (another process writing at the same time: the last one stays).
    static void SaveHashes(string cache, IEnumerable<string> archives)
    {
        var saved = new System.Text.Json.Nodes.JsonObject();
        foreach (var archive in archives)
            if (hashes.TryGetValue(Path.GetFullPath(archive), out var known))
                saved[Path.GetFullPath(archive)] = new System.Text.Json.Nodes.JsonObject { ["length"] = known.Length, ["written"] = known.Written.Ticks, ["hash"] = known.Hash };
        try { Directory.CreateDirectory(cache); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return; }
        WriteWhole(Path.Combine(cache, HashesName), saved.ToJsonString());
    }

    // A cache file written whole through a partial of its own, as another process may write it at the same time (the last
    // one stays). Best effort: when another process holds the file, it keeps its old contents and the partial goes. Each
    // failed write left its partial: a launcher listing the mods every 5 s while it held the file made 720 an hour (#331).
    static void WriteWhole(string path, string text)
    {
        var partial = path + "." + Guid.NewGuid().ToString("N")[..8] + PartialSuffix;
        try
        {
            File.WriteAllText(partial, text);
            File.Move(partial, path, overwrite: true);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        finally
        {
            try { File.Delete(partial); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
    }

    const string PartialSuffix = ".partial";

    // The cache files' partials that earlier HellForge versions left behind (#331), once per process. Only those older than
    // a minute: a younger one may be another process's write in progress.
    static void RemoveLeftPartials(string cache)
    {
        try
        {
            if (!Directory.Exists(cache)) return;
            foreach (var name in new[] { HashesName, ShippedName })
                foreach (var partial in Directory.EnumerateFiles(cache, name + ".*" + PartialSuffix))
                    if (DateTime.UtcNow - File.GetLastWriteTimeUtc(partial) > TimeSpan.FromMinutes(1)) File.Delete(partial);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }

    // The files a zipped mod ships, by their path in its folder (the one holding its manifest), with their SHA-256: what
    // friends compare (ModCatalog.Digest), whatever the mod writes into its unpacked folder as it runs. Kept while the
    // zip's size and time are unchanged. Null when the zip cannot be read.
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, (long Length, DateTime Written, IReadOnlyDictionary<string, string> Files)> shipped = new(StringComparer.OrdinalIgnoreCase);

    // archive: the zip's name in the mods folder (ModManifest.Archive); folder: the mod's, in mods/.unpacked. The files
    // come from the zip they are in (a zip inside it, for a zip of a zip: ModSources.ReadZip), by their path in the mod's
    // folder, as the mod zipped on its own gives them. Null too when that zip's mod is not this folder.
    internal static IReadOnlyDictionary<string, string>? Shipped(string archive, string folder)
    {
        // the folder's place in its unpacked copy (mods/.unpacked/<zip>-<hash>): its place in the zip it came from
        var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
        static bool InCache(string path) => string.Equals(Path.GetFileName(Path.GetDirectoryName(path)), UnpackedFolder, StringComparison.OrdinalIgnoreCase);
        string? root = full;
        for (var depth = 0; root != null && !InCache(root); depth++) root = depth < ModSources.MaxDepth ? Path.GetDirectoryName(root) : null;
        if (root == null) return null;
        var relative = root == full ? "" : Path.GetRelativePath(root, full).Replace('\\', '/');
        var cache = Path.GetDirectoryName(root)!;
        var info = new FileInfo(Path.Combine(Path.GetDirectoryName(cache)!, archive));
        var key = info.FullName + "|" + full;
        LoadShipped(cache);
        if (shipped.TryGetValue(key, out var known) && known.Length == info.Length && known.Written == info.LastWriteTimeUtc) return known.Files;
        try
        {
            var files = ModSources.ReadZip(info.FullName, level =>
            {
                if (level.Path != relative) return null;
                var hashed = new Dictionary<string, string>(StringComparer.Ordinal);
                foreach (var (name, entry) in level.Shipped())
                {
                    using var stream = entry.Open();
                    hashed[name] = Convert.ToHexString(SHA256.HashData(stream));
                }
                return hashed;
            });
            if (files == null) return null;
            shipped[key] = (info.Length, info.LastWriteTimeUtc, files);
            SaveShipped(cache);
            return files;
        }
        catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException) { return null; }
    }

    // The files zipped mods ship, kept across runs (mods/.unpacked/.zip-files.json) as the zips' hashes are: each session
    // start computed the modlist code by decompressing every gameplay zip again (127 MB for one of a tester's mods).
    const string ShippedName = ".zip-files.json";
    static readonly HashSet<string> shippedLoaded = new(StringComparer.OrdinalIgnoreCase);

    static void LoadShipped(string cache)
    {
        lock (shippedLoaded) if (!shippedLoaded.Add(cache)) return;
        try
        {
            if (System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(Path.Combine(cache, ShippedName))) is not System.Text.Json.Nodes.JsonObject saved) return;
            foreach (var (key, entry) in saved)
                if (entry is System.Text.Json.Nodes.JsonObject e && (long?)e["length"] is long length && (long?)e["written"] is long written &&
                    e["files"] is System.Text.Json.Nodes.JsonObject list)
                    shipped.TryAdd(key, (length, new DateTime(written, DateTimeKind.Utc),
                        list.Where(f => f.Value is not null).ToDictionary(f => f.Key, f => (string)f.Value!, StringComparer.Ordinal)));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or FormatException) { }
    }

    // The zips of this mods folder that still are there, written whole.
    static void SaveShipped(string cache)
    {
        var mods = Path.GetDirectoryName(cache)! + Path.DirectorySeparatorChar;
        var saved = new System.Text.Json.Nodes.JsonObject();
        foreach (var (key, entry) in shipped)
        {
            var zip = key[..key.IndexOf('|')];
            if (!zip.StartsWith(mods, StringComparison.OrdinalIgnoreCase) || !File.Exists(zip)) continue;
            var files = new System.Text.Json.Nodes.JsonObject();
            foreach (var (name, hash) in entry.Files) files[name] = hash;
            saved[key] = new System.Text.Json.Nodes.JsonObject { ["length"] = entry.Length, ["written"] = entry.Written.Ticks, ["files"] = files };
        }
        WriteWhole(Path.Combine(cache, ShippedName), saved.ToJsonString());
    }

    // The zip's files in target, with the zips inside it opened (OpenInner).
    internal static void Unpack(string archive, string target)
    {
        // A staging folder of its own, so the launcher and a starting session can unpack the same zip at once.
        var staging = target + ".partial-" + Guid.NewGuid().ToString("N")[..8];
        try
        {
            Extract(archive, staging, "the zip");
            OpenInner(staging);
            try { Directory.Move(staging, target); }
            catch (IOException) when (Directory.Exists(target)) { Directory.Delete(staging, recursive: true); }
        }
        catch
        {
            try { Directory.Delete(staging, recursive: true); } catch (IOException) { }
            throw;
        }
    }

    // No entry may land outside destination: no absolute or parent paths. label names the zip in a refusal.
    static void Extract(string archive, string destination, string label)
    {
        using var zip = ZipFile.OpenRead(archive);
        var root = Path.GetFullPath(destination) + Path.DirectorySeparatorChar;
        Directory.CreateDirectory(destination);
        foreach (var entry in zip.Entries)
        {
            var name = entry.FullName.Replace('\\', '/');
            if (name.StartsWith('/') || name.Contains(':') || name.Split('/').Any(part => part == ".."))
                throw new InvalidDataException($"{label} contains an unsafe path ({entry.FullName}).");
            var path = Path.GetFullPath(Path.Combine(destination, name));
            if (!path.StartsWith(root, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"{label} contains an unsafe path ({entry.FullName}).");
            if (name.EndsWith('/')) { Directory.CreateDirectory(path); continue; }
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            entry.ExtractToFile(path, overwrite: false);
        }
    }

    // A zip inside the unpacked archive opened in its place, while the archive holds no mod but that zip (ModSources):
    // a download that zips the mod's zip again. MaxInnerZips deep at most.
    internal static void OpenInner(string folder)
    {
        for (var opened = 0; ModSources.Search(folder) is [{ Zip: true } inner]; opened++)
        {
            if (opened == ModSources.MaxInnerZips)
                throw new InvalidDataException($"it holds zips inside zips more than {ModSources.MaxInnerZips} deep ({inner.Path}): unpack them, and add the mod's own zip or folder.");
            var next = folder + ".inner-" + Guid.NewGuid().ToString("N")[..8];
            try { Extract(ModSources.PathIn(folder, inner.Path), next, $"the zip inside it ({inner.Path})"); }
            catch
            {
                try { if (Directory.Exists(next)) Directory.Delete(next, recursive: true); } catch (IOException) { }
                throw;
            }
            Directory.Delete(folder, recursive: true);
            Directory.Move(next, folder);
        }
    }

    // The folder of the mod the unpacked archive holds (ModSources); else why it holds none, or more than one.
    internal static string ManifestRoot(string unpacked)
    {
        var found = ModSources.Search(unpacked);
        if (found is [{ Zip: false } mod]) return ModSources.PathIn(unpacked, mod.Path);
        if (found.Count > 1) throw new InvalidDataException(ModSources.SeveralReason(found));
        if (found is [{ Zip: true } zip]) throw new InvalidDataException($"it holds {zip.Path}, a zip, and no mod.");
        throw new InvalidDataException(ModSources.Wrappers(unpacked).Select(NotAModReason).FirstOrDefault(reason => reason != null) ?? ModSources.NoModReason);
    }

    // Why an archive that holds no mod was added, when it is a known kind of not-a-mod: HD2Runtime's mod template (a
    // starter for writing HD2Runtime mods, which players took for HD2Runtime itself: 0.1.8 reports), or an HD2Runtime
    // mod's unbuilt sources. Null when it is neither.
    internal static string? NotAModReason(string folder)
    {
        var descriptor = Path.Combine(folder, "hd2runtime.json");
        if (!File.Exists(descriptor) || CosmeticPacks.IsPack(folder)) return null;
        string name = "", guid = "";
        try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(descriptor));
            if (document.RootElement.TryGetProperty("name", out var n) && n.ValueKind == JsonValueKind.String) name = n.GetString()!;
            if (document.RootElement.TryGetProperty("guid", out var g) && g.ValueKind == JsonValueKind.String) guid = g.GetString()!;
        }
        catch (Exception error) when (error is JsonException or IOException) { }
        if (guid == "auto" || name == "My HD2 Mod")
            return "this is HD2Runtime's mod template, a starter for writing HD2Runtime mods, not a mod to play. To run HD2Runtime, add " +
                "its runtime zip (HD2Runtime-<version>-runtime.zip) and Bingus Shared Loader instead.";
        return $"this is the source of an HD2Runtime mod{(name.Length > 0 ? $" ({name})" : "")}, not a built one: add the mod's released zip (with " +
            $"{CosmeticPacks.ManifestName}), or build it with its build.cmd first.";
    }
}

public static class ModLoaderPlan
{
    // [[helldivers2.exe+0x1A10268]] is the engine's loaded network configuration (HD2Runtime deposit-limit research).
    const string NetworkConfig = "helldivers2.exe\t1a10268";

    // forgeCreditChance: the share of loot caches that hold Forge Credits (ModSettings.ForgeCreditChance, else its default),
    // null to leave the game's loot roll alone.
    // warbonds: the session's mod warbonds (ModWarbonds), for their entries in the game's warbond table.
    // backendPort: where the session's backend listens, so the loader's paid-item guard can ask it (paid_guard.c).
    public static string Text(IReadOnlyList<ModManifest> codeMods, string logs, EntityProfile profile, string buildId, int? forgeCreditChance = null,
        IReadOnlyList<ModWarbonds.Warbond>? warbonds = null, int? backendPort = null)
    {
        var lines = new List<string> { "build\t" + buildId, "logs\t" + Field(logs), "network_config\t" + NetworkConfig,
            $"entity_region\t{profile.EntityRegionSize}\t{profile.MapHeader.ToLowerInvariant()}" };
        if (backendPort is > 0 and <= 65535) lines.Add(FormattableString.Invariant($"backend_port\t{backendPort}"));
        foreach (var (name, c) in profile.Components.OrderBy(c => c.Key, StringComparer.Ordinal))
            lines.Add($"component\t{name}\t{c.Offset}\t{c.Header.ToLowerInvariant()}\t{c.Index}\t{c.Indices}\t{c.Records}\t{c.RecordOffset}\t{c.Stride}");
        lines.Add("stats_schema\t" + StatsSchema.Fingerprint);
        foreach (var key in StatsSchema.Observed) lines.Add("observe\t" + key);
        if (forgeCreditChance is { } chance) lines.Add(FormattableString.Invariant($"forge_credits_chance\t{Math.Clamp(chance, 0, 100)}"));
        lines.AddRange(ModWarbonds.PlanLines(warbonds ?? []));
        // in the order given, a session's load order (ModCatalog.LoadOrder): code loads and stats apply in it, the last winning
        var mods = codeMods.Where(m => m.Enabled && m.NeedsLoader).ToList();
        if (mods.Count > 64 || mods.Sum(m => m.Packages.Count) > 64)
            throw new InvalidDataException("Mod loader plan exceeds its mod or package capacity.");
        if (mods.Sum(m => StatsData.Edits(m).Count()) is var statEdits && statEdits > StatsData.MaxEdits)
            throw new InvalidDataException($"The mods' stats edits add up to {statEdits}, over the {StatsData.MaxEdits} a session takes.");
        foreach (var mod in mods) lines.AddRange(ModLines(mod));
        if (Encoding.UTF8.GetByteCount(string.Join("\n", lines)) >= (16 << 20) - 1) throw new InvalidDataException("Mod loader plan exceeds 16 MiB.");
        return string.Join("\n", lines) + "\n";
    }

    // A network field type edit's fields after "nettype" in the plan (and after a live change's "modnet"), the mod id first:
    // the type's name, the kind and width it must have now, its minimum, and the width the mod asks.
    public static string[] NetFields(ModManifest mod, NetworkFieldTypeEdit t)
    {
        var invariant = CultureInfo.InvariantCulture;
        if (t.Name.Contains('\t') || t.Name.Contains('\n') || t.Name.Contains('\r')) throw new InvalidDataException("A network field type's name contains a tab or line break.");
        return [mod.Id, t.Name, t.ExpectKind.ToString(invariant), t.ExpectBits.ToString(invariant), t.ExpectMin.ToString(invariant), t.Bits.ToString(invariant)];
    }

    // A stats edit's fields after "stat" in the plan (and after a live change's "modstat"), the mod id first.
    public static string[] StatFields(ModManifest mod, StatsEdit e)
    {
        static string Field(string value) => value.Contains('\t') || value.Contains('\n') || value.Contains('\r')
            ? throw new InvalidDataException("A stats label contains a tab or line break.") : value;
        var invariant = CultureInfo.InvariantCulture;
        // a mod's content by name: "@<name>" for the row, "@<p|d|e>=<name>" for a reference (native stats.c numbers them)
        return [mod.Id, e.Kind, e.Component.Length == 0 ? "-" : e.Component, e.Resource.ToString("X16", invariant),
            e.RecordName != null ? "@" + Field(e.RecordName) : e.Record.ToString(invariant),
            e.Offset.ToString(invariant), e.Storage, e.ValueName != null ? $"@{e.ValueKind}={Field(e.ValueName)}" : e.Value.ToString("X8", invariant),
            e.Expect.HasValue ? e.Expect.Value.ToString("X8", invariant) : "-",
            e.Own ? "1" : "0", e.Shared ? "1" : "0", e.Unverified ? "1" : "0", Field(e.Label)];
    }

    // A mod's lines of the plan: the mod ("live": SDK 16, it may be taken out while the game runs), a code mod's version,
    // its stats edits, its network field types, its own packages and the game packages it patches.
    static IEnumerable<string> ModLines(ModManifest mod)
    {
        if (mod.HasCode && mod.DllPath == null) throw new InvalidDataException($"{mod.Id} is a source mod that was not built for this session.");
        yield return $"mod\t{mod.Id}\t{Field(mod.Folder)}\t{(mod.HasCode ? Field(mod.DllPath!) : "-")}{(mod.HasCode && mod.Live ? "\tlive" : "")}";
        // a code mod's version, for modloader.log beside its DLL's SHA-256 (older loaders skip the line)
        if (mod.HasCode && OneLine(mod.Version) is { Length: > 0 } version) yield return $"mod_version\t{mod.Id}\t{version}";
        foreach (var e in StatsData.Edits(mod)) yield return "stat\t" + string.Join('\t', StatFields(mod, e));
        foreach (var t in mod.NetworkFieldTypes) yield return "nettype\t" + string.Join('\t', NetFields(mod, t));
        foreach (var line in mod.Packages.Select(p => $"package\t{mod.Id}\t{p.Id:x16}\t{(p.Session ? "session" : "request")}").Concat(mod.PatchedArchives.Select(a => $"archive\t{mod.Id}\t{a:x16}"))) yield return line;
    }

    static string Field(string value) => value.Contains('\t') || value.Contains('\n') || value.Contains('\r')
        ? throw new InvalidDataException("A path in the mod loader plan contains a tab or line break.") : value;

    // free text, on one line of at most 63 characters (the loader's room)
    static string OneLine(string value)
    {
        var line = new string([.. value.Select(c => char.IsControl(c) ? ' ' : c)]).Trim();
        return line.Length > 63 ? line[..63] : line;
    }
}

// The Mods page's settings: <installation>/mods/hellforge-mods.json {"format":1,"disabled":[ids],"order":[ids],"packs":{...},
// "blocked":[ids],"trusted":[TrustedMod],"share":true,"showEditedStats":false,"listPublic":true,"hostStats":false}. Mods are on by default, so a mod
// dropped into the folder loads without any setup.
public static partial class ModSettings
{
    public const string FileName = "hellforge-mods.json";
    // The switches of installations from before the rename, read until the next change writes FileName.
    public const string LegacyFileName = "bts-mods.json";

    // What this process wrote last: the Mods page tells its own saves from another program's (HellForge.Cli, a mod manager) by it.
    public static string? LastWritten { get; private set; }

    // What the Mods page keeps: mods switched off, the order (top first; the bottom mod loads first, as in the
    // community's managers), and each cosmetic pack's choice. Mod sync (ModSyncPlan): mods whose lobbies the player never
    // wants to see or join (Blocked, by id), and whether joiners may download this player's mods when hosting (Share).
    // The Galactic Map's public lobbies: whether lobbies whose host plays with edited stats (which joiners take) are shown,
    // and whether this player's own lobby is listed for other HellForge players while it is Public (ListPublic, on by
    // default; off, a Public lobby still admits whoever reaches it, but no stranger can find it).
    // HostStats: hosting, whether friends play with this player's editor changes (the in-game editor's Local Stats, mod
    // content values and arm swaps) instead of their own (off by default: everyone keeps their own; StatsShare).
    // Trusted: mods the player trusted on mod sync's prompt (TRUST), each by its exact content (id and content hash), with
    // its name and version, the player who hosted it and when: they download as the verified list's do (ModSyncPlan). One
    // trusted from a host who is not a Steam friend (Stranger), or on a sandboxed game's own prompt (Sandboxed), counts
    // only in a sandboxed session (TrustedMod.SandboxOnly).
    public sealed record State(HashSet<string> Disabled, List<string> Order, Dictionary<string, CosmeticPacks.Choice> Choices)
    {
        public HashSet<string> Blocked { get; } = new(StringComparer.Ordinal);
        public List<TrustedMod> Trusted { get; } = [];
        public bool Trusts(string id, string hash, bool sandboxed = false) => Trusted.Any(t => t.Id == id && t.Hash == hash && (sandboxed || !t.SandboxOnly));
        public bool Share { get; set; } = true;
        public bool ShowEditedStats { get; set; }
        public bool ListPublic { get; set; } = true;
        public bool HostStats { get; set; }
        // Experimental: a session's mods may change while the game runs (LiveMods). Off, every change waits for a restart.
        public bool LiveChanges { get; set; }
        public bool SkipIncompatibleLua { get; set; } = true;
        // The choice lives under "strangers" ("on"/"off"); a legacy "playWithStrangers" keeps its value (ReadStrangers).
        // Null: never chosen.
        public bool? PlayWithStrangers { get; set; }
        // The first session that ran with strangers on by default showed its warning, in the launcher's Play page.
        public bool StrangersWarned { get; set; }
        // Forge Credits (the game's Super Credits pickup) in this share, 0 to 100, of the random loot caches at points of
        // interest; null is HellForge's (DefaultForgeCreditChance). The loader applies it to every mission's loot roll
        // (forge_credits.c).
        public int? ForgeCreditChance { get; set; }
        // The Mods page's offer to bring over a kept version's mod list (KeptVersions.ImportSources) was taken or dismissed.
        public bool ImportDone { get; set; }
    }

    // HellForge's share of loot caches that hold Forge Credits: the game's 20 % for Super Credits, raised for a nicer
    // progression (they open warbonds).
    public const int DefaultForgeCreditChance = 30;

    public static State Read(string modsFolder)
    {
        var path = Path.Combine(modsFolder, FileName);
        if (!File.Exists(path)) path = Path.Combine(modsFolder, LegacyFileName);
        var state = new State(new HashSet<string>(StringComparer.Ordinal), [], new Dictionary<string, CosmeticPacks.Choice>(StringComparer.Ordinal));
        try
        {
            if (!File.Exists(path)) return state;
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            var root = document.RootElement;
            AddTexts(root, "disabled", state.Disabled);
            AddTexts(root, "blocked", state.Blocked);
            ReadTrusted(root, state);
            ReadSwitches(root, state);
            state.SkipIncompatibleLua = !root.TryGetProperty("skipIncompatibleLua", out var skipLua) || skipLua.ValueKind != JsonValueKind.False;
            ReadOrder(root, state);
            ReadPacks(root, state);
            state.ImportDone = root.TryGetProperty("importDone", out var imported) && imported.ValueKind == JsonValueKind.True;
        }
        catch (Exception error) when (error is JsonException or IOException) { }
        return state;
    }

    // The texts of the list root[name], if it is one, into a set.
    static void AddTexts(JsonElement root, string name, HashSet<string> into)
    {
        if (root.TryGetProperty(name, out var list) && list.ValueKind == JsonValueKind.Array)
            foreach (var e in list.EnumerateArray()) if (e.ValueKind == JsonValueKind.String) into.Add(e.GetString()!);
    }

    static void ReadTrusted(JsonElement root, State state)
    {
        if (root.TryGetProperty("trusted", out var trusted) && trusted.ValueKind == JsonValueKind.Array)
            foreach (var e in trusted.EnumerateArray())
                if (TrustedMod.Read(e) is { } mod && !state.Trusted.Any(t => t.Id == mod.Id && t.Hash == mod.Hash)) state.Trusted.Add(mod);
    }

    // The switches: each changes from its default only when the file says the other value.
    static void ReadSwitches(JsonElement root, State state)
    {
        if (root.TryGetProperty("share", out var share) && share.ValueKind == JsonValueKind.False) state.Share = false;
        if (root.TryGetProperty("showEditedStats", out var edited) && edited.ValueKind == JsonValueKind.True) state.ShowEditedStats = true;
        if (root.TryGetProperty("listPublic", out var listed) && listed.ValueKind == JsonValueKind.False) state.ListPublic = false;
        if (root.TryGetProperty("hostStats", out var hostStats) && hostStats.ValueKind == JsonValueKind.True) state.HostStats = true;
        if (root.TryGetProperty("liveChanges", out var liveChanges) && liveChanges.ValueKind == JsonValueKind.True) state.LiveChanges = true;
        state.PlayWithStrangers = ReadStrangers(root);
        if (root.TryGetProperty("strangersWarned", out var warned) && warned.ValueKind == JsonValueKind.True) state.StrangersWarned = true;
        if (root.TryGetProperty("forgeCreditChance", out var chance) && chance.ValueKind == JsonValueKind.Number && chance.TryGetInt32(out var percent) &&
            percent is >= 0 and <= 100) state.ForgeCreditChance = percent;
    }

    // The stranger choice: "strangers" wins when present. A legacy playWithStrangers keeps its value: true was a deliberate
    // on, and false stays off. Earlier versions wrote false for everyone who saved any setting, so it cannot tell a player
    // who turned strangers off from one who never chose, and off is the side that cannot let a stranger in unasked: the
    // sandboxed default is only for settings without either key.
    static bool? ReadStrangers(JsonElement root)
    {
        if (root.TryGetProperty("strangers", out var current))
            return current.ValueKind == JsonValueKind.String
                ? current.GetString() switch { "on" => true, "off" => false, _ => null }
                : null;
        if (!root.TryGetProperty("playWithStrangers", out var legacy)) return null;
        return legacy.ValueKind switch { JsonValueKind.True => true, JsonValueKind.False => false, _ => null };
    }

    static void ReadOrder(JsonElement root, State state)
    {
        if (root.TryGetProperty("order", out var order) && order.ValueKind == JsonValueKind.Array)
            foreach (var e in order.EnumerateArray()) if (e.ValueKind == JsonValueKind.String && !state.Order.Contains(e.GetString()!)) state.Order.Add(e.GetString()!);
    }

    static void ReadPacks(JsonElement root, State state)
    {
        if (root.TryGetProperty("packs", out var packs) && packs.ValueKind == JsonValueKind.Object)
            foreach (var pack in packs.EnumerateObject()) state.Choices[pack.Name] = ReadChoice(pack.Value);
    }

    // A cosmetic pack's choice: its options switched off, and each option's sub-option.
    static CosmeticPacks.Choice ReadChoice(JsonElement pack)
    {
        var off = pack.TryGetProperty("off", out var o) && o.ValueKind == JsonValueKind.Array
            ? o.EnumerateArray().Where(x => x.ValueKind == JsonValueKind.String).Select(x => x.GetString()!).ToHashSet(StringComparer.Ordinal) : [];
        var sub = new Dictionary<string, string>(StringComparer.Ordinal);
        if (pack.TryGetProperty("sub", out var s) && s.ValueKind == JsonValueKind.Object)
            foreach (var item in s.EnumerateObject()) if (item.Value.ValueKind == JsonValueKind.String) sub[item.Name] = item.Value.GetString()!;
        return new(off, sub);
    }

    public static HashSet<string> Disabled(string modsFolder) => Read(modsFolder).Disabled;

    public static void SetEnabled(string modsFolder, string id, bool enabled) => SetEnabled(modsFolder, [id], enabled);

    // Several mods with one write (ModBatch.Switch).
    public static void SetEnabled(string modsFolder, IEnumerable<string> ids, bool enabled) => Change(modsFolder, state =>
    {
        foreach (var id in ids)
            if (enabled) state.Disabled.Remove(id);
            else state.Disabled.Add(id);
    });

    // The Mods page's order, top first.
    public static void SetOrder(string modsFolder, IEnumerable<string> topFirst) => Change(modsFolder, state =>
    {
        state.Order.Clear();
        state.Order.AddRange(topFirst.Distinct(StringComparer.Ordinal));
    });

    public static void SetChoice(string modsFolder, string id, CosmeticPacks.Choice choice) => Change(modsFolder, state => state.Choices[id] = choice);

    // A mod whose id changed (a zipped pack without a name of its own, unpacked into a folder: ModInstaller) keeps its
    // switch, its place in the order and its pack choice. Nothing changes when the new id has settings of its own already.
    public static void RenameId(string modsFolder, string from, string to)
    {
        var state = Read(modsFolder);
        if (from == to || state.Disabled.Contains(to) || state.Order.Contains(to) || state.Choices.ContainsKey(to) ||
            !(state.Disabled.Contains(from) || state.Order.Contains(from) || state.Choices.ContainsKey(from))) return;
        Change(modsFolder, s =>
        {
            if (s.Disabled.Remove(from)) s.Disabled.Add(to);
            var at = s.Order.IndexOf(from);
            if (at >= 0) s.Order[at] = to;
            if (s.Choices.Remove(from, out var choice)) s.Choices[to] = choice;
        });
    }

    // Mod sync's blocklist: a lobby running a blocked mod is hidden and never joined (ModSyncPlan).
    public static void SetBlocked(string modsFolder, string id, bool blocked) => Change(modsFolder, state =>
    {
        if (blocked) state.Blocked.Add(id);
        else state.Blocked.Remove(id);
    });

    // Mod sync's trusted mods: one the player trusted (that exact content) downloads as a verified one does (a stranger's
    // only while sandboxed); untrusted (the Mods page), it is the player's to install again.
    // A trust of the same content that counts everywhere stays as it is: trusting it again where it would count only
    // sandboxed (a stranger host, a sandboxed game's prompt) does not narrow it.
    public static void SetTrusted(string modsFolder, TrustedMod mod) => Change(modsFolder, state =>
    {
        if (mod.SandboxOnly && state.Trusted.Any(t => t.Id == mod.Id && t.Hash == mod.Hash && !t.SandboxOnly)) return;
        state.Trusted.RemoveAll(t => t.Id == mod.Id && t.Hash == mod.Hash);
        state.Trusted.Add(mod);
    });

    public static void Untrust(string modsFolder, string id, string hash) => Change(modsFolder, state => state.Trusted.RemoveAll(t => t.Id == id && t.Hash == hash));

    // Hosting: whether joiners who lack this player's mods may download them from this machine.
    public static void SetShare(string modsFolder, bool share) => Change(modsFolder, state => state.Share = share);

    // The Galactic Map: whether public lobbies whose host plays with edited stats are shown.
    public static void SetShowEditedStats(string modsFolder, bool show) => Change(modsFolder, state => state.ShowEditedStats = show);

    // Hosting: whether this player's Public lobbies are listed on other HellForge players' Galactic Map.
    public static void SetListPublic(string modsFolder, bool list) => Change(modsFolder, state => state.ListPublic = list);
    // Hosting: whether friends play with this player's editor changes instead of their own.
    public static void SetHostStats(string modsFolder, bool host) => Change(modsFolder, state => state.HostStats = host);

    // null: the game's own odds.
    public static void SetForgeCreditChance(string modsFolder, int? percent) => Change(modsFolder, state =>
        state.ForgeCreditChance = percent is null or (>= 0 and <= 100) ? percent : throw new InvalidDataException("A Forge Credits chance is 0 to 100."));
    public static int? ForgeCreditChance(string modsFolder) => Read(modsFolder).ForgeCreditChance;

    static void Change(string modsFolder, Action<State> change)
    {
        var state = Read(modsFolder);
        change(state);
        Directory.CreateDirectory(modsFolder);
        var path = Path.Combine(modsFolder, FileName);
        var root = new JsonObject
        {
            ["format"] = 1,
            ["disabled"] = new JsonArray([.. state.Disabled.Order(StringComparer.Ordinal).Select(id => (JsonNode?)id)]),
            ["order"] = new JsonArray([.. state.Order.Select(id => (JsonNode?)id)]),
            ["packs"] = new JsonObject(state.Choices.OrderBy(c => c.Key, StringComparer.Ordinal).Select(c => KeyValuePair.Create(c.Key, (JsonNode?)new JsonObject
            {
                ["off"] = new JsonArray([.. c.Value.Off.Order(StringComparer.Ordinal).Select(o => (JsonNode?)o)]),
                ["sub"] = new JsonObject(c.Value.Sub.OrderBy(s => s.Key, StringComparer.Ordinal).Select(s => KeyValuePair.Create(s.Key, (JsonNode?)s.Value)))
            }))),
            ["blocked"] = new JsonArray([.. state.Blocked.Order(StringComparer.Ordinal).Select(id => (JsonNode?)id)]),
            ["trusted"] = new JsonArray([.. state.Trusted.Select(t => (JsonNode?)t.ToJson())]),
            ["share"] = state.Share,
            ["showEditedStats"] = state.ShowEditedStats,
            ["listPublic"] = state.ListPublic,
            ["hostStats"] = state.HostStats
        };
        // Written only when the player chose, so "never chosen" survives a round trip and the sandbox default applies. The
        // old playWithStrangers key is not written; a legacy value is migrated to "on"/"off" by the next save.
        if (state.PlayWithStrangers is { } chosen) root["strangers"] = chosen ? "on" : "off";
        if (state.LiveChanges) root["liveChanges"] = true;
        if (!state.SkipIncompatibleLua) root["skipIncompatibleLua"] = false;
        if (state.StrangersWarned) root["strangersWarned"] = true;
        if (state.ForgeCreditChance is { } forgeCredits) root["forgeCreditChance"] = forgeCredits;
        if (state.ImportDone) root["importDone"] = true;
        var text = root.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
        File.WriteAllText(path + ".tmp", text);
        LastWritten = text;
        File.Move(path + ".tmp", path, overwrite: true);
        File.Delete(Path.Combine(modsFolder, LegacyFileName));
    }
}

// A mod the player trusted on mod sync's prompt: its id and content hash (ModSets.ContentHash: that exact content, no
// other version or bytes), its name and version as the host listed them, the player who hosted it (their name, then their
// SteamID64), when (UTC, ISO 8601), whether that host was not a Steam friend (Stranger, "stranger": true: trusted in a
// sandboxed session, and counted only in one), and whether it was trusted on a sandboxed game's own prompt (Sandboxed,
// "sandboxed": true): code in that game can send the prompt's answer as well as the player, so such a trust counts only
// where that code could already run, in a sandboxed session; the launcher's prompt, outside the sandbox, gives a whole
// one. In hellforge-mods.json's "trusted"; an entry that is malformed is left out.
public sealed record TrustedMod(string Id, string Hash, string Name, string Version, string From, string Since, bool Stranger = false, bool Sandboxed = false)
{
    // Counts only in a sandboxed session (ModSettings.State.Trusts).
    public bool SandboxOnly => Stranger || Sandboxed;

    public JsonObject ToJson()
    {
        var json = new JsonObject { ["id"] = Id, ["hash"] = Hash, ["name"] = Name, ["version"] = Version, ["from"] = From, ["since"] = Since };
        if (Stranger) json["stranger"] = true;
        if (Sandboxed) json["sandboxed"] = true;
        return json;
    }

    public static TrustedMod? Read(JsonElement e)
    {
        if (e.ValueKind != JsonValueKind.Object) return null;
        string Text(string name, int max) => e.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String && v.GetString()!.Length <= max &&
            !v.GetString()!.Any(char.IsControl) ? v.GetString()! : "";
        var mod = new TrustedMod(Text("id", 64), Text("hash", 64), Text("name", 80), Text("version", 32), Text("from", 120), Text("since", 40),
            e.TryGetProperty("stranger", out var stranger) && stranger.ValueKind == JsonValueKind.True,
            e.TryGetProperty("sandboxed", out var sandboxed) && sandboxed.ValueKind == JsonValueKind.True);
        return ModCatalog.IsModId(mod.Id) && ModSets.Hex(mod.Hash, 64) ? mod : null;
    }
}

// Where the game keeps entity component records, for the supported build (entity-profile.json, exported from
// HD2Runtime's reviewed schema by scripts/ExportEntityProfile.py).
public sealed record ComponentSchema(long Offset, string Header, int Index, int Indices, int Records, int RecordOffset, int Stride, uint Type);
public sealed record EntityProfile(string ExeSha256, string GameDllSha256, long EntityRegionSize, string MapHeader, int MapRows,
    IReadOnlyDictionary<string, ComponentSchema> Components)
{
    static readonly Lazy<EntityProfile> current = new(() =>
    {
        using var stream = typeof(EntityProfile).Assembly.GetManifestResourceStream("HellForge.Core.entity-profile.json")
            ?? throw new InvalidDataException("The entity profile is not embedded.");
        return JsonSerializer.Deserialize(stream, CoreJson.Default.EntityProfile)
            ?? throw new InvalidDataException("The entity profile is empty.");
    });
    public static EntityProfile Current => current.Value;
}

// The engine's IdString32 for names in its network configuration: the upper half of MurmurHash64A (seed 0).
public static class EngineHash
{
    public static uint Id32(string name) => (uint)(Murmur64A(Encoding.UTF8.GetBytes(name)) >> 32);

    public static ulong Murmur64A(ReadOnlySpan<byte> data)
    {
        const ulong m = 0xC6A4A7935BD1E995;
        var h = (ulong)data.Length * m;
        var whole = data.Length / 8 * 8;
        for (var i = 0; i < whole; i += 8)
        {
            var k = BitConverter.ToUInt64(data.Slice(i, 8)) * m;
            k ^= k >> 47;
            h = (h ^ (k * m)) * m;
        }
        if (whole != data.Length)
        {
            ulong tail = 0;
            for (var i = data.Length - 1; i >= whole; i--) tail = (tail << 8) | data[i];
            h = (h ^ tail) * m;
        }
        h ^= h >> 47;
        h *= m;
        return h ^ (h >> 47);
    }
}
