namespace HellForge.Core;

// The Mods page's search and filters. They only hide rows: the order, the groups and what is on stay as they are.
// Manifests have no author field; an id starts with its owner (owner.mod-id), so searching for an author finds the id.
public static class ModFilter
{
    public enum State { All, On, Off }

    public enum Kind { All, Gameplay, PerPlayer, ClientOnly, Code, StatsOrData, Cosmetic }

    public static bool Matches(ModManifest mod, string search, State state, Kind kind) =>
        Searched(mod, search) && state switch { State.On => mod.Enabled, State.Off => !mod.Enabled, _ => true } && Is(mod, kind);

    // Every word of the search is in the name or the id, whatever the case.
    public static bool Searched(ModManifest mod, string search) =>
        search.Split(' ', StringSplitOptions.RemoveEmptyEntries).All(word =>
            mod.Name.Contains(word, StringComparison.OrdinalIgnoreCase) || mod.Id.Contains(word, StringComparison.OrdinalIgnoreCase));

    // Gameplay, PerPlayer and ClientOnly are the page's groups; the others are what the row's tags say.
    public static bool Is(ModManifest mod, Kind kind) => kind switch
    {
        Kind.Gameplay => mod.Gameplay && ModCatalog.Tier(mod) == CoopTier.Shared,
        Kind.PerPlayer => mod.Gameplay && ModCatalog.Tier(mod) == CoopTier.PerPlayer,
        Kind.ClientOnly => mod.Cosmetic,
        Kind.Code => mod.HasCode || mod.Lua,
        Kind.StatsOrData => mod.Stats.Count > 0 || mod.HasRewards || mod.HasDataSpec || mod.DataFiles.Count > 0 || mod.HasNative,
        Kind.Cosmetic => mod.Pack != null,
        _ => true
    };
}
