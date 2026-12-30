using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// Mission rewards and pickup amounts a mod sets (docs/modding/rewards.md): hellforge-rewards.json beside its manifest, some
// of the values (RewardValues, PickupValues). They change the default values, which count unless the player chose their own
// (MissionRewardSettings.Custom, MissionPickupSettings.Custom, each for itself). mods-stage merges the loaded mods' files in load order, value by value, the later mod's
// winning, and writes the session's (--mod-rewards) for the backend.
public static class ModRewards
{
    public const string FileName = "hellforge-rewards.json";
    public const int Format = 1;
    static readonly string[] RootFields = ["format", "rewards", PickupValues.Group];
    static readonly JsonDocumentOptions Reading = new() { CommentHandling = JsonCommentHandling.Skip, AllowTrailingCommas = true };

    // A mod that sets rewards, and the values it sets.
    public sealed record Changes(string Id, string Mod, IReadOnlyDictionary<string, decimal> Values);

    // The session's: every value set with the last mod's number, and the names of the mods that set any, in load order.
    public sealed record Merged(IReadOnlyDictionary<string, decimal> Values, IReadOnlyList<string> Mods)
    {
        public static Merged None { get; } = new(new Dictionary<string, decimal>(), []);

        // The live game's rewards with the mods' changes.
        public RewardTable Table()
        {
            var table = new RewardTable();
            foreach (var (name, value) in Values)
                if (!PickupValues.Is(name)) RewardValues.All[name].Set(table, value);
            return table;
        }

        // The default pickup amounts with the mods' changes.
        public MissionPickupTable Pickups()
        {
            var table = new MissionPickupTable();
            foreach (var (name, value) in Values)
                if (PickupValues.All.TryGetValue(name, out var amount)) amount.Set(table, (int)value);
            return table;
        }

        public int Count(bool pickups) => Values.Keys.Count(name => PickupValues.Is(name) == pickups);
    }

    public static bool In(string folder) => File.Exists(Path.Combine(folder, FileName));

    // The files of the mods, in load order, and the problems: a file with a mistake is left out whole, and a value two mods
    // set differently is named.
    public static (List<Changes> Mods, List<string> Problems) Load(IEnumerable<ModManifest> mods)
    {
        List<Changes> found = [];
        List<string> problems = [];
        var claimed = new Dictionary<string, (string Mod, decimal Value)>(StringComparer.Ordinal);
        foreach (var mod in mods.Where(m => m.HasRewards))
        {
            if (Read(mod, problems) is not { } values) continue;
            found.Add(new(mod.Id, mod.Name, values));
            foreach (var (name, value) in values)
            {
                if (claimed.TryGetValue(name, out var earlier) && earlier.Value != value)
                    problems.Add($"{mod.Id}: rewards conflict on {name} with {earlier.Mod}; {mod.Id} applies later.");
                claimed[name] = (mod.Id, value);
            }
        }
        return (found, problems);
    }

    public static Merged Merge(IReadOnlyList<Changes> mods)
    {
        var values = new Dictionary<string, decimal>(StringComparer.Ordinal);
        foreach (var mod in mods)
            foreach (var (name, value) in mod.Values) values[name] = value;
        return new(values, [.. mods.Select(m => m.Mod)]);
    }

    static Dictionary<string, decimal>? Read(ModManifest mod, List<string> problems)
    {
        try
        {
            using var json = JsonDocument.Parse(File.ReadAllText(Path.Combine(mod.Folder, FileName)), Reading);
            return Parse(json.RootElement);
        }
        // a name with half a character in it (an unpaired surrogate) is an InvalidOperationException, as it is read
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException)
        {
            problems.Add($"{mod.Name}: {FileName} could not be read ({error.Message}); its rewards are not used.");
        }
        catch (InvalidDataException error) { problems.Add($"{mod.Name}: {FileName}: {error.Message}; its rewards are not used."); }
        return null;
    }

    // One file's values by name. A field it does not take, or a number out of range, is an InvalidDataException: a misspelt
    // name would otherwise do nothing, and nobody would know why.
    public static Dictionary<string, decimal> Parse(JsonElement root)
    {
        if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("format", out var format) || format.ValueKind != JsonValueKind.Number ||
            !format.TryGetInt32(out var version) || version != Format) throw new InvalidDataException($"it needs \"format\": {Format}");
        if (root.EnumerateObject().Select(f => f.Name).FirstOrDefault(name => !RootFields.Contains(name)) is { } unknown)
            throw new InvalidDataException($"it has no \"{unknown}\": it takes {string.Join(", ", RootFields)}");
        var values = new Dictionary<string, decimal>(StringComparer.Ordinal);
        bool hasRewards = root.TryGetProperty("rewards", out var rewards), hasPickups = root.TryGetProperty(PickupValues.Group, out var pickups);
        if (!hasRewards && !hasPickups) throw new InvalidDataException("it has no \"rewards\" or \"pickups\" object");
        if (hasRewards) Add(rewards, "", values);
        if (hasPickups) AddPickups(pickups, values);
        return values.Count > 0 ? values : throw new InvalidDataException("it sets no reward or pickup");
    }

    static void AddPickups(JsonElement pickups, Dictionary<string, decimal> values)
    {
        foreach (var (kind, amounts) in Fields(pickups, PickupValues.Group, PickupValues.Under(PickupValues.Group)))
        {
            var path = PickupValues.Group + "." + kind;
            foreach (var (name, amount) in Fields(amounts, path, PickupValues.Under(path)))
            {
                var value = PickupValues.All[path + "." + name];
                AddNumber(amount, value.Name, value.Refuse, values);
            }
        }
    }

    // An object's fields, each one of the names it takes.
    static IEnumerable<(string Name, JsonElement Value)> Fields(JsonElement node, string what, IReadOnlyList<string> takes)
    {
        if (node.ValueKind != JsonValueKind.Object) throw new InvalidDataException($"\"{what}\" is an object with any of {string.Join(", ", takes)}");
        foreach (var field in node.EnumerateObject())
            yield return takes.Contains(field.Name) ? (field.Name, field.Value) : throw new InvalidDataException($"\"{what}\" has no \"{field.Name}\": it takes {string.Join(", ", takes)}");
    }

    static void Add(JsonElement node, string path, Dictionary<string, decimal> values)
    {
        var under = RewardValues.Under(path);
        if (under.Count == 0) { AddNumber(node, path, RewardValues.All[path].Refuse, values); return; }
        // a difficulty's medals are a list, a number for each mission of its operation; every other group is an object
        if (path.StartsWith("medals.", StringComparison.Ordinal))
        {
            if (node.ValueKind != JsonValueKind.Array || node.GetArrayLength() == 0 || node.GetArrayLength() > under.Count)
                throw new InvalidDataException($"\"{path}\" is a list of {(under.Count == 1 ? "1 number" : $"1 to {under.Count} numbers")}, one for each mission of the operation");
            foreach (var (medals, index) in node.EnumerateArray().Select((medals, index) => (medals, index))) Add(medals, $"{path}.{index + 1}", values);
            return;
        }
        foreach (var (name, value) in Fields(node, path.Length == 0 ? "rewards" : path, under))
            Add(value, path.Length == 0 ? name : $"{path}.{name}", values);
    }

    static void AddNumber(JsonElement node, string name, Func<decimal, string?> refuse, Dictionary<string, decimal> values)
    {
        if (node.ValueKind != JsonValueKind.Number || !node.TryGetDecimal(out var number)) throw new InvalidDataException(refuse(-1)!);
        if (refuse(number) is { } why) throw new InvalidDataException(why);
        if (!values.TryAdd(name, number)) throw new InvalidDataException($"\"{name}\" is set twice");
    }

    // The session's rewards (mods-stage --mod-rewards), for the backend.
    public static void Write(string path, Merged merged) => File.WriteAllText(path, new JsonObject
    {
        ["format"] = Format, ["mods"] = new JsonArray([.. merged.Mods.Select(name => (JsonNode?)name)]),
        ["values"] = new JsonObject(merged.Values.Select(v => KeyValuePair.Create(v.Key, (JsonNode?)v.Value)))
    }.ToJsonString());

    // The rewards in a session file; none without one.
    public static Merged ReadSession(string? path)
    {
        if (path == null || !File.Exists(path)) return Merged.None;
        using var json = JsonDocument.Parse(File.ReadAllText(path));
        var root = json.RootElement;
        if (root.GetProperty("format").GetInt32() != Format) throw new InvalidDataException(path + " is not a format " + Format + " rewards file.");
        var values = new Dictionary<string, decimal>(StringComparer.Ordinal);
        foreach (var field in root.GetProperty("values").EnumerateObject())
            if (!values.TryAdd(field.Name, field.Value.GetDecimal())) throw new InvalidDataException($"{path} sets \"{field.Name}\" twice.");
        foreach (var (name, value) in values)
            if (!Known(name, value)) throw new InvalidDataException($"{path} sets \"{name}\" to {value}, which is not a reward.");
        return new(values, [.. root.GetProperty("mods").EnumerateArray().Select(mod => mod.GetString()!)]);
    }

    static bool Known(string name, decimal value) =>
        PickupValues.All.TryGetValue(name, out var pickup) ? pickup.Refuse(value) == null : RewardValues.All.TryGetValue(name, out var reward) && reward.Refuse(value) == null;
}
