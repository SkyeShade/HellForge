using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;

namespace HellForge.LocalBackend;

// Local operation and mission lifecycle. Request and reply shapes were decoded from the client:
//   POST /Operation/Create          0xaa641804  body {operations:[{id, seed, warId, planetIndex, campaignId, type,
//                                               difficulty, race, ...missions}]}, reply {operations:[{id, rewards, backupRewards}]} (parser 0x105d9d0)
//   POST /Operation/Mission/Start   0xc50b20e7  reply {missionId: string} (parser 0x107d980)
//   POST /Operation/Mission/end     0x1e555ea6  body from 0x11e9680 (missionSuccess, difficultyType, objectives,
//                                               lootedItems, heavyLootedItems, ...), reply parsed by 0x105e3e0/0x105e6b0
//   POST /Operation/Mission/Activity 0x385dc715 builder 0x12c2940 {missionId, activityId32, objectId, participants:[account
//                                               ids], gmiStr}, sent once every player confirmed a pickup; reply {rewards:[
//                                               {platformAccountId: string, rewards:[{mixId, amount}] (15 at most)}]} (parsers
//                                               0x105e010, 0x105e190, 0x1044660). The client adds the local player's entry
//                                               (0x1370a20) and forwards each other one to that player's game (0xA0823945).
//   POST /Operation/Mission/SetMaxRewards, POST /Operation/Abandon: no reply fields are read.
//   POST /Progression/inventory/consume  0xeea479dc  body {consumedItems:[{mixId, amount}]} sent as a mission ends (the
//                                               dispatcher has no reply case for it): acknowledged, nothing taken.
// Rewards are local rules, not Arrowhead's: XP by difficulty, success and objectives; requisition; medals for a won
// mission; looted samples as the client reports them. MissionEconomy works them out from the report's rows, level 11's (a
// mod's, native/mod-loader/difficulty.c) too. Each mission id is paid once (ProfileStore.ApplyMissionRewards). Mastery: docs/internals.md.
public sealed class MissionService
{
    public const uint RequisitionMixId = 0xD7150EEC;
    // The medals a player holds and spends on warbond pages (every warbond's medalsConsumableMixId; catalogue maxCap 250).
    public const uint MedalsMixId = 1276729503;
    // The "medals" reward item the live server names in its rewards (major orders, medal packages); the client turns it
    // into MedalsMixId when it adds it (game.dll 0x136efa8). Shown on the operation's reward card.
    public const uint MedalRewardMixId = 0x3584C850;

    readonly ProfileStore profile;
    internal EconomyRules Rules { get; private init; } = EconomyRules.Hmo5;
    readonly Action<string>? log;
    // What missions pay, and where each one paid is noted; the live game's values without it.
    public SessionRewards? SessionRewards { init { if (value != null) (Rules, log) = (EconomyRules.From(value.Table), value.Log); } }

    readonly PickupRelay? pickups;
    readonly MissionRewardRelay? settlements;
    // The player's pile amounts (Settings > Mission Pickups); the defaults without it.
    public MissionPickupSource? PickupSettings { get; init; }
    MissionPickupTable PickupTable => PickupSettings?.Current ?? new MissionPickupTable();

    // This session's mod weapons, set by LocalBackend: their packages earn too.
    public RegisteredItems? Registered { get; init; }
    // The player's Steam account, which picks them out of a report that lists the whole squad; set by the backend's program.
    public ulong? LocalAccount { get; init; }

    public MissionService(ProfileStore profile, PickupRelay? pickups = null, MissionRewardRelay? settlements = null)
    {
        this.profile = profile;
        this.pickups = pickups;
        this.settlements = settlements;
        if (settlements != null) settlements.Recover = store => DeferredMastery.Recover(store, ResolveTracks);
        if (settlements != null) settlements.Store = account => LocalAccount == account ? profile : null;
        if (settlements != null) settlements.Credit = (recipient, result, updates) =>
            LocalAccount == recipient ? CreditGuest(recipient, result, updates) : null;
        if (pickups != null) (pickups.Credit, pickups.Own) = (Credit, () => PickupTable);
    }

    // A mission a friend hosted, paid to this player by this player's own values.
    bool? CreditGuest(ulong recipient, MissionRewardRelay.Result result, List<WeaponMastery.Earned> updates)
    {
        var paid = result.Credit(profile, recipient, ResolveTracks(result.Packages ?? []), updates, Rules);
        if (paid != true) return paid;
        var pay = MissionEconomy.Calculate(new(result.Rows, result.Difficulty, result.Success, result.Objectives), Rules);
        Note("as a guest, ", result.Difficulty, result.Success, pay);
        settlements!.PaidHere?.Invoke(new(result.Mission, result.Difficulty, pay, updates));
        return true;
    }

    void Note(string who, int difficulty, bool success, MissionEconomy.Payout pay) => log?.Invoke(string.Create(System.Globalization.CultureInfo.InvariantCulture,
        $"{who}D{difficulty} {(success ? "won" : "lost")}: {pay.XP} XP, {pay.Requisition} requisition, {pay.Medals} medals ({(pay.HasPrices ? $"x{pay.Factor:0.####}" : "the report had no usable rows, so the fallback paid")})."));

    // The HellForge war, told of each mission (HellForgeWar); its reports never change a reply.
    public HellForgeWar? Reports { get; init; }

    public static bool Handles(string path) => path is "/Operation/Create" or "/Operation/Abandon" or "/Operation/Mission/Start"
        or "/Operation/Mission/end" or "/Operation/Mission/Activity" or "/Operation/Mission/SetMaxRewards" or "/Progression/inventory/consume";

    public (JsonNode Reply, string Outcome) Handle(string path, JsonElement body)
    {
        var answer = Answer(path, body);
        // after the reply is made, so a report can neither delay nor change it (each runs in the background)
        switch (path)
        {
            case "/Operation/Create": Reports?.OperationsCreated(body); break;
            case "/Operation/Mission/Start":
                var mission = (string)answer.Reply["missionId"]!;
                settlements?.Started?.Invoke(mission);
                Reports?.MissionStarted(body, mission);
                break;
            case "/Operation/Mission/end": Reports?.MissionEnded(body); break;
            case "/Operation/Abandon":
                if (body.ValueKind == JsonValueKind.Object && TryInt(body, "operationId", out var abandoned))
                    profile.UpdateOperationLevels(new Dictionary<long, int> { [abandoned] = 0 });
                Reports?.OperationAbandoned(body);
                break;
        }
        return answer;
    }

    (JsonNode Reply, string Outcome) Answer(string path, JsonElement body) => path switch
    {
        "/Operation/Create" => (Create(body), "operation_created"),
        "/Operation/Mission/Start" => (new JsonObject { ["missionId"] = Guid.NewGuid().ToString() }, "mission_started"),
        "/Operation/Mission/end" => (End(body), "mission_ended"),
        "/Operation/Mission/Activity" => (Activity(body), "mission_activity"),
        "/Progression/inventory/consume" => (new JsonObject(), "items_consumed"),
        _ => (new JsonObject(), "acknowledged")
    };

    // The pickups' activities (hash32 of "mission_activity_<type>", set at spawn by 0x593d30): a Super Credits pile (Forge
    // Credits), medals and requisition slips.
    public const uint ForgeCreditsActivity = 0x7F8FCE26, MedalsActivity = 0x0A2ECD4E, RequisitionActivity = 0x7549A744;
    // What a pile pays: the item the profile holds (medals as MedalsMixId), the one the reply names (medals as the reward
    // item MedalRewardMixId, which the client turns into its medals) and the amount; null for another activity.
    (uint Held, uint Shown, long Amount)? PileOf(uint activity, long pile) => PileOf(activity, pile, PickupTable);

    static (uint Held, uint Shown, long Amount)? PileOf(uint activity, long pile, MissionPickupTable table) => activity switch
    {
        ForgeCreditsActivity => (PaidContentSet.ForgeCreditsWallet, PaidContentSet.ForgeCreditsWallet, Rewards.ForgeCredits(pile, table)),
        MedalsActivity => (MedalsMixId, MedalRewardMixId, Rewards.MedalPickup(pile, table)),
        RequisitionActivity => (RequisitionMixId, RequisitionMixId, Rewards.RequisitionPickup(pile, table)),
        _ => null
    };

    // For the pickups log: which machine's amount paid a pile, which a player compares with what the game shows.
    void NotePile(uint activity, long pile, long amount, string how) =>
        PickupSettings?.Note($"{(activity == ForgeCreditsActivity ? "Forge Credits" : activity == MedalsActivity ? "Medals" : "Requisition")} pile {pile}: this machine's amount {amount} paid ({how}).");

    // A pickup: every participant is paid, each by their own amounts. This profile is credited here, once per pile
    // (ProfileStore.ApplyPickup), and the other participants' backends through multiplayer (PickupRelay). The reply names
    // what each game adds and shows: this one applies its own entry and forwards each other player's to that player's game,
    // so an entry takes the amounts that player's HellForge told the lobby (PickupRelay.AmountsOf), and this player's
    // amounts for one that told none (an older HellForge, or a pile in the first seconds after a join).
    JsonObject Activity(JsonElement body)
    {
        var rewards = new JsonArray();
        if (body.ValueKind != JsonValueKind.Object || !TryInt(body, "activityId32", out var activity) || !TryInt(body, "objectId", out var pile))
            return new JsonObject { ["rewards"] = rewards };
        var mission = body.TryGetProperty("missionId", out var m) && m.ValueKind == JsonValueKind.String ? m.GetString()! : "";
        if (PileOf((uint)activity, pile) is not { } paid || !profile.ApplyPickup(mission, pile, paid.Held, paid.Amount))
            return new JsonObject { ["rewards"] = rewards };
        var accounts = Participants(body);
        NotePile((uint)activity, pile, paid.Amount, $"this game picked it up; the reply names it for {accounts.Count}");
        foreach (var account in accounts)
        {
            var theirs = account != LocalAccount && pickups?.AmountsOf?.Invoke(account) is { } table ? PileOf((uint)activity, pile, table)!.Value.Amount : paid.Amount;
            rewards.Add((JsonNode)new JsonObject
            {
                ["platformAccountId"] = account.ToString(System.Globalization.CultureInfo.InvariantCulture),
                ["rewards"] = new JsonArray((JsonNode)new JsonObject { ["mixId"] = paid.Shown, ["amount"] = theirs })
            });
        }
        pickups?.OnPaid(new PickupRelay.Pickup(mission, pile, (uint)activity, accounts));
        return new JsonObject { ["rewards"] = rewards };
    }

    // The request's participants: account ids as numbers or decimal strings, each once, 16 at most.
    static List<ulong> Participants(JsonElement body)
    {
        var accounts = new List<ulong>();
        if (!body.TryGetProperty("participants", out var participants) || participants.ValueKind != JsonValueKind.Array) return accounts;
        foreach (var participant in participants.EnumerateArray().Take(16))
            if (participant.ValueKind is JsonValueKind.Number or JsonValueKind.String &&
                ulong.TryParse(participant.ValueKind == JsonValueKind.String ? participant.GetString() : participant.GetRawText(),
                    System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out var account) && !accounts.Contains(account))
                accounts.Add(account);
        return accounts;
    }

    // A pile a friend's backend paid: this profile gets the amount worked out here from the pile and this player's amounts, once.
    bool Credit(PickupRelay.Pickup pickup)
    {
        if (PileOf(pickup.Activity, pickup.Pile) is not { } paid || !profile.ApplyPickup(pickup.Mission, pickup.Pile, paid.Held, paid.Amount)) return false;
        NotePile(pickup.Activity, pickup.Pile, paid.Amount, "another player's game picked it up");
        return true;
    }

    JsonObject Create(JsonElement body)
    {
        var operations = new JsonArray();
        var levels = new Dictionary<long, int>();
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("operations", out var list) || list.ValueKind != JsonValueKind.Array)
            return new JsonObject { ["operations"] = operations };
        foreach (var operation in list.EnumerateArray())
        {
            if (!TryInt(operation, "id", out var id)) continue;
            var level = TryInt(operation, "difficulty", out var difficulty) ? (int)difficulty : 1;
            levels[id] = difficulty is >= 1 and <= 11 ? level : 0;
            // The planet card's reward: the medals the operation's missions pay when all are won (parser 0x10558f0).
            var missions = operation.TryGetProperty("missions", out var listed) && listed.ValueKind == JsonValueKind.Array ? listed.GetArrayLength() : 0;
            var medals = MissionEconomy.Forecast(level, missions, Rules);
            operations.Add((JsonNode)new JsonObject
            {
                ["id"] = id,
                ["rewards"] = new JsonArray((JsonNode)new JsonObject { ["type"] = 1, ["id32"] = MedalRewardMixId, ["amount"] = medals, ["isFullReward"] = true }),
                ["backupRewards"] = new JsonArray()
            });
        }
        if (levels.Count > 0) profile.UpdateOperationLevels(levels);
        return new JsonObject { ["operations"] = operations };
    }

    static readonly uint[] EffectIds = [0U,1029670384U,2459419623U,2389643433U,4122185694U,33707031U,1237009911U,1155577500U,851354768U,1714937842U,1551907567U,2736093795U];
    // The effect the results screen shows as the difficulty's multiplier, or 0 when nothing was multiplied.
    internal static uint Effect(int difficulty, MissionEconomy.Payout pay) =>
        pay.HasPrices && pay.Factor != 1m && difficulty > 0 && difficulty < EffectIds.Length ? EffectIds[difficulty] : 0;

    internal static string EconomyEntries(EconomyRules rules)
    {
        var list = new JsonArray();
        foreach (var (id, xp, req, medals, step) in MissionEconomy.Entries(rules))
        {
            var item = new JsonObject { ["mixId"]=step ? MedalsMixId : RequisitionMixId, ["amount"]=step ? medals : req };
            list.Add((JsonNode)new JsonObject { ["id32"]=id, ["amount"]=id switch {1449100876L=>2,3973473708L=>1000,_=>0},
                ["influence"]=xp, ["itemRewards"]=new JsonArray(item) });
        }
        return new JsonObject { ["badges"]=list }.ToJsonString();
    }

    internal static (long? XP, long? R, long? Medals)? PriceRows(string? rows, int difficulty) =>
        MissionEconomy.PriceRows(rows, difficulty);

    string? ReadRows(JsonElement body)
    {
        if (!Guid.TryParse(FindString(body,"missionId"),out var id) || id == Guid.Empty ||
            !body.TryGetProperty("participants",out var ps) || ps.ValueKind != JsonValueKind.Array || ps.GetArrayLength() is < 1 or > 4 ||
            !body.TryGetProperty("badges",out var rows) || rows.ValueKind != JsonValueKind.Array || rows.GetArrayLength()>64) return null;
        var clean = new JsonArray();
        foreach (var row in rows.EnumerateArray())
        {
            if (row.ValueKind != JsonValueKind.Object || !TryInt(row,"id32",out var key) ||
                !row.TryGetProperty("amount",out var a) || a.ValueKind != JsonValueKind.Number || !a.TryGetDecimal(out var v)) continue;
            // Extraction flag, deaths, and samples are counters only.
            if (key is 1624799956L or 4184186012L or 2365423054L ) continue;
            if (key != MissionEconomy.CivilianKilled && !Rules.Rows.ContainsKey(key))
            {
                continue;
            }
            clean.Add((JsonNode)new JsonObject { ["id32"]=key, ["amount"]=v });
        }
        return clean.ToJsonString();
    }

    static Dictionary<uint, long> CombineGrants(Dictionary<uint, long> looted, Dictionary<uint, long> heavy,
        long requisition, long medals)
    {
        var grants = new Dictionary<uint, long>();
        foreach (var source in new[] { looted, heavy })
            foreach (var (mix, amount) in source) grants[mix] = grants.GetValueOrDefault(mix) + amount;
        if (requisition > 0) grants[RequisitionMixId] = grants.GetValueOrDefault(RequisitionMixId) + requisition;
        if (medals > 0) grants[MedalsMixId] = grants.GetValueOrDefault(MedalsMixId) + medals;
        return grants;
    }

    void NoteUnidentified(bool identified, int difficulty, bool success)
    {
        if (!identified) log?.Invoke($"D{difficulty} {(success ? "won" : "lost")}: nothing paid, as the game's report has no usable mission id.");
    }

    JsonObject End(JsonElement body)
    {
        var success = FindBool(body, "missionSuccess") ?? FindBool(body, "succeeded") ?? false;
        var difficulty = (int)(FindInt(body, "difficultyType") ??
            (FindInt(body, "operationId") is { } op ? profile.OperationLevel(op) : null) ?? 1);
        var objectives = CountSucceededObjectives(body);
        var rows = ReadRows(body);
        if (MissionRows.Parse(rows, difficulty, success) == null) rows = null;
        var facts = new MissionEconomy.Facts(rows, difficulty, success, objectives);
        var economy = MissionEconomy.Calculate(facts, Rules);
        var experience = economy.XP;
        var looted = SumItems(body, "lootedItems");
        var (heavy, heavyRewards) = CarriedOut(body);
        var requisition = economy.Requisition;
        var medals = economy.Medals;
        var grants = CombineGrants(looted, heavy, requisition, medals);
        static JsonArray Items(Dictionary<uint, long> items) =>
            new(items.Select(item => (JsonNode?)new JsonObject { ["mixId"] = item.Key, ["amount"] = item.Value }).ToArray());
        var rewards = new JsonArray();
        if (requisition > 0) rewards.Add((JsonNode)new JsonObject { ["mixId"] = RequisitionMixId, ["amount"] = requisition });
        if (medals > 0) rewards.Add((JsonNode)new JsonObject { ["mixId"] = MedalsMixId, ["amount"] = medals });
        // A retried end (its reply was lost) is answered with nothing earned: the first one paid.
        var missionId = body.ValueKind == JsonValueKind.Object && body.TryGetProperty("missionId", out var field) &&
            field.ValueKind == JsonValueKind.String ? field.GetString() : null;
        // Only Start's canonical spelling is also a relay receipt key.
        var identified = Guid.TryParseExact(missionId, "D", out var key) && key != Guid.Empty && key.ToString("D") == missionId;
        var player = LocalParticipant(body);
        var tracks = ResolveTracks(ReportedPackages(player));
        var updates = new JsonArray();
        var deliveries = !identified ? Array.Empty<MissionRewardOutbox.Delivery>() : settlements?.Prepare(body, LocalAccount.GetValueOrDefault(), missionId,
            facts, grants) ?? [];
        var paid = identified && profile.ApplyMissionRewards(experience, grants, missionId, (progression, inventory) =>
        {
            MissionRewardOutbox.Enqueue(progression, deliveries);
            // A direct co-op report can arrive before a delayed relay, even on a peer without outgoing deliveries.
            if (settlements != null && deliveries.Length == 0 && !string.IsNullOrEmpty(missionId) &&
                body.ValueKind == JsonValueKind.Object && body.TryGetProperty("participants", out var peers) &&
                peers.ValueKind == JsonValueKind.Array && peers.GetArrayLength() > 1)
                MissionRewardOutbox.Record(progression, missionId);
            if (missionId != null && MissionRewardOutbox.Recorded(progression, missionId))
                DeferredMastery.Remember(progression, missionId, ReportedPackages(player).Distinct().Take(MaxPackageUpdates).ToArray(), tracks, experience);
            foreach (var track in tracks)
            {
                var earned = WeaponMastery.Earn(track, progression, inventory, experience, id => profile.Grantable(id, inventory));
                var update = new JsonObject { ["id32"] = earned.Package, ["level"] = earned.Level, ["progress"] = earned.Progress };
                if (player is { } participant && participant.TryGetProperty("platformAccountId", out var account) && account.ValueKind == JsonValueKind.String)
                    update["platformAccountId"] = account.GetString();
                updates.Add((JsonNode)update);
            }
        });
        if (paid) Note("", difficulty, success, economy);
        NoteUnidentified(identified, difficulty, success);
        if (paid && deliveries.Length > 0) AppendGuestUpdates(deliveries, updates);
        if (!paid)
        {
            experience = 0;
            looted.Clear();
            heavyRewards.Clear();
            rewards.Clear();
        }
        return new JsonObject
        {
            ["operationId"] = FindInt(body, "operationId") ?? 0, ["missionIndex"] = FindInt(body, "missionIndex") ?? 0,
            ["missionId"] = missionId ?? "", ["experience"] = experience, ["multipliers"] = paid && Effect(difficulty, economy) is > 0 and var effect ? new JsonArray(new JsonObject { ["id32"]=effect, ["factor"]=economy.Factor, ["influenceFactor"]=economy.Factor }) : new JsonArray(),
            ["badges"] = new JsonArray(), ["campaignWon"] = false, ["impact"] = 0, ["othersImpactPlanet"] = 0,
            ["othersImpactCommunityTarget"] = 0, ["othersImpactPlanetEvent"] = 0, ["progressionPackageUpdates"] = updates,
            ["lootedItemRewards"] = Items(looted), ["lootedHeavyItemRewards"] = heavyRewards,
            ["rewards"] = rewards,
            ["repeatingPlayer"] = false
        };
    }

    void AppendGuestUpdates(MissionRewardOutbox.Delivery[] deliveries, JsonArray updates)
    {
        if (settlements?.Paid?.Invoke(deliveries) is { } guests)
        {
            foreach (var (account, weapon) in guests.Take(MaxPackageUpdates - updates.Count))
                updates.Add((JsonNode)new JsonObject
                {
                    ["platformAccountId"] = account.ToString(System.Globalization.CultureInfo.InvariantCulture),
                    ["id32"] = weapon.Package, ["level"] = weapon.Level, ["progress"] = weapon.Progress
                });
        }
    }

    // Direct reports use the local participant. Relayed results already carry only the recipient's packages.
    JsonElement? LocalParticipant(JsonElement body)
    {
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("participants", out var participants) || participants.ValueKind != JsonValueKind.Array) return null;
        JsonElement? first = null;
        foreach (var participant in participants.EnumerateArray().Where(p => p.ValueKind == JsonValueKind.Object))
        {
            first ??= participant;
            if (LocalAccount is { } account && participant.TryGetProperty("platformAccountId", out var id) && id.ValueKind == JsonValueKind.String &&
                id.GetString() == account.ToString(System.Globalization.CultureInfo.InvariantCulture)) return participant;
        }
        return LocalAccount != null && participants.GetArrayLength() > 1 ? null : first;
    }

    // The packages reported for a player, each once, that can earn: a weapon's, or a mod weapon's the player may have. The
    // client's list holds 15, and it names one today.
    internal static IEnumerable<uint> ReportedPackages(JsonElement? participant)
    {
        if (participant is not { } player || !player.TryGetProperty("progressedPackages", out var packages) || packages.ValueKind != JsonValueKind.Array) yield break;
        foreach (var package in packages.EnumerateArray())
            if (TryInt(package, "id32", out var id) && id is > 0 and <= uint.MaxValue) yield return (uint)id;
    }

    List<MasteryTrack> ResolveTracks(IEnumerable<uint> packages)
    {
        var tracks = new List<MasteryTrack>();
        foreach (var id in packages)
        {
            if (tracks.Count == MaxPackageUpdates) break;
            if (tracks.Any(t => t.Package == id)) continue;
            if (WeaponMastery.Vanilla(id) is { } vanilla && WeaponMastery.IsWeapon(vanilla)) tracks.Add(vanilla);
            else if (Registered?.Track(id) is { } copy && !Registered.IsLeftOut(copy.Item!)) tracks.Add(copy);
        }
        return tracks;
    }

    internal const int MaxPackageUpdates = 15;

    public static class Rewards
    {
        public static long Experience(int difficulty, bool success, int objectives) =>
            MissionEconomy.Experience(difficulty, success, objectives);

        // A pile's amount: the live game's are the server's (the client sends none), so HellForge's own. Which of its kind's
        // amounts a pile pays is fixed by its id (objectId), the same wherever it is asked; Forge Credits are mostly the first
        // of four, medals and requisition slips the first of three (MissionPickupTable has the odds and the amounts).
        public static long ForgeCredits(long pile, MissionPickupTable? table = null) => Pays(PickupKind.ForgeCredits, pile, table);
        public static long MedalPickup(long pile, MissionPickupTable? table = null) => Pays(PickupKind.Medals, pile, table);
        public static long RequisitionPickup(long pile, MissionPickupTable? table = null) => Pays(PickupKind.Requisition, pile, table);
        static long Pays(PickupKind kind, long pile, MissionPickupTable? table) => (table ?? new MissionPickupTable()).Pays(kind, Bucket(pile));
        static uint Bucket(long pile) => (uint)(unchecked((ulong)pile * 0x9E3779B97F4A7C15UL) >> 32) % 100;

        // Level 11 is a mod's (native/mod-loader/difficulty.c, HfDifficulty).
        public static long Requisition(int difficulty) => MissionEconomy.Requisition(difficulty);

        // A won mission's medals.
        public static long Medals(int difficulty) => MissionEconomy.Medals(difficulty);
    }

    static int CountSucceededObjectives(JsonElement body)
    {
        var count = 0;
        foreach (var objectives in FindAll(body, "objectives"))
            if (objectives.ValueKind == JsonValueKind.Array)
                foreach (var objective in objectives.EnumerateArray())
                    if (objective.ValueKind == JsonValueKind.Object && objective.TryGetProperty("succeeded", out var s) && s.ValueKind == JsonValueKind.True) count++;
        return count;
    }

    // What a report's loot may hold: the three sample kinds, requisition and medals. Super Credits found on a map are a
    // premium currency, and Forge Credits come from their piles (Activity), so neither is loot.
    static readonly uint[] SampleMixIds = [0xEDF6EAF5, 0xB1ED1C41, 0xDAC0E9DB];
    static readonly HashSet<uint> Looted = [.. SampleMixIds, RequisitionMixId, MedalsMixId];

    // The High-Value Pickups, which a player carries and extracts with, by the id32 the report's heavyLootedItems has: a plain
    // number for each one carried out, picked by the enemy (0x11e9e90). A third id, 0xE8A4600A, has no item in this
    // build, so nothing is paid for it (0x11f3210).
    static readonly Dictionary<uint, string> HighValueItems = new() { [0xFF13E111] = "Mutated Egg", [0x90BFB6A6] = "Confidential Data" };

    // What they are worth, by this player's amounts, and the reply's list of it: {id32, rewards: [{mixId, amount}]} (parser
    // 0x105f270; any other shape makes the client refuse the whole reply). The client adds and shows them for the whole squad.
    (Dictionary<uint, long> Items, JsonArray Rewards) CarriedOut(JsonElement body)
    {
        var (items, rewards) = (new Dictionary<uint, long>(), new JsonArray());
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("heavyLootedItems", out var list) || list.ValueKind != JsonValueKind.Array) return (items, rewards);
        // Keep the numeric ids a uint can hold (a signed int32 may stand for a high id); a zero slot or a value past the
        // range is dropped, not truncated onto a real id. The first four of what remains, as the client sends up to four.
        var carried = list.EnumerateArray()
            .Where(i => i.ValueKind == JsonValueKind.Number && i.TryGetInt64(out var id) && id != 0 && id >= int.MinValue && id <= uint.MaxValue)
            .Take(4).Select(i => unchecked((uint)i.GetInt64()));
        foreach (var item in carried.GroupBy(id => id))
        {
            if (!HighValueItems.TryGetValue(item.Key, out var name))
            {
                PickupSettings?.Note($"An item carried out of the mission, 0x{item.Key:X8}, is not one HellForge knows: nothing paid for it.");
                continue;
            }
            var (table, worth) = (PickupTable, new JsonArray());
            foreach (var kind in Enum.GetValues<SampleKind>())
            {
                if (table.Samples(kind) * item.LongCount() is not (> 0 and var amount)) continue;
                items[SampleMixIds[(int)kind]] = items.GetValueOrDefault(SampleMixIds[(int)kind]) + amount;
                worth.Add((JsonNode)new JsonObject { ["mixId"] = SampleMixIds[(int)kind], ["amount"] = amount });
            }
            PickupSettings?.Note($"{name}, {item.Count()} carried out: {table.Samples(SampleKind.Common)} common, {table.Samples(SampleKind.Rare)} rare and {table.Samples(SampleKind.Super)} super samples each, for everyone.");
            if (worth.Count > 0) rewards.Add((JsonNode)new JsonObject { ["id32"] = item.Key, ["rewards"] = worth });
        }
        return (items, rewards);
    }

    static Dictionary<uint, long> SumItems(JsonElement body, string key)
    {
        var items = new Dictionary<uint, long>();
        foreach (var list in FindAll(body, key))
            if (list.ValueKind == JsonValueKind.Array)
                foreach (var item in list.EnumerateArray())
                    // Only what a mission yields (Looted): the report is the client's, so an item it names is not granted for that.
                    if (TryInt(item, "mixId", out var mix) && TryInt(item, "amount", out var amount) && mix > 0 && amount > 0 && mix <= uint.MaxValue &&
                        Looted.Contains((uint)mix))
                        items[(uint)mix] = items.GetValueOrDefault((uint)mix) + Math.Min(amount, 10_000);
        return items;
    }

    // The client's report nests per-player data; search the whole document for a key.
    static IEnumerable<JsonElement> FindAll(JsonElement node, string key)
    {
        if (node.ValueKind == JsonValueKind.Object)
            foreach (var property in node.EnumerateObject())
                foreach (var found in FindIn(property, key)) yield return found;
        else if (node.ValueKind == JsonValueKind.Array)
            foreach (var element in node.EnumerateArray())
                foreach (var nested in FindAll(element, key)) yield return nested;
    }

    // A property's value when it is the key, then the key's values inside it.
    static IEnumerable<JsonElement> FindIn(JsonProperty property, string key)
    {
        if (property.NameEquals(key)) yield return property.Value;
        foreach (var nested in FindAll(property.Value, key)) yield return nested;
    }

    static long? FindInt(JsonElement body, string key)
    {
        foreach (var value in FindAll(body, key))
            if (value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out var number)) return number;
        return null;
    }

    static bool? FindBool(JsonElement body, string key)
    {
        foreach (var value in FindAll(body, key))
            if (value.ValueKind is JsonValueKind.True or JsonValueKind.False) return value.ValueKind == JsonValueKind.True;
        return null;
    }

    static string? FindString(JsonElement body, string key)
    {
        foreach (var value in FindAll(body, key))
            if (value.ValueKind == JsonValueKind.String) return value.GetString();
        return null;
    }

    static bool TryInt(JsonElement node, string key, out long value)
    {
        value = 0;
        return node.ValueKind == JsonValueKind.Object && node.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.Number && v.TryGetInt64(out value);
    }
}
