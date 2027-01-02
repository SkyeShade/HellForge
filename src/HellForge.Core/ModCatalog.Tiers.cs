using System.Text.Json;
using HellForge.Core.GameData;

namespace HellForge.Core;

// Whose a mod's changes are in co-op: the player's own, or every player's (CoopTier).
public static partial class ModCatalog
{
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
}
