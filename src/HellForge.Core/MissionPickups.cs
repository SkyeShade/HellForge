using System.Text.Json.Nodes;

namespace HellForge.Core;

// The piles a mission leaves on the map.
public enum PickupKind { ForgeCredits, Medals, Requisition }

public enum SampleKind { Common, Rare, Super }

// What a pile pays. A pile takes one of its kind's amounts by its own id, at fixed odds, so the amounts can be changed
// (MissionPickupSettings, ModRewards) and how often each comes cannot. And the samples that a High-Value Pickup is worth:
// a Mutated Egg or Confidential Data, which a player carries out of a mission (MissionService.HighValueItems).
public sealed class MissionPickupTable
{
    const string FileName = MissionPickupSettings.FileName;
    // Per pile. A profile holds 250 medals and 50,000 requisition; Forge Credits have no cap, so a typing slip gets one.
    public const int MaxForgeCredits = 10_000, MaxMedals = 250, MaxRequisition = 50_000;

    static readonly int[][] Defaults = [[10, 20, 50, 100], [1, 2, 5], [50, 100, 200]];
    // Accelerated Pickups.
    static readonly int[][] Faster = [[25, 50, 100, 200], [2, 5, 10], [100, 250, 500]];
    // Percent of piles for each amount, in the order of Defaults.
    static readonly int[][] Odds = [[75, 17, 6, 2], [75, 20, 5], [75, 20, 5]];
    static readonly int[] Maxima = [MaxForgeCredits, MaxMedals, MaxRequisition];
    static readonly string[] Keys = ["forgeCredits", "medals", "requisition"];
    public const string HighValue = "highValue";
    // The live game's, and what a profile holds of each.
    static readonly int[] SampleDefaults = [0, 4, 2], SampleMaxima = [500, 250, 100];
    // Accelerated Pickups.
    static readonly int[] FasterSamples = [8, 6, 4];
    static readonly string[] SampleKeys = ["common", "rare", "super"];

    readonly int?[][] changes = [new int?[4], new int?[3], new int?[3]];
    readonly int?[] samples = new int?[3];

    // The kind's name in a file.
    public static string Key(PickupKind kind) => Keys[(int)kind];
    public static int Tiers(PickupKind kind) => Defaults[(int)kind].Length;
    public static int Max(PickupKind kind) => Maxima[(int)kind];
    public static int Default(PickupKind kind, int tier) => Defaults[(int)kind][tier];
    public static int Chance(PickupKind kind, int tier) => Odds[(int)kind][tier];
    public static string SampleKey(SampleKind kind) => SampleKeys[(int)kind];
    public static int MaxSamples(SampleKind kind) => SampleMaxima[(int)kind];

    // The amount a pile whose bucket (0 to 99, from its id) is given takes: the first amounts are the common ones.
    public static int TierOf(PickupKind kind, uint bucket)
    {
        var odds = Odds[(int)kind];
        var sum = 0;
        for (var tier = 0; tier < odds.Length; tier++)
            if (bucket < (sum += odds[tier])) return tier;
        return odds.Length - 1;
    }

    public int Amount(PickupKind kind, int tier) => changes[(int)kind][tier] ?? Defaults[(int)kind][tier];

    public int Pays(PickupKind kind, uint bucket) => Amount(kind, TierOf(kind, bucket));

    // The samples of one kind that everyone in the squad gets for one High-Value Pickup.
    public int Samples(SampleKind kind) => samples[(int)kind] ?? SampleDefaults[(int)kind];

    // An amount equal to the default, or null, is dropped, so the file holds only changes.
    public void Set(PickupKind kind, int tier, int? value)
    {
        if (tier < 0 || tier >= Tiers(kind)) throw new ArgumentOutOfRangeException(nameof(tier));
        changes[(int)kind][tier] = Change(value, Defaults[(int)kind][tier], Maxima[(int)kind]);
    }

    public void SetSamples(SampleKind kind, int? value) => samples[(int)kind] = Change(value, SampleDefaults[(int)kind], SampleMaxima[(int)kind]);

    static int? Change(int? value, int standard, int max) => value is { } v && Math.Clamp(v, 0, max) is var amount && amount != standard ? amount : null;

    // The ten amounts of the piles in the file's order, as a co-op friend's HellForge is told them (Multiplayer.PickupShare), and a table
    // of a friend's, each clamped as a typed one is; null for any other number of them.
    public static int AmountCount { get; } = Defaults.Sum(row => row.Length);

    public IReadOnlyList<int> Amounts() =>
        [.. Enum.GetValues<PickupKind>().SelectMany(kind => Enumerable.Range(0, Tiers(kind)).Select(tier => Amount(kind, tier)))];

    public static MissionPickupTable? FromAmounts(IReadOnlyList<int> amounts)
    {
        if (amounts.Count != AmountCount) return null;
        var table = new MissionPickupTable();
        var next = 0;
        foreach (var kind in Enum.GetValues<PickupKind>())
            for (var tier = 0; tier < Tiers(kind); tier++) table.Set(kind, tier, amounts[next++]);
        return table;
    }

    public bool IsDefault => changes.Append(samples).All(row => row.All(change => change == null));

    // Accelerated Pickups: the amounts raised, the odds as they are.
    public static MissionPickupTable AcceleratedPickups()
    {
        var table = new MissionPickupTable();
        for (var kind = 0; kind < Faster.Length; kind++)
            for (var tier = 0; tier < Faster[kind].Length; tier++) table.Set((PickupKind)kind, tier, Faster[kind][tier]);
        for (var kind = 0; kind < FasterSamples.Length; kind++) table.SetSamples((SampleKind)kind, FasterSamples[kind]);
        return table;
    }

    // The amounts in the player's file (MissionPickupSettings). A bad value is reported and left at its default.
    internal static MissionPickupTable Read(JsonObject top, Action<string>? problem)
    {
        var table = new MissionPickupTable();
        foreach (var (section, node) in top)
        {
            if (section == SettingsFile.CustomKey) continue;
            var kind = Array.IndexOf(Keys, section);
            if (kind >= 0 && node is JsonObject amounts) ReadAmounts((PickupKind)kind, amounts, table, problem);
            else if (section == HighValue && node is JsonObject worth) ReadSamples(worth, table, problem);
            else problem?.Invoke($"{FileName}: \"{section}\" is not forgeCredits, medals, requisition or highValue with amounts; skipped.");
        }
        return table;
    }

    static void ReadAmounts(PickupKind kind, JsonObject amounts, MissionPickupTable table, Action<string>? problem)
    {
        var (section, max) = (Keys[(int)kind], Maxima[(int)kind]);
        foreach (var (key, value) in amounts)
        {
            if (!int.TryParse(key, out var number) || number < 1 || number > Tiers(kind))
            {
                problem?.Invoke($"{FileName}: {section} \"{key}\" is not an amount from 1 to {Tiers(kind)}; skipped.");
                continue;
            }
            if (ReadAmount($"{section} {key}", value, max, problem) is { } amount) table.Set(kind, number - 1, amount);
        }
    }

    static void ReadSamples(JsonObject worth, MissionPickupTable table, Action<string>? problem)
    {
        foreach (var (key, value) in worth)
        {
            var kind = Array.IndexOf(SampleKeys, key);
            if (kind < 0) problem?.Invoke($"{FileName}: {HighValue} \"{key}\" is not common, rare or super; skipped.");
            else if (ReadAmount($"{HighValue} {key}", value, SampleMaxima[kind], problem) is { } amount) table.SetSamples((SampleKind)kind, amount);
        }
    }

    static int? ReadAmount(string name, JsonNode? value, int max, Action<string>? problem)
    {
        if (value is not JsonValue plain || !plain.TryGetValue<long>(out var amount) || amount < 0)
        {
            problem?.Invoke($"{FileName}: {name} is not a whole number from 0; the default is used.");
            return null;
        }
        if (amount > max) problem?.Invoke($"{FileName}: {name} {amount} is over {max}; {max} is used.");
        return (int)Math.Min(amount, max);
    }

    // Adds the changed amounts: a pile's numbered from 1 in the order of the boxes, the commonest first, and samples by name.
    internal void Write(JsonObject top)
    {
        for (var kind = 0; kind < changes.Length; kind++)
        {
            var amounts = new JsonObject();
            for (var tier = 0; tier < changes[kind].Length; tier++)
                if (changes[kind][tier] is { } amount) amounts[(tier + 1).ToString(System.Globalization.CultureInfo.InvariantCulture)] = amount;
            if (amounts.Count > 0) top[Keys[kind]] = amounts;
        }
        var worth = new JsonObject();
        for (var kind = 0; kind < samples.Length; kind++)
            if (samples[kind] is { } amount) worth[SampleKeys[kind]] = amount;
        if (worth.Count > 0) top[HighValue] = worth;
    }
}
