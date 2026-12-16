using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace HellForge.Core.GameData;

// A mod's data spec, hellforge-data.json in its folder: the game data patches HellForge generates for the mod from the
// player's own game files (ModDataBuilder), so a mod never ships game bytes. Each patch lists the archives it patches
// (the bundles that load with what it adds) and its resources:
//   copy     a game resource under the mod's own name, optionally edited: references replaced, colour curves,
//            material colours, a colour lookup texture recoloured;
//   include  game resources unchanged under their own names (what a copy needs loaded with it);
//   icon, texture, sounds  a stratagem icon, a texture (TextureImage) or a sound bank (SoundBank) from the mod's files.
// A copy or include reads the player's game copy, or with "source": "steam" the newer build of the player's own Steam install,
// or with "source": {"build": ...} a past build's (cut content), fetched from Steam once (BuildResources). An include from Steam or a past build must be new to the copy.
//   mesh     (on a unit copy) the mod's own geometry from an OBJ in the mod folder, in every render and shadow mesh.
// docs/modding/data.md "Data specs" describes the format.
public sealed record DataSpec(IReadOnlyList<DataPatch> Patches, IReadOnlyList<string> Inputs)
{
    public bool UsesSteam => Patches.Any(p => p.Resources.Any(r => r.Steam));
    // The other mods whose own patches it edits (DataPatch.Mod), in order.
    public IReadOnlyList<string> Mods => [.. Patches.Select(p => p.Mod).OfType<string>().Distinct().Order(StringComparer.Ordinal)];
    // The past builds its resources come from ("<depot>:<manifest>", AssetMigration.GameBuilds), in order.
    public IReadOnlyList<string> Builds => [.. Patches.SelectMany(p => p.Resources).Select(r => r.Build).OfType<string>().Distinct().Order(StringComparer.Ordinal)];
}
// A patch for game archives, or (Package) a package of the mod's own: a whole archive of its own id, loaded at session
// start or only when asked for (load_package, or a record that names it).
// With Mod, a patch of edits to resources another mod ships (ModPatches): written for each bundle that mod ships them in
// and staged right after that mod's own patches, so it stands for that mod's version whatever the load order.
public sealed record DataPatch(IReadOnlyList<string> Archives, IReadOnlyList<DataResource> Resources, ModDataPackage? Package = null)
{
    public string? Mod { get; init; }
}
public sealed record ModDataPackage(string Name, ulong Id, bool Session);
public abstract record DataResource(string Where)
{
    public bool Steam { get; init; }
    // A past build it is read from (BuildResources), or null.
    public string? Build { get; init; }
    // Another mod whose own patches it is read from (an edit's "source": {"mod": ...}), or null.
    public string? Mod { get; init; }
}
public sealed record CopyResource(string Where, ulong Type, ulong From, string Name, IReadOnlyDictionary<int, ulong> Expect,
    IReadOnlyList<Replacement> Replace, CurveEdit? Curves, IReadOnlyDictionary<uint, double[]>? Colours, ResourceEdits.LutRecolour? Lut, MeshFile? Mesh = null,
    IReadOnlyDictionary<uint, ulong>? Textures = null, IReadOnlyList<ShaderFile>? Shaders = null) : DataResource(Where);
// A unit copy's own geometry: an OBJ in the mod folder (UnitMesh), scaled, Y-up or the game's Z-up; with UnitSpace its
// coordinates are the unit's own (the frame its joints and attach points are in), otherwise its render mesh's.
public sealed record MeshFile(string Obj, double Scale, bool YUp, bool UnitSpace = false);
// A material copy's own code for a shader stage: the stage's offset in the GPU part, a compiled shader in the mod folder, and
// for a shader host's stage what the game's stage must be.
public sealed record ShaderFile(int Offset, string Dxbc, HostStage? Host = null);
public sealed record IncludeResources(string Where, ulong Type, IReadOnlyList<ulong> Ids) : DataResource(Where);
// A game resource edited in place: each stage is the signed DXBC container at At in the GPU part, which must carry Digest,
// with bytes set at offsets inside the container. A texture edit can instead add layers (PNGs in the mod folder) after
// the game's own, so an array texture such as the weapons' camouflage tiler keeps its layers and gains more. A unit edit
// can instead rename material slots (UnitSlots), so a weapon body on a slot of its own takes the game's paints.
public sealed record EditResource(string Where, ulong Type, ulong Id, IReadOnlyList<StageEdit> Stages, IReadOnlyList<BytesEdit> Bytes, GpuPin? Gpu,
    IReadOnlyList<string>? Layers = null, IReadOnlyDictionary<uint, uint>? Slots = null) : DataResource(Where);
public sealed record StageEdit(int At, byte[] Digest, IReadOnlyList<(int Offset, byte[] Bytes)> Set);
public sealed record BytesEdit(int At, byte[] Expect, byte[] Set);
public sealed record GpuPin(int? Size, byte[]? Sha256);
public sealed record IconResource(string Where, string Name, string Png, string Prepare) : DataResource(Where);
// A compiled shader in a named host (mappings/shader-hosts.json), under the mod's name; Mesh for a host that draws one.
public sealed record ShaderResource(string Where, string Host, string Name, string Dxbc, MeshFile? Mesh) : DataResource(Where);
// A texture of the mod's own: one PNG per layer (more than one is an array texture), its format and category.
public sealed record TextureResource(string Where, string Name, IReadOnlyList<string> Pngs, string Format, uint Category) : DataResource(Where);
// A unit's own animations from a JSON file in the mod folder (AnimationSet): its bones, clips and state machine, built for
// the unit copy named Unit in the same patch, which then uses them.
public sealed record AnimationsResource(string Where, string File, string Unit) : DataResource(Where);
// A unit of the mod's own from a glTF model (ModelUnit): materials by the model's material names, LOD sizes (null: the
// weapons' own), and optionally a game unit whose physics it takes under its name and one whose animations it plays.
public sealed record ModelResource(string Where, string Name, string File, IReadOnlyDictionary<string, ulong> Materials, IReadOnlyList<double>? LodSizes,
    ulong? Physics, ulong? AnimationsFrom) : DataResource(Where);
// A sound bank of the mod's own: its events from WAVs in the mod folder, under a copy of a game bank's root mixer.
public sealed record SoundsResource(string Where, string Name, IReadOnlyList<SoundFile> Sounds, ulong MixerBank, uint Mixer) : DataResource(Where);
public sealed record SoundFile(string Event, string Wav, double Gain);
public sealed record Replacement(ulong From, ulong To, IReadOnlyList<int>? At);
// Warm colour curve keys recoloured by a preset or towards a colour; Keys, if given, is how many keys must change.
public sealed record CurveEdit(string? Preset, double[]? Colour, int? Keys);

public static partial class DataSpecs
{
    public const string FileName = "hellforge-data.json";
    public const string WarmToBlue = "warm-to-blue";

    [GeneratedRegex("^[0-9a-f]{16}$")]
    private static partial Regex ArchiveName();

    [GeneratedRegex("^[A-Za-z0-9_.-]+(/[A-Za-z0-9_.-]+)+$")]
    private static partial Regex ResourceName();

    [GeneratedRegex("^0x[0-9A-Fa-f]{1,16}$")]
    private static partial Regex Hash64();

    [GeneratedRegex("^0x[0-9A-Fa-f]{1,8}$")]
    private static partial Regex Hash32();

    [GeneratedRegex("^[A-Za-z0-9_]{1,100}$")]
    private static partial Regex EventName();

    [GeneratedRegex("^#[0-9A-Fa-f]{6}$")]
    private static partial Regex HexColour();

    // The resource types a spec may copy and stay content for mod sync (ModSets.ClassOf), each with the one edit HellForge
    // reviewed for it: a unit's mesh (and its physics), a material's colours and textures, a texture's colour lookup, an effect's
    // colour curves. An include also takes the game's sound banks: it adds the game's own bytes unchanged.
    static readonly HashSet<ulong> CopiedTypes = [ResourceTypes.Unit, ResourceTypes.Material, ResourceTypes.Texture, ResourceTypes.Particles];
    static readonly HashSet<ulong> IncludedTypes = [.. CopiedTypes, ResourceTypes.WwiseBank, ResourceTypes.WwiseDependency];

    // Whether HellForge checks everything the spec builds, so mod sync may take it from any host: no "replace" (it writes
    // any 8 bytes over any value at any offset), only the types above (never lua), and each edit only on its own type.
    // Icons and textures are always checked: HellForge encodes their PNGs itself. Animations too: HellForge encodes
    // every value of them itself, in range. Null: checked; otherwise why not.
    public static string? Unchecked(DataSpec spec)
    {
        foreach (var resource in spec.Patches.SelectMany(p => p.Resources))
            switch (resource)
            {
                case IncludeResources include when !IncludedTypes.Contains(include.Type):
                    return $"{include.Where} includes {ResourceTypes.Describe(include.Type)} resources";
                case CopyResource copy when !CopiedTypes.Contains(copy.Type):
                    return $"{copy.Where} copies a {ResourceTypes.Describe(copy.Type)} resource";
                case CopyResource copy when copy.Replace.Count > 0:
                    return $"{copy.Where} replaces values (\"replace\")";
                case CopyResource { Shaders.Count: > 0 } copy:
                    return $"{copy.Where} brings its own shader code";
                case ShaderResource shader:
                    return $"{shader.Where} brings its own shader code";
                case EditResource { Mod: { } mod } edit:
                    return $"{edit.Where} edits {mod}'s {ResourceTypes.Describe(edit.Type)} 0x{edit.Id:X16} in place";
                case EditResource edit:
                    return $"{edit.Where} edits the game's {ResourceTypes.Describe(edit.Type)} 0x{edit.Id:X16} in place";
                case CopyResource copy when copy.Curves != null && copy.Type != ResourceTypes.Particles || copy.Colours != null && copy.Type != ResourceTypes.Material ||
                    copy.Lut != null && copy.Type != ResourceTypes.Texture || copy.Textures != null && copy.Type != ResourceTypes.Material:
                    return $"{copy.Where} edits a {ResourceTypes.Describe(copy.Type)} resource as another type";
            }
        return null;
    }

    // The spec of a mod folder, or null when it has none. Its structure and input files are checked here; whether the
    // game has what it names is checked when it is built.
    public static DataSpec? Load(string folder)
    {
        var path = Path.Combine(folder, FileName);
        if (!File.Exists(path)) return null;
        try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            return Parse(document.RootElement, folder);
        }
        catch (JsonException error) { throw new InvalidDataException($"{FileName}: {error.Message}"); }
        catch (InvalidDataException error) { throw new InvalidDataException($"{FileName}: {error.Message}"); }
    }

    // A spec from its text alone, its input files not looked for (folder null): what mod sync reads of a download before
    // its other files (ModSets.Declared).
    public static DataSpec FromJson(string json)
    {
        try
        {
            using var document = JsonDocument.Parse(json);
            return Parse(document.RootElement, null);
        }
        catch (JsonException error) { throw new InvalidDataException($"{FileName}: {error.Message}"); }
    }

    static DataSpec Parse(JsonElement root, string? folder)
    {
        Fields(root, "", "format", "patches");
        if (!root.TryGetProperty("format", out var format) || format.ValueKind != JsonValueKind.Number || !format.TryGetInt32(out var version) || version != 1)
            throw new InvalidDataException("format must be 1.");
        var patches = new List<DataPatch>();
        var inputs = new SortedSet<string>(StringComparer.Ordinal);
        var p = 0;
        foreach (var patch in Items(root, "patches", ""))
        {
            var at = $"patches[{p++}]";
            Fields(patch, at, "archives", "package", "load", "resources");
            var resources = new List<DataResource>();
            var r = 0;
            foreach (var resource in Items(patch, "resources", at))
                resources.Add(Resource(resource, $"{at}.resources[{r++}]", folder, inputs));
            if (resources.Count == 0) throw new InvalidDataException($"{at}: resources are missing.");
            if (ModPatch(patch, at, resources) is { } modPatch) { patches.Add(modPatch); continue; }
            var package = ReadPackage(patch, at);
            var archives = package != null ? [] : ReadArchives(patch, at);
            patches.Add(new(archives, resources, package));
        }
        if (patches.Count == 0) throw new InvalidDataException("patches are missing.");
        if (patches.Where(x => x.Package != null).GroupBy(x => x.Package!.Id).FirstOrDefault(g => g.Count() > 1) is { } twice)
            throw new InvalidDataException($"package {twice.First().Package!.Name} is named by two patches.");
        return new(patches, [.. inputs]);
    }

    // A patch of edits to another mod's resources, or null for any other. Its bundles are where that mod ships what it
    // edits, so it names none.
    static DataPatch? ModPatch(JsonElement patch, string at, List<DataResource> resources)
    {
        if (resources.FirstOrDefault(x => x.Mod != null)?.Mod is not { } mod) return null;
        if (resources.Any(x => x is not EditResource || x.Mod != mod))
            throw new InvalidDataException($"{at}: a patch with an edit of another mod's resource holds only edits of that one mod's resources.");
        if (patch.TryGetProperty("archives", out _) || patch.TryGetProperty("package", out _) || patch.TryGetProperty("load", out _))
            throw new InvalidDataException($"{at}: a patch of another mod's resources takes no archives or package: it goes where that mod ships them.");
        return new([], resources) { Mod = mod };
    }

    static List<string> ReadArchives(JsonElement patch, string at)
    {
        var archives = Items(patch, "archives", at).Select(a => a.ValueKind == JsonValueKind.String && ArchiveName().IsMatch(a.GetString()!)
            ? a.GetString()! : throw new InvalidDataException($"{at}: an archive is 16 lowercase hex digits, such as \"dbd9381f9ea9788f\".")).ToList();
        return archives.Count > 0 && archives.Distinct().Count() == archives.Count ? archives : throw new InvalidDataException($"{at}: archives are missing or repeated.");
    }

    // "package": the mod's own package by name (exactly one of it and "archives"), "load": "session" (the default) or
    // "request". Its id must not be a 16-hex-digit name of the game's that a hash could meet, so it is the name's hash.
    static ModDataPackage? ReadPackage(JsonElement patch, string at)
    {
        var has = patch.TryGetProperty("package", out _);
        if (has == patch.TryGetProperty("archives", out _)) throw new InvalidDataException($"{at}: a patch has exactly one of archives or package.");
        if (!has)
        {
            if (patch.TryGetProperty("load", out _)) throw new InvalidDataException($"{at}: load is for a package.");
            return null;
        }
        var name = Text(patch, "package", at);
        if (name.Length > 200 || !ResourceName().IsMatch(name)) throw new InvalidDataException($"{at}: package is the mod's own package path, such as \"you/your_mod/rifle\".");
        var load = patch.TryGetProperty("load", out _) ? Text(patch, "load", at) : "session";
        if (load is not ("session" or "request")) throw new InvalidDataException($"{at}: load is session or request.");
        return new(name, EngineHash.Murmur64A(Encoding.UTF8.GetBytes(name)), load == "session");
    }

    static DataResource Resource(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        if (e.ValueKind != JsonValueKind.Object) throw new InvalidDataException($"{at}: a resource is an object.");
        var kinds = new[] { "copy", "include", "icon", "texture", "animations", "model", "sounds", "edit" }.Where(k => e.TryGetProperty(k, out _)).ToList();
        if (kinds.Count == 0 && e.TryGetProperty("shader", out _)) return ReadShader(e, at, folder, inputs);
        if (kinds.Count != 1) throw new InvalidDataException($"{at}: a resource has exactly one of copy, include, icon, texture, animations, model, sounds, edit or shader.");
        switch (kinds[0])
        {
            case "include": return ReadInclude(e, at);
            case "icon": return ReadIcon(e, at, folder, inputs);
            case "texture": return ReadTexture(e, at, folder, inputs);
            case "animations": return ReadAnimations(e, at, folder, inputs);
            case "model": return ReadModel(e, at, folder, inputs);
            case "sounds": return ReadSounds(e, at, folder, inputs);
            case "edit": return ReadEdit(e, at, folder, inputs);
        }
        return ReadCopy(e, at, folder, inputs);
    }

    static IncludeResources ReadInclude(JsonElement e, string at)
    {
        Fields(e, at, "type", "include", "source");
        var ids = Items(e, "include", at).Select(id => Id(id, $"{at}.include")).ToList();
        if (ids.Count == 0) throw new InvalidDataException($"{at}: include lists no resources.");
        var (steam, build) = Source(e, at);
        return new IncludeResources(at, Type(e, at), ids) { Steam = steam, Build = build };
    }

    static AnimationsResource ReadAnimations(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "animations", "unit");
        var file = Text(e, "animations", at).Replace('\\', '/');
        if (Path.IsPathRooted(file) || file.Split('/').Any(part => part is "" or "." or "..") || !file.EndsWith(".json", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{at}: animations is a .json file in the mod folder, such as \"animations/my_gun.json\".");
        if (folder != null && !File.Exists(Path.Combine(folder, file))) throw new InvalidDataException($"{at}: {file} is missing.");
        var unit = Text(e, "unit", at);
        if (unit.Length == 0) throw new InvalidDataException($"{at}: unit names the unit copy the animations are for.");
        inputs.Add(file);
        return new AnimationsResource(at, file, unit);
    }

    static IconResource ReadIcon(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "icon", "name", "prepare");
        var png = Text(e, "icon", at).Replace('\\', '/');
        if (Path.IsPathRooted(png) || png.Split('/').Any(part => part is "" or "." or "..") || !png.EndsWith(".png", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{at}: icon is a .png file in the mod folder, such as \"icons/my_stratagem.png\".");
        if (folder != null && !File.Exists(Path.Combine(folder, png))) throw new InvalidDataException($"{at}: {png} is missing.");
        var prepare = e.TryGetProperty("prepare", out _) ? Text(e, "prepare", at) : "raw";
        if (prepare is not ("raw" or "auto" or "image")) throw new InvalidDataException($"{at}: prepare is raw, auto or image.");
        inputs.Add(png);
        return new IconResource(at, Name(e, at), png, prepare);
    }

    static TextureResource ReadTexture(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "texture", "name", "format", "category");
        var texture = Property(e, "texture", at);
        var pngs = (texture.ValueKind == JsonValueKind.Array ? texture.EnumerateArray().ToList() : [texture])
            .Select(p => p.ValueKind == JsonValueKind.String ? p.GetString()!.Replace('\\', '/') : "").ToList();
        if (pngs.Count == 0 || pngs.Any(p => !InModFolder(p) || !p.EndsWith(".png", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"{at}: texture is a .png file in the mod folder, or a list of them for an array texture.");
        foreach (var png in pngs)
        {
            if (folder != null && !File.Exists(Path.Combine(folder, png))) throw new InvalidDataException($"{at}: {png} is missing.");
            inputs.Add(png);
        }
        var format = Text(e, "format", at);
        if (!TextureImage.Formats.ContainsKey(format)) throw new InvalidDataException($"{at}: format is {string.Join(", ", TextureImage.Formats.Keys)}.");
        var category = 0u;
        if (e.TryGetProperty("category", out _))
        {
            var name = Text(e, "category", at);
            category = Hash32().IsMatch(name) ? uint.Parse(name[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture)
                : name.Length > 0 ? TextureImage.Category(name) : throw new InvalidDataException($"{at}: category is a name, such as normal, or 0x<8 hex digits>.");
        }
        return new TextureResource(at, Name(e, at), pngs, format, category);
    }

    static SoundsResource ReadSounds(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "sounds", "name", "mixer_bank", "mixer");
        var sounds = Items(e, "sounds", at).Select((s, i) => ReadSound(s, $"{at}.sounds[{i}]", folder, inputs)).ToList();
        if (sounds.Count == 0) throw new InvalidDataException($"{at}: sounds lists no sounds.");
        var mixer = Text(e, "mixer", at);
        if (!Hash32().IsMatch(mixer)) throw new InvalidDataException($"{at}: mixer is a root actor-mixer of mixer_bank, 0x<8 hex digits>.");
        return new SoundsResource(at, Name(e, at), sounds, Id(Property(e, "mixer_bank", at), $"{at}.mixer_bank"),
            uint.Parse(mixer[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture));
    }

    static SoundFile ReadSound(JsonElement s, string at, string? folder, ISet<string> inputs)
    {
        Fields(s, at, "event", "wav", "gain");
        var name = Text(s, "event", at);
        if (!EventName().IsMatch(name)) throw new InvalidDataException($"{at}: event is a name of letters, digits and _ (up to 100), prefixed with yours.");
        var wav = Text(s, "wav", at).Replace('\\', '/');
        if (!InModFolder(wav) || !wav.EndsWith(".wav", StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException($"{at}: wav is a .wav file in the mod folder.");
        if (folder != null && !File.Exists(Path.Combine(folder, wav))) throw new InvalidDataException($"{at}: {wav} is missing.");
        inputs.Add(wav);
        var gain = s.TryGetProperty("gain", out var g) && g.ValueKind == JsonValueKind.Number ? g.GetDouble() : s.TryGetProperty("gain", out _) ? double.NaN : 0;
        if (!double.IsFinite(gain) || gain is < -96 or > 24) throw new InvalidDataException($"{at}: gain is a number of dB, -96 to 24.");
        return new SoundFile(name, wav, gain);
    }

    static ModelResource ReadModel(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "model", "name", "materials", "lods", "physics", "animationsFrom");
        var file = Text(e, "model", at).Replace('\\', '/');
        if (!InModFolder(file) || !(file.EndsWith(".glb", StringComparison.OrdinalIgnoreCase) || file.EndsWith(".gltf", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"{at}: model is a .glb or .gltf file in the mod folder, such as \"models/rifle.glb\".");
        if (folder != null && !File.Exists(Path.Combine(folder, file))) throw new InvalidDataException($"{at}: {file} is missing.");
        inputs.Add(file);
        if (folder != null) foreach (var buffer in ModelBuffers(folder, file, at)) inputs.Add(buffer);
        var materials = Object(Property(e, "materials", at), $"{at}.materials").ToDictionary(m => m.Name, m => Id(m.Value, $"{at}.materials.{m.Name}"));
        if (materials.Count == 0) throw new InvalidDataException($"{at}: materials names a material resource for each of the model's materials.");
        var lods = e.TryGetProperty("lods", out _) ? Items(e, "lods", at).Select(v => v.ValueKind == JsonValueKind.Number && v.GetDouble() is > 0 and <= 100 ? v.GetDouble()
            : throw new InvalidDataException($"{at}: lods are the share of the screen at which each LOD starts, such as [1, 0.5, 0.25].")).ToList() : null;
        ulong? physics = e.TryGetProperty("physics", out var p) ? Id(p, $"{at}.physics") : null;
        ulong? animations = e.TryGetProperty("animationsFrom", out var a) ? Id(a, $"{at}.animationsFrom") : null;
        return new ModelResource(at, Name(e, at), file, materials, lods, physics, animations);
    }

    // A path in the mod folder: relative, without . or .. parts.
    internal static bool InModFolder(string path) => !Path.IsPathRooted(path) && !path.Split('/').Any(part => part is "" or "." or "..");

    // A .gltf file's buffer files, as mod-folder paths (they count toward the spec like the model).
    internal static List<string> ModelBuffers(string folder, string file, string at)
    {
        if (!file.EndsWith(".gltf", StringComparison.OrdinalIgnoreCase)) return [];
        var dir = Path.GetDirectoryName(file)?.Replace('\\', '/') ?? "";
        var list = new List<string>();
        foreach (var uri in Gltf.ExternalFiles(File.ReadAllBytes(Path.Combine(folder, file))))
        {
            var path = (dir.Length > 0 ? dir + "/" : "") + uri.Replace('\\', '/');
            if (!InModFolder(path) || !File.Exists(Path.Combine(folder, path))) throw new InvalidDataException($"{at}: the model's buffer {uri} is not a file beside it in the mod folder.");
            list.Add(path);
        }
        return list;
    }

    // A copy, its edits read in the spec's order.
    static CopyResource ReadCopy(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "type", "copy", "name", "expect", "replace", "curves", "colours", "textures", "lut", "mesh", "shader", "source");
        var type = Type(e, at);
        var expect = ReadExpect(e, at);
        var replace = ReadReplace(e, at);
        var curves = ReadCurves(e, at);
        var colours = ReadColours(e, at);
        var textures = ReadTextures(e, at);
        var lut = ReadLut(e, at);
        var mesh = ReadMesh(e, at, type, folder, inputs);
        var shaders = ReadShaders(e, at, type, folder, inputs);
        var (steam, build) = Source(e, at);
        return new CopyResource(at, type, Id(Property(e, "copy", at), at), Name(e, at), expect, replace, curves, colours, lut, mesh, textures, shaders) { Steam = steam, Build = build };
    }

    // A shader in a host, which says what else the resource needs.
    static ShaderResource ReadShader(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "shader", "name", "dxbc", "mesh");
        var name = Text(e, "shader", at);
        var hosts = ShaderHosts.Current.Hosts;
        if (!hosts.TryGetValue(name, out var host)) throw new InvalidDataException($"{at}: shader is a host: {string.Join(", ", hosts.Keys)}.");
        var mesh = ReadMesh(e, at, ResourceTypes.Unit, folder, inputs);
        if (host.Mesh && mesh == null) throw new InvalidDataException($"{at}: the {name} host draws a mesh: give it one, as \"mesh\": {{\"obj\": \"models/shape.obj\"}}.");
        if (!host.Mesh && mesh != null) throw new InvalidDataException($"{at}: the {name} host draws inside its box and takes no mesh.");
        return new ShaderResource(at, name, Name(e, at), Dxbc(e, at, folder, inputs), mesh);
    }

    // A compiled shader in the mod folder, an input of the build.
    static string Dxbc(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        var dxbc = Text(e, "dxbc", at).Replace('\\', '/');
        if (Path.IsPathRooted(dxbc) || dxbc.Split('/').Any(part => part is "" or "." or "..") || !dxbc.EndsWith(".dxbc", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{at}: dxbc is a .dxbc file in the mod folder, such as \"shaders/rings.dxbc\".");
        if (folder != null && !File.Exists(Path.Combine(folder, dxbc))) throw new InvalidDataException($"{at}: {dxbc} is missing.");
        inputs.Add(dxbc);
        return dxbc;
    }

    static List<ShaderFile>? ReadShaders(JsonElement e, string at, ulong type, string? folder, ISet<string> inputs)
    {
        if (!e.TryGetProperty("shader", out var list)) return null;
        if (type != ResourceTypes.Material) throw new InvalidDataException($"{at}.shader: only a material has shaders.");
        if (list.ValueKind != JsonValueKind.Array) throw new InvalidDataException($"{at}.shader: a list of stages.");
        var shaders = new List<ShaderFile>();
        foreach (var stage in list.EnumerateArray())
        {
            Fields(stage, $"{at}.shader", "offset", "dxbc");
            shaders.Add(new(Offset(Text(stage, "offset", $"{at}.shader"), $"{at}.shader"), Dxbc(stage, $"{at}.shader", folder, inputs)));
        }
        return shaders;
    }

    static Dictionary<int, ulong> ReadExpect(JsonElement e, string at)
    {
        var expect = new Dictionary<int, ulong>();
        if (e.TryGetProperty("expect", out var pins))
            foreach (var pin in Object(pins, $"{at}.expect"))
                expect[Offset(pin.Name, $"{at}.expect")] = Id(pin.Value, $"{at}.expect");
        return expect;
    }

    static List<Replacement> ReadReplace(JsonElement e, string at)
    {
        var replace = new List<Replacement>();
        if (!e.TryGetProperty("replace", out var replacements)) return replace;
        if (replacements.ValueKind != JsonValueKind.Array) throw new InvalidDataException($"{at}: replace is a list.");
        foreach (var item in replacements.EnumerateArray())
        {
            Fields(item, $"{at}.replace", "from", "to", "at");
            List<int>? offsets = null;
            if (item.TryGetProperty("at", out var list))
                offsets = Items(item, "at", $"{at}.replace").Select(o => o.ValueKind == JsonValueKind.String ? Offset(o.GetString()!, $"{at}.replace")
                    : throw new InvalidDataException($"{at}.replace: at lists offsets such as \"0x2E44\".")).ToList();
            replace.Add(new(Id(Property(item, "from", $"{at}.replace"), $"{at}.replace"), Id(Property(item, "to", $"{at}.replace"), $"{at}.replace"), offsets));
        }
        return replace;
    }

    static CurveEdit? ReadCurves(JsonElement e, string at)
    {
        if (!e.TryGetProperty("curves", out var curveSpec)) return null;
        Fields(curveSpec, $"{at}.curves", "preset", "colour", "keys");
        var preset = curveSpec.TryGetProperty("preset", out _) ? Text(curveSpec, "preset", $"{at}.curves") : null;
        var colour = curveSpec.TryGetProperty("colour", out var c) ? Colour(c, $"{at}.curves") : null;
        if ((preset == null) == (colour == null)) throw new InvalidDataException($"{at}.curves: give a preset or a colour.");
        if (preset != null && preset != WarmToBlue) throw new InvalidDataException($"{at}.curves: the preset is \"{WarmToBlue}\".");
        if (colour != null && colour.Max() <= 0) throw new InvalidDataException($"{at}.curves: the colour cannot be black.");
        int? keys = curveSpec.TryGetProperty("keys", out var k) ? (k.ValueKind == JsonValueKind.Number && k.TryGetInt32(out var n) && n > 0 ? n : throw new InvalidDataException($"{at}.curves: keys is a positive count.")) : null;
        return new(preset, colour, keys);
    }

    // {slot: texture}: a slot by name (base_data) or 0x<8 hex digits>, a texture by resource name or 0x id.
    static Dictionary<uint, ulong>? ReadTextures(JsonElement e, string at)
    {
        if (!e.TryGetProperty("textures", out var spec)) return null;
        var textures = new Dictionary<uint, ulong>();
        foreach (var item in Object(spec, $"{at}.textures"))
            textures[Hash32().IsMatch(item.Name) ? uint.Parse(item.Name[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture)
                : item.Name.Length > 0 ? EngineHash.Id32(item.Name) : throw new InvalidDataException($"{at}.textures: a slot is 0x<8 hex digits> or a name.")]
                = Id(item.Value, $"{at}.textures.{item.Name}");
        return textures.Count > 0 ? textures : throw new InvalidDataException($"{at}: textures is empty.");
    }

    static Dictionary<uint, double[]>? ReadColours(JsonElement e, string at)
    {
        if (!e.TryGetProperty("colours", out var colourSpec)) return null;
        Dictionary<uint, double[]> colours = [];
        foreach (var item in Object(colourSpec, $"{at}.colours"))
            colours[Hash32().IsMatch(item.Name) ? uint.Parse(item.Name[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture)
                : item.Name.Length > 0 ? EngineHash.Id32(item.Name) : throw new InvalidDataException($"{at}.colours: a parameter is 0x<8 hex digits> or a name.")]
                = Colour(item.Value, $"{at}.colours");
        if (colours.Count == 0) throw new InvalidDataException($"{at}: colours is empty.");
        return colours;
    }

    static ResourceEdits.LutRecolour? ReadLut(JsonElement e, string at)
    {
        if (!e.TryGetProperty("lut", out var lutSpec)) return null;
        Fields(lutSpec, $"{at}.lut", "zonesFrom", "columns", "rows");
        int? zonesFrom = lutSpec.TryGetProperty("zonesFrom", out var z) ? (z.ValueKind == JsonValueKind.Number && z.TryGetInt32(out var row) && row >= 0 ? row : throw new InvalidDataException($"{at}.lut: zonesFrom is a row number.")) : null;
        var columns = lutSpec.TryGetProperty("columns", out var cs) ? Cells(cs, $"{at}.lut.columns") : [];
        var rows = new Dictionary<int, IReadOnlyDictionary<int, double[]>>();
        if (lutSpec.TryGetProperty("rows", out var rs))
            foreach (var item in Object(rs, $"{at}.lut.rows")) rows[Index(item.Name, $"{at}.lut.rows")] = Cells(item.Value, $"{at}.lut.rows");
        return new(zonesFrom, columns, rows);
    }

    static MeshFile? ReadMesh(JsonElement e, string at, ulong type, string? folder, ISet<string> inputs)
    {
        if (!e.TryGetProperty("mesh", out var meshSpec)) return null;
        if (type != ResourceTypes.Unit) throw new InvalidDataException($"{at}: mesh is for a unit copy.");
        Fields(meshSpec, $"{at}.mesh", "obj", "scale", "yUp", "unitSpace");
        var obj = Text(meshSpec, "obj", $"{at}.mesh").Replace('\\', '/');
        if (Path.IsPathRooted(obj) || obj.Split('/').Any(part => part is "" or "." or "..") || !obj.EndsWith(".obj", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{at}.mesh: obj is an .obj file in the mod folder, such as \"models/cube.obj\".");
        if (folder != null && !File.Exists(Path.Combine(folder, obj))) throw new InvalidDataException($"{at}.mesh: {obj} is missing.");
        var scale = meshSpec.TryGetProperty("scale", out var sc) ? (sc.ValueKind == JsonValueKind.Number && sc.GetDouble() is > 0 and < 1000 and var v ? v : throw new InvalidDataException($"{at}.mesh: scale is a positive number.")) : 1.0;
        var yUp = !meshSpec.TryGetProperty("yUp", out var up) || (up.ValueKind is JsonValueKind.True or JsonValueKind.False ? up.GetBoolean() : throw new InvalidDataException($"{at}.mesh: yUp is true or false."));
        var unitSpace = meshSpec.TryGetProperty("unitSpace", out var us) && (us.ValueKind is JsonValueKind.True or JsonValueKind.False ? us.GetBoolean() : throw new InvalidDataException($"{at}.mesh: unitSpace is true or false."));
        inputs.Add(obj);
        return new(obj, scale, yUp, unitSpace);
    }

    // "source": "game" (the default), "steam", or {"build": "<depot>:<manifest>"} / {"build": "yyyy-MM-dd"} (the build of
    // that day, from the depot history HellForge ships): from Steam's install, or the past build it names.
    static (bool Steam, string? Build) Source(JsonElement e, string at)
    {
        if (!e.TryGetProperty("source", out var source)) return (false, null);
        if (source.ValueKind == JsonValueKind.Object)
        {
            Fields(source, $"{at}.source", "build");
            return (false, PastBuild(Text(source, "build", $"{at}.source"), $"{at}.source"));
        }
        return Text(e, "source", at) switch
        {
            "game" => (false, null),
            "steam" => (true, null),
            _ => throw new InvalidDataException($"{at}: source is \"game\" (the game copy, the default), \"steam\" (the game as Steam has it installed) or {{\"build\": ...}} (a past build)."),
        };
    }

    // A past build by its data manifest ("553853:<manifest>") or by day ("2024-03-01": the manifest Steam published last on
    // or before that day, UTC), as its label.
    static string PastBuild(string text, string at)
    {
        var history = AssetMigration.DepotHistory.Embedded(AssetMigration.GameBuilds.DataDepot);
        if (DateTime.TryParseExact(text, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out var day))
            return history.Where(h => h.Time < day.AddDays(1) && h.Branch == null).MaxBy(h => h.Time) is { } h
                ? AssetMigration.GameBuilds.Label(AssetMigration.GameBuilds.DataDepot, h.Manifest.ToString())
                : throw new InvalidDataException($"{at}: no build of the game is older than {text}.");
        var parts = text.Split(':');
        if (parts.Length == 2 && parts[0] == AssetMigration.GameBuilds.DataDepot.ToString() && ulong.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out var manifest) &&
            history.Any(h => h.Manifest == manifest))
            return text;
        throw new InvalidDataException($"{at}: build is a day (\"2024-03-01\") or a data manifest of the game (\"553853:<manifest>\", as an asset report names it).");
    }

    static Dictionary<int, double[]> Cells(JsonElement e, string at) =>
        Object(e, at).ToDictionary(item => Index(item.Name, at), item => LutCell(item.Value, at));

    // A lookup texture's cell: a colour, or [r, g, b, a] to set all four of its 16-bit floats. The fourth value and
    // negative ones are data the shader reads (such as column 21's camouflage layer, or -1 for none), so any value a
    // half float holds is taken.
    static double[] LutCell(JsonElement e, string at)
    {
        if (e.ValueKind == JsonValueKind.String) return Colour(e, at);
        if (e.ValueKind != JsonValueKind.Array || e.GetArrayLength() is not (3 or 4) || !e.EnumerateArray().All(v => v.ValueKind == JsonValueKind.Number))
            throw new InvalidDataException($"{at}: a cell is [r, g, b], [r, g, b, a] or \"#RRGGBB\".");
        var values = e.EnumerateArray().Select(v => v.GetDouble()).ToArray();
        return values.All(v => double.IsFinite(v) && Math.Abs(v) <= 65504) ? values
            : throw new InvalidDataException($"{at}: a cell's values are numbers from -65504 to 65504.");
    }

    static int Index(string text, string at) =>
        int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var index) && index < 256 ? index
            : throw new InvalidDataException($"{at}: {text} is not a row or column number.");

    // A resource or reference: 0x<hash> or its name.
    static ulong Id(JsonElement e, string at)
    {
        var text = e.ValueKind == JsonValueKind.String ? e.GetString()! : "";
        if (Hash64().IsMatch(text)) return ulong.Parse(text[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture);
        if (text.Length == 0 || text.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{at}: a resource is 0x<up to 16 hex digits> or its name.");
        return EngineHash.Murmur64A(Encoding.UTF8.GetBytes(text));
    }

    // An edit in place: shader stages, each pinned by the game container's digest, and bytes outside the stages, each
    // pinned by the game's own bytes there, so another game build or a wrong offset is refused before anything is written.
    static EditResource ReadEdit(JsonElement e, string at, string? folder, ISet<string> inputs)
    {
        Fields(e, at, "type", "edit", "gpu", "stages", "bytes", "layers", "slots", "source");
        var mod = EditSource(e, at);
        if (e.TryGetProperty("layers", out var layerSpec)) return ReadLayers(e, layerSpec, at, folder, inputs) with { Mod = mod };
        if (e.TryGetProperty("slots", out var slotSpec)) return ReadSlots(e, slotSpec, at) with { Mod = mod };
        var stages = e.TryGetProperty("stages", out _) ? ReadStages(e, at) : [];
        var bytes = e.TryGetProperty("bytes", out _) ? ReadBytes(e, at) : [];
        if (stages.Count == 0 && bytes.Count == 0) throw new InvalidDataException($"{at}: an edit needs stages or bytes.");
        return new EditResource(at, Type(e, at), Id(Property(e, "edit", at), at), stages, bytes, e.TryGetProperty("gpu", out var gpu) ? ReadGpuPin(gpu, $"{at}.gpu") : null) { Mod = mod };
    }

    // An edit's "source": {"mod": "<id>"}, another mod whose own patch files ship the resource; without it, the game's.
    static string? EditSource(JsonElement e, string at)
    {
        if (!e.TryGetProperty("source", out var source)) return null;
        if (source.ValueKind != JsonValueKind.Object) throw new InvalidDataException($"{at}: an edit's source is {{\"mod\": \"<mod id>\"}}, another mod that ships the resource.");
        Fields(source, $"{at}.source", "mod");
        var id = Text(source, "mod", $"{at}.source");
        return ModCatalog.IsModId(id) ? id : throw new InvalidDataException($"{at}.source: mod is a mod's id, such as \"author.mod-name\".");
    }

    // "layers": PNGs in the mod folder added after a game array texture's own layers (TextureImage.AppendLayers).
    static EditResource ReadLayers(JsonElement e, JsonElement layerSpec, string at, string? folder, ISet<string> inputs)
    {
        if (e.TryGetProperty("stages", out _) || e.TryGetProperty("bytes", out _) || e.TryGetProperty("gpu", out _))
            throw new InvalidDataException($"{at}: layers is an edit of its own, without stages, bytes or gpu.");
        if (Type(e, at) != ResourceTypes.Texture) throw new InvalidDataException($"{at}: layers is for a texture edit.");
        var pngs = (layerSpec.ValueKind == JsonValueKind.Array ? layerSpec.EnumerateArray().ToList() : [])
            .Select(p => p.ValueKind == JsonValueKind.String ? p.GetString()!.Replace('\\', '/') : "").ToList();
        if (pngs.Count == 0 || pngs.Any(p => !InModFolder(p) || !p.EndsWith(".png", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"{at}: layers is a list of .png files in the mod folder, one per added layer.");
        foreach (var png in pngs)
        {
            if (folder != null && !File.Exists(Path.Combine(folder, png))) throw new InvalidDataException($"{at}: {png} is missing.");
            inputs.Add(png);
        }
        return new EditResource(at, ResourceTypes.Texture, Id(Property(e, "edit", at), at), [], [], null, pngs);
    }

    // "slots": {from: to}, each a material slot by name or 0x<8 hex digits>.
    static EditResource ReadSlots(JsonElement e, JsonElement slotSpec, string at)
    {
        if (e.TryGetProperty("stages", out _) || e.TryGetProperty("bytes", out _) || e.TryGetProperty("gpu", out _))
            throw new InvalidDataException($"{at}: slots is an edit of its own, without stages, bytes or gpu.");
        if (Type(e, at) != ResourceTypes.Unit) throw new InvalidDataException($"{at}: slots is for a unit edit.");
        var slots = new Dictionary<uint, uint>();
        foreach (var item in Object(slotSpec, $"{at}.slots"))
        {
            var to = item.Value.ValueKind == JsonValueKind.String ? item.Value.GetString()! : "";
            if (!slots.TryAdd(Slot(item.Name, $"{at}.slots"), Slot(to, $"{at}.slots.{item.Name}")))
                throw new InvalidDataException($"{at}.slots: {item.Name} is listed twice.");
        }
        if (slots.Count == 0) throw new InvalidDataException($"{at}: slots is empty.");
        if (slots.Values.Distinct().Count() != slots.Count) throw new InvalidDataException($"{at}: two slots take one id.");
        return new EditResource(at, ResourceTypes.Unit, Id(Property(e, "edit", at), at), [], [], null, Slots: slots);
    }

    static uint Slot(string text, string at) =>
        Hash32().IsMatch(text) ? uint.Parse(text[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture)
            : text.Length > 0 && !text.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? EngineHash.Id32(text)
            : throw new InvalidDataException($"{at}: a slot is 0x<8 hex digits> or a name.");

    // "gpu": { "size", "sha256" }: the whole GPU part as the spec was written for. Offsets that are right on one build can
    // land in a moved table on the next, where each expect alone may still match.
    static GpuPin ReadGpuPin(JsonElement e, string at)
    {
        Fields(e, at, "size", "sha256");
        int? size = e.TryGetProperty("size", out var s) ? (s.ValueKind == JsonValueKind.Number && s.TryGetInt32(out var n) && n > 0 ? n : throw new InvalidDataException($"{at}: size is the GPU part's length in bytes.")) : null;
        byte[]? sha = e.TryGetProperty("sha256", out _) ? HexBytes(Text(e, "sha256", at), $"{at}.sha256") : null;
        if (sha != null && sha.Length != 32) throw new InvalidDataException($"{at}: sha256 is the GPU part's SHA-256 (64 hex digits).");
        if (size == null && sha == null) throw new InvalidDataException($"{at}: pin size, sha256 or both.");
        return new(size, sha);
    }

    static List<StageEdit> ReadStages(JsonElement e, string at)
    {
        var stages = new List<StageEdit>();
        var s = 0;
        foreach (var stage in Items(e, "stages", at))
        {
            var where = $"{at}.stages[{s++}]";
            Fields(stage, where, "at", "digest", "set");
            var digest = HexBytes(Text(stage, "digest", where), $"{where}.digest");
            if (digest.Length != 16) throw new InvalidDataException($"{where}: digest is the game container's 16-byte digest (32 hex digits, bytes 4..19).");
            var set = Object(Property(stage, "set", where), $"{where}.set").Select(item => (Offset(item.Name, $"{where}.set"),
                HexBytes(item.Value.ValueKind == JsonValueKind.String ? item.Value.GetString()! : "", $"{where}.set"))).OrderBy(x => x.Item1).ToList();
            if (set.Count == 0) throw new InvalidDataException($"{where}: set changes nothing.");
            for (var i = 1; i < set.Count; i++)
                if (set[i - 1].Item1 + set[i - 1].Item2.Length > set[i].Item1) throw new InvalidDataException($"{where}: set writes 0x{set[i].Item1:X} twice.");
            stages.Add(new(Offset(Text(stage, "at", where), where), digest, set));
        }
        if (stages.Count == 0) throw new InvalidDataException($"{at}: stages lists nothing.");
        if (stages.Select(x => x.At).Distinct().Count() != stages.Count) throw new InvalidDataException($"{at}: a stage is listed twice.");
        return stages;
    }

    // "bytes": [{ "at", "expect", "set" }]: expect is what the game has there, set the same number of bytes in its place.
    static List<BytesEdit> ReadBytes(JsonElement e, string at)
    {
        var bytes = new List<BytesEdit>();
        var b = 0;
        foreach (var item in Items(e, "bytes", at))
        {
            var where = $"{at}.bytes[{b++}]";
            Fields(item, where, "at", "expect", "set");
            var expect = HexBytes(Text(item, "expect", where), $"{where}.expect");
            var set = HexBytes(Text(item, "set", where), $"{where}.set");
            if (expect.Length != set.Length) throw new InvalidDataException($"{where}: expect has {expect.Length} bytes and set {set.Length}: they must be as long.");
            bytes.Add(new(Offset(Text(item, "at", where), where), expect, set));
        }
        if (bytes.Count == 0) throw new InvalidDataException($"{at}: bytes lists nothing.");
        var sorted = bytes.Select((x, i) => (x.At, x.Set.Length, Index: i)).OrderBy(x => x.At).ToList();
        for (var i = 1; i < sorted.Count; i++)
            if (sorted[i - 1].At + sorted[i - 1].Length > sorted[i].At)
                throw new InvalidDataException($"{at}: bytes[{sorted[i - 1].Index}] and bytes[{sorted[i].Index}] both write 0x{sorted[i].At:X}.");
        return bytes;
    }

    static byte[] HexBytes(string text, string at) =>
        text.Length > 0 && text.Length % 2 == 0 && text.All(Uri.IsHexDigit) ? Convert.FromHexString(text)
            : throw new InvalidDataException($"{at}: {(text.Length > 40 ? text[..40] + "..." : text)} is not bytes as hex digits, such as \"0B000032\".");

    static ulong Type(JsonElement e, string at)
    {
        var text = Text(e, "type", at);
        return Hash64().IsMatch(text) ? ulong.Parse(text[2..], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture)
            : text.Length is > 0 and <= 64 ? ResourceTypes.Hash(text) : throw new InvalidDataException($"{at}: type is a name such as \"material\" or 0x<hash>.");
    }

    // A mod's own resource name: a path, prefixed with the author and mod (you/your_mod/...).
    static string Name(JsonElement e, string at)
    {
        var name = Text(e, "name", at);
        return name.Length <= 200 && ResourceName().IsMatch(name) ? name
            : throw new InvalidDataException($"{at}: name is the mod's own resource path, such as \"you/your_mod/rifle\".");
    }

    // An RGB colour: [r, g, b] (as the game stores it) or "#RRGGBB" (0..1).
    static double[] Colour(JsonElement e, string at)
    {
        if (e.ValueKind == JsonValueKind.String && HexColour().IsMatch(e.GetString()!))
            return [.. Enumerable.Range(0, 3).Select(c => int.Parse(e.GetString()!.AsSpan(1 + 2 * c, 2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture) / 255.0)];
        if (e.ValueKind == JsonValueKind.Array && e.GetArrayLength() == 3 && e.EnumerateArray().All(v => v.ValueKind == JsonValueKind.Number))
        {
            var rgb = e.EnumerateArray().Select(v => v.GetDouble()).ToArray();
            if (rgb.All(v => double.IsFinite(v) && v is >= 0 and <= 1024)) return rgb;
        }
        throw new InvalidDataException($"{at}: a colour is [r, g, b] or \"#RRGGBB\".");
    }

    static int Offset(string text, string at) =>
        text.StartsWith("0x", StringComparison.Ordinal) && int.TryParse(text.AsSpan(2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var offset) && offset >= 0
            ? offset : throw new InvalidDataException($"{at}: {text} is not an offset such as \"0x2E44\".");

    static void Fields(JsonElement e, string at, params string[] allowed)
    {
        if (e.ValueKind != JsonValueKind.Object) throw new InvalidDataException($"{at}: expected an object.");
        foreach (var property in e.EnumerateObject())
            if (!allowed.Contains(property.Name)) throw new InvalidDataException($"{(at.Length > 0 ? at + ": " : "")}unknown field {property.Name}.");
    }

    static JsonElement Property(JsonElement e, string name, string at) =>
        e.TryGetProperty(name, out var value) ? value : throw new InvalidDataException($"{at}: {name} is required.");

    static string Text(JsonElement e, string name, string at) =>
        Property(e, name, at) is { ValueKind: JsonValueKind.String } value ? value.GetString()! : throw new InvalidDataException($"{at}: {name} must be text.");

    static IEnumerable<JsonElement> Items(JsonElement e, string name, string at) =>
        Property(e, name, at) is { ValueKind: JsonValueKind.Array } value ? value.EnumerateArray() : throw new InvalidDataException($"{(at.Length > 0 ? at + ": " : "")}{name} must be a list.");

    static IEnumerable<JsonProperty> Object(JsonElement e, string at) =>
        e.ValueKind == JsonValueKind.Object ? e.EnumerateObject() : throw new InvalidDataException($"{at}: expected an object.");
}
