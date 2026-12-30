using System.Globalization;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// What a finished mission pays: the live game's sum. The mission report counts what the squad did (the backend's EconomyRules
// has the ids); each kind has a price in XP and requisition, and the difficulty multiplies the total. Medals are not multiplied.
// The prices of time, extraction and outposts are the client's own (its results screen, game.dll 0x19c6a40 to 0x19c7a80,
// which takes a price it is sent before its own).
// The objectives' prices, the multipliers, the medals and the penalty are the live game's as players recorded them: its
// server has them.
public enum RewardKind { MainObjective, SideObjective, HiveLord, SearchAndDestroy, Eradicate, RepelInvasion, Rescue, TimeLeft, DiverExtracted, SmallOutpost, MediumOutpost, LargeOutpost, MegaOutpost }

public sealed record RewardPrice(int Experience, int Requisition);

public sealed class RewardTable
{
    const int First = MissionRewardSettings.FirstDifficulty, Last = MissionRewardSettings.LastDifficulty;
    public const int MaxPrice = 100_000;
    public const decimal MaxMultiplier = 100;
    // Taken off the requisition for each civilian or SEAF soldier the squad's Helldivers killed, before the multiplier.
    public const int DefaultKillPenalty = 25, MaxKillPenalty = 999;
    // The share of its XP and requisition that a lost mission pays: the live game pays for what the squad did.
    public const int DefaultLostPercent = 100, MaxLostPercent = 100;

    static readonly Dictionary<RewardKind, (string Name, RewardPrice Price)> Prices = new()
    {
        [RewardKind.MainObjective] = ("mainObjective", new(100, 500)),
        [RewardKind.SideObjective] = ("sideObjective", new(50, 200)),
        [RewardKind.HiveLord] = ("hiveLord", new(222, 0)),
        // The missions whose main objective pays for each difficulty level.
        [RewardKind.SearchAndDestroy] = ("searchAndDestroy", new(25, 125)),
        [RewardKind.Eradicate] = ("eradicate", new(20, 100)),
        [RewardKind.RepelInvasion] = ("repelInvasion", new(25, 125)),
        [RewardKind.Rescue] = ("rescue", new(25, 125)),
        // Per whole percent of the mission's clock left; paid when the mission is won and someone extracts.
        [RewardKind.TimeLeft] = ("timeLeft", new(1, 4)),
        [RewardKind.DiverExtracted] = ("diverExtracted", new(20, 50)),
        [RewardKind.SmallOutpost] = ("smallOutpost", new(5, 50)),
        [RewardKind.MediumOutpost] = ("mediumOutpost", new(10, 100)),
        [RewardKind.LargeOutpost] = ("largeOutpost", new(20, 150)),
        [RewardKind.MegaOutpost] = ("megaOutpost", new(40, 200))
    };

    // Index 0 is D1. Difficulty 11 is a mod's, so its values are HellForge's own: its missions are longer than D10's.
    static readonly decimal[] DefaultMultipliers = [1, 1, 1.25m, 1.5m, 1.75m, 2, 2.5m, 3, 3.5m, 4, 6];
    // The medals of an operation's first, second and third won mission; an operation has as many missions as are listed.
    static readonly int[][] DefaultMedals = [[1], [2], [2, 4], [3, 5], [4, 6, 8], [5, 7, 9], [6, 8, 10], [7, 10, 12], [8, 11, 14], [9, 12, 15], [14, 17, 20]];

    // Accelerated: from D2 on higher multipliers, and about twice the medals or more. Light, medium and heavy outposts are worth
    // more XP and each Helldiver extracted less, so a small squad that clears the map earns nearly what a full one does. A kill
    // costs less, as the multipliers are higher.
    const int AcceleratedKillPenalty = 10;
    static readonly (RewardKind Kind, int Experience)[] AcceleratedPrices =
        [(RewardKind.DiverExtracted, 10), (RewardKind.SmallOutpost, 10), (RewardKind.MediumOutpost, 20), (RewardKind.LargeOutpost, 30)];
    static readonly decimal[] AcceleratedMultipliers = [1, 1.5m, 2, 2.5m, 3, 3.5m, 4, 5, 6, 8, 10];
    static readonly int[][] AcceleratedMedals =
        [[2], [4], [6, 8], [8, 10], [10, 12, 14], [13, 15, 18], [16, 19, 22], [20, 24, 28], [25, 30, 35], [30, 35, 40], [40, 50, 60]];

    readonly Dictionary<RewardKind, RewardPrice> prices = [];
    readonly decimal?[] multipliers = new decimal?[Last];
    readonly int?[][] medals = [.. DefaultMedals.Select(row => new int?[row.Length])];
    int killPenalty = DefaultKillPenalty, lostPercent = DefaultLostPercent;

    public int KillPenalty { get => killPenalty; set => killPenalty = Math.Clamp(value, 0, MaxKillPenalty); }
    public int LostPercent { get => lostPercent; set => lostPercent = Math.Clamp(value, 0, MaxLostPercent); }

    public static RewardPrice DefaultPrice(RewardKind kind) => Prices[kind].Price;
    // Its name in a file's "prices".
    public static string PriceName(RewardKind kind) => Prices[kind].Name;
    public static decimal DefaultMultiplier(int difficulty) => DefaultMultipliers[Index(difficulty)];
    // How many missions of an operation have their own medals on a difficulty.
    public static int Missions(int difficulty) => DefaultMedals[Index(difficulty)].Length;
    public static int DefaultMedalsFor(int difficulty, int mission) => DefaultMedals[Index(difficulty)][Place(difficulty, mission)];

    public RewardPrice Price(RewardKind kind) => prices.GetValueOrDefault(kind) ?? DefaultPrice(kind);
    public decimal Multiplier(int difficulty) => multipliers[Index(difficulty)] ?? DefaultMultiplier(difficulty);
    // A mission past the last listed one pays as the last does.
    public int Medals(int difficulty, int mission) => medals[Index(difficulty)][Place(difficulty, mission)] ?? DefaultMedalsFor(difficulty, mission);
    public bool ChangesMedals(int difficulty) => medals[Index(difficulty)].Any(m => m != null);

    // A value equal to the default is dropped, so the file holds only changes; null goes back to the default.
    public void SetPrice(RewardKind kind, int? experience, int? requisition)
    {
        var normal = DefaultPrice(kind);
        var price = new RewardPrice(Math.Clamp(experience ?? normal.Experience, 0, MaxPrice), Math.Clamp(requisition ?? normal.Requisition, 0, MaxPrice));
        if (price == normal) prices.Remove(kind);
        else prices[kind] = price;
    }

    public void SetMultiplier(int difficulty, decimal? value)
    {
        var kept = value is { } v ? Math.Clamp(v, 0, MaxMultiplier) : (decimal?)null;
        multipliers[Index(difficulty)] = kept == DefaultMultiplier(difficulty) ? null : kept;
    }

    public void SetMedals(int difficulty, int mission, int? value)
    {
        var kept = value is { } v ? Math.Clamp(v, 0, MissionRewardSettings.MaxMedals) : (int?)null;
        medals[Index(difficulty)][Place(difficulty, mission)] = kept == DefaultMedalsFor(difficulty, mission) ? null : kept;
    }

    public static RewardTable Accelerated()
    {
        var table = new RewardTable { KillPenalty = AcceleratedKillPenalty };
        foreach (var (kind, experience) in AcceleratedPrices) table.SetPrice(kind, experience, null);
        for (var d = First; d <= Last; d++)
        {
            table.SetMultiplier(d, AcceleratedMultipliers[d - 1]);
            for (var mission = 1; mission <= Missions(d); mission++) table.SetMedals(d, mission, AcceleratedMedals[d - 1][mission - 1]);
        }
        return table;
    }

    static int Index(int difficulty) => Math.Clamp(difficulty, First, Last) - 1;
    static int Place(int difficulty, int mission) => Math.Clamp(mission, 1, Missions(difficulty)) - 1;

    public bool IsDefault => prices.Count == 0 && KillPenalty == DefaultKillPenalty && LostPercent == DefaultLostPercent &&
        multipliers.All(m => m == null) && medals.All(row => row.All(m => m == null));

    internal static RewardTable Read(JsonObject? top, RewardReader read)
    {
        var table = new RewardTable();
        if (top == null) return table;
        if (top["prices"] is JsonObject rows)
            foreach (var (name, node) in rows) table.ReadPrice(name, node as JsonObject, read);
        table.KillPenalty = read.Whole(top, "killPenalty", "the", MaxKillPenalty) ?? DefaultKillPenalty;
        table.LostPercent = read.Whole(top, "lostMissionPercent", "the", MaxLostPercent) ?? DefaultLostPercent;
        foreach (var (level, node) in read.Difficulties(top["multipliers"], "multipliers"))
            table.SetMultiplier(level, read.Number(node, $"D{level} multiplier", MaxMultiplier));
        foreach (var (level, node) in read.Difficulties(top["medals"], "medals")) table.ReadMedals(level, node as JsonArray, read);
        return table;
    }

    void ReadPrice(string name, JsonObject? row, RewardReader read)
    {
        var kind = Prices.Where(p => p.Value.Name == name).Select(p => (RewardKind?)p.Key).FirstOrDefault();
        if (kind is not { } known || row == null) read.Say($"prices: \"{name}\" is not a price this version has; skipped.");
        else SetPrice(known, read.Whole(row, "experience", name, MaxPrice), read.Whole(row, "requisition", name, MaxPrice));
    }

    void ReadMedals(int level, JsonArray? list, RewardReader read)
    {
        if (list == null) { read.Say($"D{level} medals is not a list of numbers; the defaults are used."); return; }
        for (var mission = 1; mission <= Math.Min(list.Count, Missions(level)); mission++)
            if (read.Number(list[mission - 1], $"D{level} mission {mission} medals", MissionRewardSettings.MaxMedals) is { } value) SetMedals(level, mission, (int)value);
    }

    // The changes, or null without any. A difficulty's medals are written as a whole list.
    internal JsonObject? ToJson()
    {
        if (IsDefault) return null;
        var top = new JsonObject();
        void Write(string name, JsonObject values) { if (values.Count > 0) top[name] = values; }
        static string Key(int index) => (index + First).ToString(CultureInfo.InvariantCulture);
        Write("prices", ChangedPrices());
        if (KillPenalty != DefaultKillPenalty) top["killPenalty"] = KillPenalty;
        if (LostPercent != DefaultLostPercent) top["lostMissionPercent"] = LostPercent;
        Write("multipliers", new JsonObject(multipliers.Select((factor, d) => (d, factor)).Where(m => m.factor != null)
            .Select(m => KeyValuePair.Create(Key(m.d), (JsonNode?)m.factor))));
        Write("medals", new JsonObject(medals.Select((row, d) => (d, row)).Where(m => m.row.Any(count => count != null))
            .Select(m => KeyValuePair.Create(Key(m.d), (JsonNode?)new JsonArray(m.row.Select((count, place) => (JsonNode?)(count ?? DefaultMedals[m.d][place])).ToArray())))));
        return top;
    }

    JsonObject ChangedPrices()
    {
        var rows = new JsonObject();
        foreach (var (kind, price) in prices.OrderBy(p => p.Key))
        {
            var normal = DefaultPrice(kind);
            var row = new JsonObject();
            if (price.Experience != normal.Experience) row["experience"] = price.Experience;
            if (price.Requisition != normal.Requisition) row["requisition"] = price.Requisition;
            rows[Prices[kind].Name] = row;
        }
        return rows;
    }
}
