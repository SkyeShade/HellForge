using System.Text.Json.Nodes;
using HellForge.Core;

namespace HellForge.LocalBackend;

internal static class DeferredMastery
{
    internal const string Section = "coopDeferredMasteryV1";

    internal static void Remember(JsonObject progress, string mission, uint[] packages, List<MasteryTrack> tracks, long xp)
    {
        if (xp <= 0) return;
        var missing = packages.Except(tracks.Select(t => t.Package)).Where(id => WeaponMastery.Vanilla(id) == null);
        foreach (var id in missing)
        {
            if (progress[Section] is not JsonObject pending) progress[Section] = pending = new JsonObject();
            pending[$"{mission}/{id}"] = xp;
        }
    }

    // Resolve the mod registry outside the profile lock. Recheck each debt inside the same save as its XP.
    internal static void Recover(ProfileStore store, Func<IEnumerable<uint>, List<MasteryTrack>> resolve)
    {
        if (store.DeferredWeapons() is not { } pending) return;
        var tracks = new Dictionary<uint, MasteryTrack?>();
        var candidates = new List<(string Key, string Mission, MasteryTrack? Track)>();
        foreach (var (key, _) in pending)
        {
            if (key.Length < 38 || key[36] != '/' || !uint.TryParse(key.AsSpan(37), out var id)) continue;
            if (!tracks.TryGetValue(id, out var track))
                tracks[id] = track = resolve([id]).SingleOrDefault();
            candidates.Add((key, key[..36], track));
        }
        store.TryChange((progress, inventory) =>
        {
            if (progress[Section] is not JsonObject debts) return false;
            var changed = false;
            foreach (var (key, mission, track) in candidates)
            {
                if (ModPackages.Whole(debts[key]) is not long xp || xp <= 0) continue;
                if (MissionRewardOutbox.Recorded(progress, mission))
                {
                    if (track == null) continue;
                    WeaponMastery.Earn(track, progress, inventory, xp, id => store.Grantable(id, inventory));
                }
                debts.Remove(key);
                changed = true;
            }
            if (debts.Count == 0) progress.Remove(Section);
            return changed;
        });
    }
}
