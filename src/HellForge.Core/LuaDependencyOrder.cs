using System.Text.Json;

namespace HellForge.Core;

public static class LuaDependencyOrder
{
    [Flags]
    enum Requires { None = 0, Bingus = 1, Runtime = 2 }

    public static (List<ModManifest> Ordered, List<string> Problems) ForLaunch(
        IReadOnlyList<ModManifest> mods, IReadOnlySet<string> hostMods)
    {
        var problems = new List<string>();
        var metadata = mods.Select(mod => mod.Enabled && mod.Unsupported == null
            ? (Identity: LuaRuntimes.Identify(mod.Folder), Requires: ReadRequires(mod.Folder))
            : (Identity: new LuaRuntimes.Identity(false, false, false, 0), Requires: Requires.None)).ToArray();
        var bingus = Enumerable.Range(0, mods.Count).Where(i => metadata[i].Identity.Bingus).ToArray();
        var runtime = Enumerable.Range(0, mods.Count).Where(i => metadata[i].Identity.Runtime).ToArray();
        var ordered = new List<ModManifest>(mods.Count);
        var state = new byte[mods.Count];

        bool Before(int index, Requires requirement, int[] providers, string name)
        {
            if (!metadata[index].Requires.HasFlag(requirement)) return true;
            if (providers.Length > 1)
                problems.Add($"{mods[index].Name}: more than one {name} is enabled; HellForge kept their existing order.");
            return providers.Length != 1 || Visit(providers[0]);
        }

        bool Visit(int i)
        {
            if (state[i] == 2) return true;
            if (state[i] == 1) return false;
            state[i] = 1;
            if (!Before(i, Requires.Bingus, bingus, "Bingus Shared Loader") ||
                !Before(i, Requires.Runtime, runtime, "HD2Runtime")) return false;
            state[i] = 2;
            ordered.Add(mods[i]);
            return true;
        }

        // Walk in launch order so only declared prerequisites can move. Missing providers already get the Mods page warning.
        for (var i = 0; i < mods.Count; i++)
        {
            if (Visit(i)) continue;
            problems.Add("Lua dependencies form a cycle; HellForge kept the existing launch order.");
            return ([.. mods], problems);
        }

        // The host's mod digest includes order. Never change the order the lobby agreed to.
        var hostBefore = mods.Where(m => hostMods.Contains(m.Id)).Select(m => m.Id);
        var hostAfter = ordered.Where(m => hostMods.Contains(m.Id)).Select(m => m.Id);
        if (!hostBefore.SequenceEqual(hostAfter, StringComparer.Ordinal))
        {
            problems.Add("Lua dependency ordering would change the host's agreed mod order; HellForge kept it.");
            return ([.. mods], problems);
        }
        return (ordered, problems);
    }

    static Requires ReadRequires(string folder) =>
        ReadRequiresFile(Path.Combine(folder, "hd2runtime.json"), false) |
        ReadRequiresFile(Path.Combine(folder, "hellforge-lua.json"), true);

    static Requires ReadRequiresFile(string path, bool newDeclaration)
    {
        if (!File.Exists(path)) return Requires.None;
        try
        {
            using var file = File.OpenRead(path);
            if (file.Length is < 2 or > 4096) return Requires.None;
            using var document = JsonDocument.Parse(file);
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("requires", out var required) ||
                required.ValueKind != JsonValueKind.Object) return Requires.None;
            if (newDeclaration && (!root.TryGetProperty("format", out var format) ||
                format.ValueKind != JsonValueKind.Number || !format.TryGetInt32(out var version) || version != 1)) return Requires.None;
            var requirements = Requires.None;
            if (required.TryGetProperty("bingus", out var bingus) && bingus.ValueKind == JsonValueKind.Object)
                requirements |= Requires.Bingus;
            if (required.TryGetProperty("hd2runtime", out var runtime) && runtime.ValueKind == JsonValueKind.Object)
                requirements |= Requires.Runtime;
            return requirements;
        }
        catch (Exception error) when (error is JsonException or IOException or UnauthorizedAccessException)
        {
            return Requires.None;
        }
    }
}
