using System.Text.Json;
using System.Text.RegularExpressions;

namespace HellForge.Core;

// A mod the manifest's "requires" names, with the versions it accepts (inclusive; null for no bound). Version alone
// is one exact version.
public sealed record ModRequirement(string Id, string? Version = null, string? MinVersion = null, string? MaxVersion = null)
{
    public bool Accepts(ModVersion installed) =>
        (Version == null || installed.CompareTo(ModVersion.Parse(Version)) == 0) &&
        (MinVersion == null || installed.CompareTo(ModVersion.Parse(MinVersion)) >= 0) &&
        (MaxVersion == null || installed.CompareTo(ModVersion.Parse(MaxVersion)) <= 0);

    public bool AnyVersion => Version == null && MinVersion == null && MaxVersion == null;

    // "1.0.0", "1.2.0 or later", "0.9.0 or earlier", "1.2.0 to 1.9.9"; empty for any version.
    public string Range => Version ?? (MinVersion, MaxVersion) switch
    {
        ({ } min, { } max) => $"{min} to {max}",
        ({ } min, null) => min + " or later",
        (null, { } max) => max + " or earlier",
        _ => ""
    };
}

// The manifest's hard needs on other mods: "requires", "loadAfter" and "loadBefore" (docs/modding/concepts.md). They only
// produce warnings (ModDependencies): never a refused launch, a change of the saved order, the modlist code or mod sync.
public sealed record ModNeeds(IReadOnlyList<ModRequirement> Requires, IReadOnlyList<string> LoadAfter, IReadOnlyList<string> LoadBefore)
{
    public static readonly ModNeeds None = new([], [], []);
    public const int MaxEntries = 32;
    static readonly string[] RequireKeys = ["version", "minVersion", "maxVersion"];

    // The three fields of a manifest whose own id is self. A field of the wrong shape refuses the mod, as other manifest
    // fields do: a typo would otherwise hide a need its author meant to state.
    public static ModNeeds Read(JsonElement root, string self)
    {
        var requires = new List<ModRequirement>();
        if (root.TryGetProperty("requires", out var listed))
        {
            if (listed.ValueKind != JsonValueKind.Object)
                throw new InvalidDataException("requires must be an object such as {\"owner.base-mod\": {\"minVersion\": \"1.2.0\"}}.");
            foreach (var entry in listed.EnumerateObject()) requires.Add(ReadRequirement(entry, self));
        }
        var after = IdList(root, "loadAfter", self);
        var before = IdList(root, "loadBefore", self);
        if (requires.Count > MaxEntries) throw new InvalidDataException($"requires names at most {MaxEntries} mods.");
        if (after.Intersect(before).FirstOrDefault() is { } both) throw new InvalidDataException($"{both} is in both loadAfter and loadBefore.");
        return requires.Count == 0 && after.Count == 0 && before.Count == 0 ? None : new(requires, after, before);
    }

    static ModRequirement ReadRequirement(JsonProperty entry, string self)
    {
        var id = CheckedId(entry.Name, "requires", self);
        if (entry.Value.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException($"requires.{id} must be an object: {{}} for any version, or version, minVersion and maxVersion.");
        foreach (var key in entry.Value.EnumerateObject().Select(p => p.Name).Where(k => !RequireKeys.Contains(k)))
            throw new InvalidDataException($"requires.{id}: {key} is not a field; use version, minVersion or maxVersion.");
        string? Bound(string name)
        {
            if (!entry.Value.TryGetProperty(name, out var value)) return null;
            if (value.ValueKind != JsonValueKind.String || !ModVersion.TryParse(value.GetString()!, out _))
                throw new InvalidDataException($"requires.{id}.{name} must be a version such as \"1.2.0\".");
            return value.GetString()!;
        }
        var requirement = new ModRequirement(id, Bound("version"), Bound("minVersion"), Bound("maxVersion"));
        if (requirement.Version != null && (requirement.MinVersion != null || requirement.MaxVersion != null))
            throw new InvalidDataException($"requires.{id}: give version alone, or minVersion and maxVersion.");
        if (requirement is { MinVersion: { } min, MaxVersion: { } max } && ModVersion.Parse(min).CompareTo(ModVersion.Parse(max)) > 0)
            throw new InvalidDataException($"requires.{id}: minVersion is above maxVersion.");
        return requirement;
    }

    static List<string> IdList(JsonElement root, string field, string self)
    {
        if (!root.TryGetProperty(field, out var list)) return [];
        if (list.ValueKind != JsonValueKind.Array) throw new InvalidDataException($"{field} must be a list of mod ids such as [\"owner.base-mod\"].");
        var ids = list.EnumerateArray()
            .Select(item => item.ValueKind == JsonValueKind.String ? CheckedId(item.GetString()!, field, self) : throw new InvalidDataException($"{field} entries are mod ids."))
            .Distinct(StringComparer.Ordinal).ToList();
        return ids.Count <= MaxEntries ? ids : throw new InvalidDataException($"{field} names at most {MaxEntries} mods.");
    }

    static string CheckedId(string id, string field, string self)
    {
        if (!ModCatalog.IsModId(id)) throw new InvalidDataException($"{field}: {id} is not a mod id.");
        return id != self ? id : throw new InvalidDataException($"{field} names the mod itself.");
    }
}

// A mod's version as requirements compare it: dot-separated numbers with an optional leading "v", then an optional
// "-" pre-release and "+" build, as semantic versioning orders them. Missing numbers count as 0 (1.2 is 1.2.0), a
// pre-release comes before its release, and the build is ignored. Manifests' versions are free text, so an installed
// version may not parse: such a mod meets only a requirement of any version.
public sealed partial class ModVersion : IComparable<ModVersion>
{
    readonly string[] numbers;
    readonly string[] preRelease;

    ModVersion(string[] numbers, string[] preRelease) => (this.numbers, this.preRelease) = (numbers, preRelease);

    [GeneratedRegex(@"^[vV]?(\d+(?:\.\d+)*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+[0-9A-Za-z.-]+)?$")]
    private static partial Regex Shape();

    public static bool TryParse(string text, out ModVersion version)
    {
        var match = Shape().Match(text);
        version = match.Success
            ? new([.. match.Groups[1].Value.Split('.').Select(n => n.TrimStart('0'))], match.Groups[2].Success ? match.Groups[2].Value.Split('.') : [])
            : new([], []);
        return match.Success;
    }

    public static ModVersion Parse(string text) => TryParse(text, out var version) ? version : throw new FormatException($"{text} is not a version.");

    public int CompareTo(ModVersion? other)
    {
        if (other == null) return 1;
        for (var i = 0; i < Math.Max(numbers.Length, other.numbers.Length); i++)
            if (Number(numbers.ElementAtOrDefault(i) ?? "", other.numbers.ElementAtOrDefault(i) ?? "") is var c and not 0) return c;
        if (preRelease.Length == 0 || other.preRelease.Length == 0) return other.preRelease.Length.CompareTo(preRelease.Length);
        for (var i = 0; i < Math.Min(preRelease.Length, other.preRelease.Length); i++)
            if (Identifier(preRelease[i], other.preRelease[i]) is var c and not 0) return c;
        return preRelease.Length.CompareTo(other.preRelease.Length);
    }

    // Numbers without leading zeros: the longer is larger, else the text decides (no overflow, however long).
    static int Number(string a, string b) => a.Length != b.Length ? a.Length.CompareTo(b.Length) : string.CompareOrdinal(a, b);

    // A numeric pre-release identifier comes before a word, numbers by value and words by their characters.
    static int Identifier(string a, string b)
    {
        bool aNumber = a.All(char.IsAsciiDigit), bNumber = b.All(char.IsAsciiDigit);
        if (aNumber && bNumber) return Number(a.TrimStart('0'), b.TrimStart('0'));
        return aNumber != bNumber ? (aNumber ? -1 : 1) : string.CompareOrdinal(a, b);
    }
}
