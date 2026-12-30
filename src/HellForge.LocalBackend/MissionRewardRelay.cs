using System.Globalization;
using System.Text.Json;

namespace HellForge.LocalBackend;

public sealed class MissionRewardRelay
{
    internal sealed record Result(string Mission, int Difficulty, bool Success, int Objectives, long Common, long Rare, long Super, uint[]? Packages = null, string? Rows = null)
    {
        internal const uint CommonId = 0xEDF6EAF5, RareId = 0xB1ED1C41, SuperId = 0xDAC0E9DB;
        internal bool Valid => Guid.TryParseExact(Mission, "D", out var id) && id != Guid.Empty && id.ToString("D") == Mission &&
            (Rows == null || MissionRows.Parse(Rows, Difficulty, Success) != null) && Difficulty is >= 1 and <= 11 && Objectives is >= 0 and <= 20 &&
            Common is >= 0 and <= 500 && Rare is >= 0 and <= 250 && Super is >= 0 and <= 100 &&
            (Packages == null || Packages.Length <= MissionService.MaxPackageUpdates && !Packages.Contains(0u) &&
                Packages.Distinct().Count() == Packages.Length);

        // Paid by the recipient's own rules, never by the host's. Only the host reports Mission/end. Activity pickups already have their own receipts and network path.
        internal bool? Credit(ProfileStore store, ulong recipient, List<MasteryTrack> tracks, List<WeaponMastery.Earned> updates, EconomyRules rules)
        {
            using var guard = MissionRewardOutbox.LockProfiles(store, out var profiles);
            if (profiles != null && MissionRewardOutbox.OtherReceipt(profiles, store.FilePath!, Mission, recipient) is { } known)
                return known ? false : null;
            var economy = MissionEconomy.Calculate(new(Rows, Difficulty, Success, Objectives), rules);
            var items = new Dictionary<uint, long>();
            if (economy.Medals > 0) items[MissionService.MedalsMixId] = economy.Medals;
            if (economy.Requisition > 0) items[MissionService.RequisitionMixId] = economy.Requisition;
            if (Common > 0) items[CommonId] = Common;
            if (Rare > 0) items[RareId] = Rare;
            if (Super > 0) items[SuperId] = Super;
            var xp = economy.XP;
            return store.ApplyMissionRewards(xp, items, Mission, (progress, inventory) =>
            {
                foreach (var track in tracks)
                    updates.Add(WeaponMastery.Earn(track, progress, inventory, xp, id => store.Grantable(id, inventory)));
                MissionRewardOutbox.Record(progress, Mission, recipient);
                DeferredMastery.Remember(progress, Mission, Packages ?? [], tracks, xp);
            });
        }
    }

    internal Action<string>? Log;
    internal Action<string>? Started;
    internal Func<string, ulong, ulong, bool>? Observed;
    internal Action<ProfileStore>? Recover;
    internal Func<ulong, ProfileStore?>? Store;
    internal Func<ulong, ulong, bool>? Eligible;
    // A Steam friend's undelivered payout is kept for 30 days, anyone else's for an hour: long enough to come back after a
    // lost connection, and players met once don't pile up in the host's profile.
    internal Func<ulong, bool>? IsFriend;
    static readonly TimeSpan KeptForFriend = TimeSpan.FromDays(30), KeptForOthers = TimeSpan.FromHours(1);
    DateTime KeptUntil(ulong guest) => DateTime.UtcNow + (IsFriend?.Invoke(guest) == false ? KeptForOthers : KeptForFriend);
    internal record Display(ulong Account, WeaponMastery.Earned Weapon);
    internal Func<MissionRewardOutbox.Delivery[], List<Display>>? Paid;
    internal Func<string, ulong, string?>? RecipientProfile;
    internal Func<ulong, Result, List<WeaponMastery.Earned>, bool?>? Credit;
    // A friend's mission this backend just paid its player: what for, and the weapons' new levels.
    internal sealed record PaidMission(string Mission, int Difficulty, MissionEconomy.Payout Pay, IReadOnlyList<WeaponMastery.Earned> Weapons);
    internal Action<PaidMission>? PaidHere;

    internal MissionRewardOutbox.Delivery[] Prepare(JsonElement body, ulong host, string? mission,
        MissionEconomy.Facts facts, Dictionary<uint, long> grants)
    {
        var (rows, difficulty, success, objectives) = facts;
        if (host == 0 || Eligible == null || mission == null || body.ValueKind != JsonValueKind.Object ||
            !body.TryGetProperty("participants", out var players) || players.ValueKind != JsonValueKind.Array ||
            players.GetArrayLength() is < 2 or > 16) return [];
        var roster = Listed(players, mission);
        // no more samples than a profile holds: a result over that is refused whole (Valid)
        var result = new Result(mission, difficulty, success, Math.Min(objectives, 20), Math.Min(grants.GetValueOrDefault(Result.CommonId), 500),
            Math.Min(grants.GetValueOrDefault(Result.RareId), 250), Math.Min(grants.GetValueOrDefault(Result.SuperId), 100), Rows: rows);
        if (!roster.ContainsKey(host) || !result.Valid)
        {
            Log?.Invoke($"Mission reward {mission}: nobody else is paid ({(result.Valid ? "this player is not in the report" : "the report's result is out of range")})");
            return [];
        }
        var deliveries = new List<MissionRewardOutbox.Delivery>();
        foreach (var (id, player) in roster)
        {
            if (id == host || (!Eligible(host, id) && Observed?.Invoke(mission, host, id) != true)) continue;
            var packages = MissionService.ReportedPackages(player).Distinct().Take(MissionService.MaxPackageUpdates).ToArray();
            var recipientProfileId = RecipientProfile?.Invoke(mission, id);
            if (!CoopProfileIdentity.ValidId(recipientProfileId)) recipientProfileId = null;
            deliveries.Add(new(host, id, result with { Packages = packages }, KeptUntil(id), recipientProfileId));
        }
        return deliveries.ToArray();
    }

    // The report's players by account. An entry that names no account, or one already listed, is left out alone: the rest of
    // the squad is still paid.
    Dictionary<ulong, JsonElement> Listed(JsonElement players, string mission)
    {
        var roster = new Dictionary<ulong, JsonElement>();
        var skipped = 0;
        foreach (var player in players.EnumerateArray())
            if (player.ValueKind != JsonValueKind.Object || !player.TryGetProperty("platformAccountId", out var account) ||
                account.ValueKind != JsonValueKind.String ||
                !ulong.TryParse(account.GetString(), NumberStyles.None, CultureInfo.InvariantCulture, out var id) ||
                id == 0 || !roster.TryAdd(id, player)) skipped++;
        if (skipped > 0) Log?.Invoke($"Mission reward {mission}: {skipped} of {players.GetArrayLength()} listed players left out (no usable account, or listed twice)");
        return roster;
    }
}
