using System.Security.Cryptography;
using System.Text.Json;
using HellForge.Core.GameData;

namespace HellForge.Core;

public static class LuaBytecodePreflight
{
    const string Declaration = "hellforge-lua.json";

    public static List<LuaRuntimes.LaunchSkip> ForLaunch(InstallLayout install, IReadOnlyList<ModManifest> mods,
        IReadOnlySet<string> hostMods)
    {
        var candidates = mods.Where(mod => Eligible(mod, hostMods) && File.Exists(Path.Combine(mod.Folder, Declaration))).ToList();
        if (candidates.Count == 0) return [];
        var build = SupportedBuild.Current;
        var target = VerifyTarget(install, build);
        return Evaluate(candidates, target, build.BuildId);
    }

    internal static List<LuaRuntimes.LaunchSkip> Evaluate(IReadOnlyList<ModManifest> candidates,
        LuaBytecode.TargetProfile? target, string buildId)
    {
        if (target == null) return [];
        var skips = new List<LuaRuntimes.LaunchSkip>();
        foreach (var mod in candidates)
        {
            try
            {
                if (ReadRequiredChunk(mod.Folder) is not { } resource) continue;
                var header = ReadOnlyChunk(mod, resource);
                if (LuaBytecode.Mismatch(header, target) is { } mismatch)
                    skips.Add(new(mod.Id, mod.Name, $"{mismatch} The mod requires {resource} on game build {buildId}."));
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException)
            {
                // A missing or unreadable declaration does not establish incompatibility.
            }
        }
        return skips;
    }

    internal static bool Eligible(ModManifest mod, IReadOnlySet<string> hostMods) =>
        mod.Enabled && mod.Lua && mod.Unsupported == null && !LuaRuntimes.Identify(mod.Folder).Runtime && !hostMods.Contains(mod.Id) && !ModCatalog.Counted(mod) &&
        !mod.NeedsLoader && !mod.HasSource && !mod.HasRewards && !mod.HasDataSpec && mod.GeneratedData == null && mod.AssetOutputs.Count == 0 &&
        !File.Exists(Path.Combine(mod.Folder, ModWarbonds.FileName));

    static LuaBytecode.TargetProfile? VerifyTarget(InstallLayout install, SupportedBuild build)
    {
        if (LuaBytecode.TargetForBuild(build.BuildId, build.ExeSha256) is not { } target) return null;
        try
        {
            using var exe = File.OpenRead(Path.Combine(install.Game, LocalInstall.Exe));
            using var library = File.OpenRead(Path.Combine(install.Game, LocalInstall.GameDll));
            return string.Equals(Convert.ToHexString(SHA256.HashData(exe)), build.ExeSha256, StringComparison.OrdinalIgnoreCase) &&
                string.Equals(Convert.ToHexString(SHA256.HashData(library)), build.GameDllSha256, StringComparison.OrdinalIgnoreCase)
                ? target : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    static string? ReadRequiredChunk(string folder)
    {
        using var file = File.OpenRead(Path.Combine(folder, Declaration));
        if (file.Length is < 2 or > 4096) return null;
        using var json = JsonDocument.Parse(file);
        var root = json.RootElement;
        if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("format", out var format) ||
            format.ValueKind != JsonValueKind.Number || !format.TryGetInt32(out var version) || version != 1 ||
            !root.TryGetProperty("requiredChunk", out var chunk) || chunk.ValueKind != JsonValueKind.String) return null;
        var name = chunk.GetString();
        return name is { Length: > 5 and <= 160 } && name.StartsWith("mods/", StringComparison.Ordinal) &&
            name.Split('/').All(part => part.Length > 0 && part.All(c => char.IsAsciiLetterOrDigit(c) || c is '_' or '-')) ? name : null;
    }

    static LuaBytecode.Header? ReadOnlyChunk(ModManifest mod, string resource)
    {
        // Require one selected archive: an incompatible Lua entry must not drop working assets or another entry.
        var files = ModStaging.Sources(mod).SelectMany(source =>
            source.Files.Select(file => Path.Combine(source.Folder, file))).ToList();
        var archives = files.Where(file => ModCatalog.PatchFile().Match(Path.GetFileName(file)).Groups[2].Length == 0).ToList();
        if (archives.Count != 1 || files.Any(file => file != archives[0] && file != archives[0] + ".gpu_resources" &&
            file != archives[0] + ".stream")) return null;
        Span<byte> prefix = stackalloc byte[LuaBytecode.MaxReadBytes];
        var key = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash(resource));
        var count = ResourceArchive.ReadSingleMainPrefix(archives[0], key, prefix, out var resourceSize);
        return count == 0 ? null : LuaBytecode.Inspect(prefix[..count], resourceSize);
    }
}
