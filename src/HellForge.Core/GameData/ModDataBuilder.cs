using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace HellForge.Core.GameData;

// Builds a mod's data spec (DataSpecs) from the game's own data into patch files, in the game's mod format:
// <archive>.patch_<n> with its .gpu_resources and, when a resource has one, .stream. Each patch of the spec becomes one
// archive written for every bundle it names (n counts that bundle's earlier patches in the spec). Every resource the spec
// names is looked up first and all missing ones are reported together; nothing is written then.
public static class ModDataBuilder
{
    // Part of the cache key and the modlist digest: raise it whenever the same spec would build different bytes.
    // 2: a unit copy takes its base's physics under its own name; 3: and the physics names that unit inside it too;
    // 4: material colours land where the values are (no 16-byte rounding), and resources can come from Steam's install
    // (a spec without a past build's resources builds the same bytes as with 4, so the version stays)
    public const int Version = 4;

    // Where a physics resource names its unit (after the type hash at +0): the havok layer files physics by the name at
    // +0x08, not the archive's, and a unit finds its bodies by its own name there (exe 0x7EDE60, 0x788E90); +0x38 and
    // +0x40 repeat it. Every one of the game's 4821 physics resources is laid out so.
    static readonly int[] PhysicsNames = [0x08, 0x38, 0x40];

    // A spec's patches of another mod's resources (DataPatch.Mod) are written under <output>/after/<that mod's id>/, which
    // staging places right after that mod's own patches. Such a patch is left out, with a line in notes, when that mod is
    // not among mods or no longer ships what it edits the way the edit expects; the rest of the spec still builds.
    public const string AfterFolder = "after";

    public static List<string> Build(DataSpec spec, string modFolder, GameDataReader game, string output, GameDataReader? steam = null,
        IReadOnlyDictionary<string, ModPatches>? mods = null, List<string>? notes = null)
    {
        if (spec.Patches.Any(p => p.Resources.Any(r => r is ShaderResource))) spec = ShaderHosts.Current.Expand(spec);
        if (spec.UsesSteam && steam == null) throw new InvalidDataException("it takes resources from HELLDIVERS 2 as Steam has it installed, and Steam's copy was not found.");
        var (found, foundSteam) = FindSources(spec, game, steam);
        var past = PastSources(spec, modFolder, game);
        var read = new Dictionary<(ResourceKey, string), ResourceParts>();
        var parents = new Dictionary<ulong, byte[]?>();
        // where a resource is read: the game copy ("game"), Steam's install ("steam") or a past build's label
        static string From(DataResource r) => r.Build ?? (r.Steam ? "steam" : "game");
        ResourceParts Read(ResourceKey key, string from)
        {
            if (read.TryGetValue((key, from), out var parts)) return parts;
            parts = from switch { "game" => game.Read(found[key]), "steam" => steam!.Read(foundSteam[key]), _ => past[(from, key)]! };
            if (from != "game" && key.Type == ResourceTypes.Material) parts = InGameLayout(key, parts);
            return read[(key, from)] = parts;
        }
        // A material from Steam's newer build, in the layout of its shader as the game copy has it (the shader's parameters
        // can change between builds); a material whose shader the game copy lacks stays as it is.
        ResourceParts InGameLayout(ResourceKey key, ResourceParts parts)
        {
            if (parts.Main.Length < 0x20 || BitConverter.ToUInt64(parts.Main, 0x18) is not (not 0 and var parent)) return parts;
            if (!parents.TryGetValue(parent, out var shader))
            {
                var at = game.Find([new(ResourceTypes.Material, parent)]);
                parents[parent] = shader = at.Count == 1 ? game.Read(at.Values.First()).Main : null;
            }
            if (shader == null) return parts;
            try { return parts with { Main = ResourceEdits.MaterialInLayout(parts.Main, shader) }; }
            catch (InvalidDataException error) { throw new InvalidDataException($"{key} (Steam): {error.Message}"); }
        }
        bool Has(ResourceKey key, string from) => from switch { "game" => found.ContainsKey(key), "steam" => foundSteam.ContainsKey(key), _ => past.GetValueOrDefault((from, key)) != null };

        // A patch's resources: its includes, icons and copies, each key once.
        Dictionary<ResourceKey, ResourceParts> PatchResources(DataPatch patch, HashSet<ResourceKey> added)
        {
            var resources = new Dictionary<ResourceKey, ResourceParts>();
            foreach (var resource in patch.Resources)
                switch (resource)
                {
                    case IncludeResources include:
                        foreach (var id in include.Ids) AddResource(resources, include.Where, new(include.Type, id), Read(new(include.Type, id), From(include)));
                        break;
                    case IconResource icon:
                        foreach (var (key, parts) in IconImage.Family(File.ReadAllBytes(Path.Combine(modFolder, icon.Png)), Hash(icon.Name), icon.Prepare))
                        {
                            AddResource(resources, icon.Where, key, parts);
                            added.Add(key);
                        }
                        break;
                    case TextureResource texture:
                        AddTexture(resources, texture, added);
                        break;
                    case CopyResource copy:
                        AddCopy(resources, copy, added);
                        break;
                    case ModelResource model:
                        AddModel(resources, model, added);
                        break;
                    case SoundsResource sounds:
                        AddSounds(resources, sounds, added);
                        break;
                    case EditResource edit:
                        AddEdit(resources, edit);
                        break;
                }
            foreach (var animations in patch.Resources.OfType<AnimationsResource>())
                AddAnimations(resources, animations, added);
            return resources;
        }
        // A game resource under its own key, so the patch takes its place; not in `added`: standing for the game's is its purpose.
        void AddEdit(Dictionary<ResourceKey, ResourceParts> resources, EditResource edit) =>
            AddResource(resources, edit.Where, new(edit.Type, edit.Id), Edited(edit, Read(new(edit.Type, edit.Id), From(edit)), modFolder));
        // A unit copy's own animations: its bones and state machine under the unit's name, its clips beside it, and the
        // unit pointed at them (header +0x08 bones, +0x20 state machine).
        void AddAnimations(Dictionary<ResourceKey, ResourceParts> resources, AnimationsResource a, HashSet<ResourceKey> added)
        {
            var name = Hash(a.Unit);
            var unitKey = new ResourceKey(ResourceTypes.Unit, name);
            if (!resources.TryGetValue(unitKey, out var unit))
                throw new InvalidDataException($"{a.Where}: unit {a.Unit} is not a unit copy in this patch; copy a unit under that name first.");
            AnimationSet.Built set;
            try { set = AnimationSet.Build(File.ReadAllText(Path.Combine(modFolder, a.File)), a.Unit, AnimationSet.UnitJoints(unit.Main)); }
            catch (Exception error) when (error is InvalidDataException or System.Text.Json.JsonException) { throw new InvalidDataException($"{a.Where} ({a.File}): {error.Message}"); }
            var main = unit.Main.ToArray();
            BitConverter.TryWriteBytes(main.AsSpan(0x08), name);
            BitConverter.TryWriteBytes(main.AsSpan(0x20), name);
            resources[unitKey] = unit with { Main = main };
            void Add(ResourceKey key, byte[] data)
            {
                AddResource(resources, a.Where, key, new(data, [], []));
                added.Add(key);
            }
            Add(new(ResourceTypes.Bones, name), set.Bones);
            Add(new(ResourceTypes.StateMachine, name), set.Machine);
            foreach (var (clip, data) in set.Clips) Add(new(ResourceTypes.Animation, Hash(AnimationSet.ClipName(a.Unit, clip))), data);
        }

        // A copy under its own name, edited, and a unit copy's physics under that name too.
        void AddCopy(Dictionary<ResourceKey, ResourceParts> resources, CopyResource copy, HashSet<ResourceKey> added)
        {
            var copied = new ResourceKey(copy.Type, Hash(copy.Name));
            try { AddResource(resources, copy.Where, copied, Edit(copy, Read(new(copy.Type, copy.From), From(copy)), modFolder)); }
            catch (InvalidDataException error) when (!error.Message.StartsWith(copy.Where, StringComparison.Ordinal))
            {
                throw new InvalidDataException($"{copy.Where} ({ResourceTypes.Describe(copy.Type)} 0x{copy.From:X16}): {error.Message}");
            }
            added.Add(copied);
            var physics = new ResourceKey(ResourceTypes.Physics, copy.From);
            if (copy.Type == ResourceTypes.Unit && Has(physics, From(copy)))
            {
                var named = new ResourceKey(ResourceTypes.Physics, copied.Name);
                AddResource(resources, copy.Where, named, RenamePhysics(Read(physics, From(copy)), copy.From, copied.Name));
                added.Add(named);
            }
        }

        void AddTexture(Dictionary<ResourceKey, ResourceParts> resources, TextureResource texture, HashSet<ResourceKey> added)
        {
            var key = new ResourceKey(ResourceTypes.Texture, Hash(texture.Name));
            ResourceParts parts;
            try { parts = TextureImage.Build([.. texture.Pngs.Select(p => File.ReadAllBytes(Path.Combine(modFolder, p)))], texture.Format, texture.Category); }
            catch (InvalidDataException error) { throw new InvalidDataException($"{texture.Where}: {error.Message}"); }
            AddResource(resources, texture.Where, key, parts);
            added.Add(key);
        }

        // A sound bank and its dependency resource under the bank's name; its mixer comes from the player's game bank.
        void AddSounds(Dictionary<ResourceKey, ResourceParts> resources, SoundsResource sounds, HashSet<ResourceKey> added)
        {
            var mixerBank = Read(new(ResourceTypes.WwiseBank, sounds.MixerBank), "game").Main;
            (byte[] Bank, byte[] Dependency) built;
            try { built = SoundBank.Build(sounds.Name, [.. sounds.Sounds.Select(s => new SoundBank.Sound(s.Event, File.ReadAllBytes(Path.Combine(modFolder, s.Wav)), s.Gain))], mixerBank, sounds.Mixer); }
            catch (InvalidDataException error) { throw new InvalidDataException($"{sounds.Where}: {error.Message}"); }
            foreach (var (type, data) in new[] { (ResourceTypes.WwiseBank, built.Bank), (ResourceTypes.WwiseDependency, built.Dependency) })
            {
                var key = new ResourceKey(type, Hash(sounds.Name));
                AddResource(resources, sounds.Where, key, new(data, [], []));
                added.Add(key);
            }
        }

        // A unit written from the mod's glTF model, and the physics of the game unit it names under its name.
        void AddModel(Dictionary<ResourceKey, ResourceParts> resources, ModelResource model, HashSet<ResourceKey> added)
        {
            var key = new ResourceKey(ResourceTypes.Unit, Hash(model.Name));
            AddResource(resources, model.Where, key, BuildModel(model, modFolder, model.AnimationsFrom is { } of ? (Read(new(ResourceTypes.Unit, of), "game").Main, Read(new(ResourceTypes.Hash("bones"), of), "game").Main) : null));
            added.Add(key);
            if (model.Physics is not { } from) return;
            var physics = new ResourceKey(ResourceTypes.Physics, from);
            if (!Has(physics, "game")) throw new InvalidDataException($"{model.Where}: unit 0x{from:X16} has no physics in the game data.");
            var named = new ResourceKey(ResourceTypes.Physics, key.Name);
            AddResource(resources, model.Where, named, RenamePhysics(Read(physics, "game"), from, key.Name));
            added.Add(named);
        }

        // A patch of another mod's resources, one archive for each bundle that mod ships any of them in; each resource only
        // where the mod ships it, edited from that copy.
        List<(IReadOnlyList<string> Archives, bool Whole, byte[] Archive, byte[] Gpu, byte[] Stream)> ModPatch(DataPatch patch, ModPatches source)
        {
            var bundles = new SortedDictionary<string, Dictionary<ResourceKey, ResourceParts>>(StringComparer.Ordinal);
            foreach (var edit in patch.Resources.Cast<EditResource>())
            {
                var key = new ResourceKey(edit.Type, edit.Id);
                var copies = source.Find(key);
                if (copies.Count == 0) throw new InvalidDataException($"{edit.Where}: {source.Id} does not ship {key}.");
                foreach (var (bundle, parts) in copies)
                {
                    if (!bundles.TryGetValue(bundle, out var resources)) bundles[bundle] = resources = [];
                    AddResource(resources, edit.Where, key, Edited(edit, parts, modFolder));
                }
            }
            return [.. bundles.Select(b =>
            {
                var (archive, gpu, stream) = ResourceArchive.Write(b.Value);
                return ((IReadOnlyList<string>)[b.Key], false, archive, gpu, stream);
            })];
        }

        var after = new Dictionary<string, List<(IReadOnlyList<string> Archives, bool Whole, byte[] Archive, byte[] Gpu, byte[] Stream)>>(StringComparer.Ordinal);
        // Left out whole, with the reason in notes, when it cannot be built: the rest of the spec does not wait on another mod.
        void AddModPatch(int p, DataPatch patch, string id)
        {
            if (mods?.GetValueOrDefault(id) is not { } source) { notes?.Add($"patches[{p}] is left out: {id} is not enabled."); return; }
            try
            {
                var archives = ModPatch(patch, source);
                if (!after.TryGetValue(id, out var list)) after[id] = list = [];
                list.AddRange(archives);
            }
            catch (Exception error) when (error is InvalidDataException or IOException) { notes?.Add($"patches[{p}] is left out: {error.Message}"); }
        }

        var built = new List<(IReadOnlyList<string> Archives, bool Whole, byte[] Archive, byte[] Gpu, byte[] Stream)>();
        var added = new HashSet<ResourceKey>();
        for (var p = 0; p < spec.Patches.Count; p++)
        {
            var patch = spec.Patches[p];
            if (patch.Mod is { } id) { AddModPatch(p, patch, id); continue; }
            var (archive, gpu, stream) = ResourceArchive.Write(PatchResources(patch, added));
            built.Add((patch.Package is { } package ? [PackageFile(package)] : patch.Archives, patch.Package != null, archive, gpu, stream));
        }
        var shipped = spec.Patches.Select(p => p.Package).OfType<ModDataPackage>().Where(p => game.HasArchive(PackageFile(p))).Select(p => p.Name).ToList();
        if (shipped.Count > 0) throw new InvalidDataException("these packages' ids are archives of the game; name them otherwise: " + string.Join(", ", shipped) + ".");
        // What a mod adds has a name of its own: a copy or icon may not stand in for one of the game's resources.
        var taken = game.Find(added).Keys.Select(k => k.ToString()).Order(StringComparer.Ordinal).ToList();
        if (taken.Count > 0) throw new InvalidDataException("these names are the game's own resources; give them names of the mod's: " + string.Join(", ", taken) + ".");
        var files = WriteFiles(output, built);
        foreach (var (id, archives) in after)
            files.AddRange(WriteFiles(Path.Combine(output, AfterFolder, id), archives).Select(f => $"{AfterFolder}/{id}/{f}"));
        return files;
    }

    // An edit applied to the resource it edits (the game's, or another mod's copy).
    static ResourceParts Edited(EditResource edit, ResourceParts source, string modFolder)
    {
        if (edit.Layers != null)
        {
            try { return TextureImage.AppendLayers(source, [.. edit.Layers.Select(p => File.ReadAllBytes(Path.Combine(modFolder, p)))]); }
            catch (InvalidDataException error) { throw new InvalidDataException($"{edit.Where} (texture 0x{edit.Id:X16}): {error.Message}"); }
        }
        if (edit.Slots != null)
        {
            try { return source with { Main = UnitSlots.Rename(source.Main, edit.Slots) }; }
            catch (InvalidDataException error) { throw new InvalidDataException($"{edit.Where} (unit 0x{edit.Id:X16}): {error.Message}"); }
        }
        try { return source with { Gpu = ShaderSplice.EditBytes(ShaderSplice.EditStages(ShaderSplice.Pinned(source.Gpu, edit.Gpu), edit.Stages), edit.Bytes) }; }
        catch (InvalidDataException error) when (!error.Message.StartsWith(edit.Where, StringComparison.Ordinal))
        {
            throw new InvalidDataException($"{edit.Where} ({ResourceTypes.Describe(edit.Type)} 0x{edit.Id:X16}): {error.Message}");
        }
    }

    // Where each resource the spec reads is, in the game copy and in Steam's install. Every missing one is reported
    // together; nothing is read until all are found.
    static (Dictionary<ResourceKey, GameDataReader.Location> Game, Dictionary<ResourceKey, GameDataReader.Location> Steam) FindSources(DataSpec spec,
        GameDataReader game, GameDataReader? steam)
    {
        HashSet<ResourceKey> Sources(bool fromSteam) => spec.Patches.SelectMany(p => p.Resources).Where(r => r.Build == null && r.Mod == null && r.Steam == fromSteam).SelectMany(r => r switch
        {
            // a unit copy's physics too, if it has one: the engine finds a unit's physics by the unit's name (its header names
            // its bones and state machine), so a copy without it gets a default body (a sentry: a huge box, and no aim)
            CopyResource copy => copy.Type == ResourceTypes.Unit ? [new ResourceKey(copy.Type, copy.From), new ResourceKey(ResourceTypes.Physics, copy.From)]
                : [new ResourceKey(copy.Type, copy.From)],
            IncludeResources include => include.Ids.Select(id => new ResourceKey(include.Type, id)),
            ModelResource model => ModelSources(model),
            SoundsResource sounds => [new ResourceKey(ResourceTypes.WwiseBank, sounds.MixerBank)],
            EditResource edit => [new ResourceKey(edit.Type, edit.Id)],
            _ => []
        }).ToHashSet();
        var gameSources = Sources(false);
        var steamSources = Sources(true);
        var found = game.Find(gameSources);
        var foundSteam = steam?.Find(steamSources) ?? [];
        var missing = gameSources.Where(k => !found.ContainsKey(k) && k.Type != ResourceTypes.Physics).Select(k => k.ToString())
            .Concat(steamSources.Where(k => !foundSteam.ContainsKey(k) && k.Type != ResourceTypes.Physics).Select(k => $"{k} (Steam)"))
            .Order(StringComparer.Ordinal).ToList();
        if (missing.Count > 0) throw new InvalidDataException("not in the game data: " + string.Join(", ", missing) + ".");
        // An include from Steam stands under its own name, so it may not replace a resource the game copy has (that one's
        // bytes can differ between the builds): such a resource is included from the game.
        var steamIncludes = spec.Patches.SelectMany(p => p.Resources).OfType<IncludeResources>().Where(i => i.Steam)
            .SelectMany(i => i.Ids.Select(id => new ResourceKey(i.Type, id)));
        var shadowed = game.Find(steamIncludes).Keys.Select(k => k.ToString()).Order(StringComparer.Ordinal).ToList();
        if (shadowed.Count > 0) throw new InvalidDataException("the game copy has these already; include them from the game, not Steam: " + string.Join(", ", shadowed) + ".");
        var archives = spec.Patches.SelectMany(p => p.Archives).Distinct().Where(a => !game.HasArchive(a)).ToList();
        if (archives.Count > 0) throw new InvalidDataException("the game has no archive " + string.Join(", ", archives) + ".");
        return (found, foundSteam);
    }

    // The resources the spec takes from past builds, from the mod's folder (BuildResources), by build and key: null for one
    // that build does not have (a unit's physics only; any other is reported missing). An include from a past build must
    // be new to the game copy, as one from Steam must.
    static Dictionary<(string Build, ResourceKey Key), ResourceParts?> PastSources(DataSpec spec, string modFolder, GameDataReader game)
    {
        var past = new Dictionary<(string, ResourceKey), ResourceParts?>();
        var missing = new List<string>();
        foreach (var (build, keys) in BuildResources.Wanted(spec))
            foreach (var key in keys)
            {
                var parts = BuildResources.Read(modFolder, build, key);
                past[(build, key)] = parts;
                if (parts == null && key.Type != ResourceTypes.Physics) missing.Add($"{key} (build {build})");
            }
        if (missing.Count > 0) throw new InvalidDataException("not in the build named: " + string.Join(", ", missing.Order(StringComparer.Ordinal)) + ".");
        var includes = spec.Patches.SelectMany(p => p.Resources).OfType<IncludeResources>().Where(i => i.Build != null)
            .SelectMany(i => i.Ids.Select(id => new ResourceKey(i.Type, id)));
        var shadowed = game.Find(includes).Keys.Select(k => k.ToString()).Order(StringComparer.Ordinal).ToList();
        if (shadowed.Count > 0) throw new InvalidDataException("the game copy has these already; include them from the game, not a past build: " + string.Join(", ", shadowed) + ".");
        return past;
    }

    // A resource into a patch; a key it has already must come with the same bytes.
    // What a model reads from the game: the physics it names (its absence is reported by the model) and the bones and
    // state machine of the unit whose animations it plays.
    static IEnumerable<ResourceKey> ModelSources(ModelResource model)
    {
        if (model.Physics is { } physics) yield return new(ResourceTypes.Physics, physics);
        if (model.AnimationsFrom is not { } of) yield break;
        yield return new(ResourceTypes.Unit, of);
        yield return new(ResourceTypes.Hash("bones"), of);
        yield return new(ResourceTypes.Hash("state_machine"), of);
    }

    // A model's unit; a mistake in the file is reported with the resource and the file.
    static ResourceParts BuildModel(ModelResource model, string modFolder, (byte[] Unit, byte[] Bones)? animated)
    {
        try
        {
            var dir = Path.GetDirectoryName(model.File) ?? "";
            var nodes = Gltf.Read(File.ReadAllBytes(Path.Combine(modFolder, model.File)), uri =>
                DataSpecs.InModFolder(Path.Combine(dir, uri).Replace('\\', '/')) ? File.ReadAllBytes(Path.Combine(modFolder, dir, uri)) : throw new InvalidDataException($"buffer {uri} is outside the mod folder."));
            // a game unit's animations: its bones and state machine are named after it (every unit's header points at its own)
            var animations = model.AnimationsFrom ?? 0;
            var unit = ModelUnit.Build(nodes, model.Materials, model.LodSizes, animations, animations);
            if (animated is { } a) ModelUnit.CheckAnimations(unit, a.Unit, a.Bones);
            var (main, gpu) = UnitWriter.Write(unit);
            return new(main, gpu, []);
        }
        catch (Exception error) when (error is InvalidDataException or System.Text.Json.JsonException or KeyNotFoundException or InvalidOperationException or FormatException
            or ArgumentOutOfRangeException or IndexOutOfRangeException or IOException)
        {
            throw new InvalidDataException($"{model.Where} ({model.File}): {error.Message}");
        }
    }

    static void AddResource(Dictionary<ResourceKey, ResourceParts> resources, string where, ResourceKey key, ResourceParts parts)
    {
        if (resources.TryGetValue(key, out var other) && !(other.Main.AsSpan().SequenceEqual(parts.Main)
            && other.Gpu.AsSpan().SequenceEqual(parts.Gpu) && other.Stream.AsSpan().SequenceEqual(parts.Stream)))
            throw new InvalidDataException($"{where}: the patch already has a different {key}.");
        resources[key] = parts;
    }

    // A package's archive: data/<its id>, as the game names its own loose archives.
    public static string PackageFile(ModDataPackage package) => package.Id.ToString("x16", System.Globalization.CultureInfo.InvariantCulture);

    // Each patch written for each archive it names, numbered per archive in the spec's order, and each package as its
    // whole archive: the file names.
    static List<string> WriteFiles(string output, List<(IReadOnlyList<string> Archives, bool Whole, byte[] Archive, byte[] Gpu, byte[] Stream)> built)
    {
        Directory.CreateDirectory(output);
        var files = new List<string>();
        var next = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (var (targets, whole, archive, gpu, stream) in built)
            foreach (var target in targets)
            {
                var name = whole ? target : $"{target}.patch_{next.GetValueOrDefault(target)}";
                next[target] = next.GetValueOrDefault(target) + 1;
                File.WriteAllBytes(Path.Combine(output, name), archive);
                File.WriteAllBytes(Path.Combine(output, name + ".gpu_resources"), gpu);
                files.AddRange([name, name + ".gpu_resources"]);
                if (stream.Length == 0 && !whole) continue; /* a package's archive always has one: the engine crashes when it cannot open it */
                File.WriteAllBytes(Path.Combine(output, name + ".stream"), stream);
                files.Add(name + ".stream");
            }
        return files;
    }

    // A unit's physics for its copy: the copy's name where the base's stands (a sentry with the base's name there gets no
    // bodies at all: no aim, and a default field for collision).
    static ResourceParts RenamePhysics(ResourceParts source, ulong from, ulong to)
    {
        var main = source.Main.ToArray();
        if (main.Length < 0x48 || BitConverter.ToUInt64(main, 0) != ResourceTypes.Physics || BitConverter.ToUInt64(main, 0x08) != from)
            throw new InvalidDataException($"the physics of 0x{from:X16} is not laid out as reviewed (type, then its unit's name).");
        foreach (var at in PhysicsNames)
            if (BitConverter.ToUInt64(main, at) == from) BitConverter.TryWriteBytes(main.AsSpan(at), to);
        return new(main, source.Gpu, source.Stream);
    }

    static ResourceParts Edit(CopyResource copy, ResourceParts source, string modFolder)
    {
        var main = source.Main.ToArray();
        var gpu = source.Gpu;
        foreach (var (offset, value) in copy.Expect)
            if ((long)offset + 8 > main.Length || BitConverter.ToUInt64(main, offset) != value)
                throw new InvalidDataException($"0x{offset:X} does not hold 0x{value:X16}: not the resource the spec was written for.");
        foreach (var replace in copy.Replace) ResourceEdits.Replace(main, replace.From, replace.To, replace.At);
        if (copy.Curves is { } curves) EditCurves(main, curves);
        if (copy.Colours != null) ResourceEdits.SetMaterialColours(main, copy.Colours);
        if (copy.Textures != null) ResourceEdits.SetMaterialTextures(main, copy.Textures);
        if (copy.Lut != null) gpu = ResourceEdits.RecolourLut(main, gpu, copy.Lut);
        if (copy.Shaders is { Count: > 0 } shaders)
        {
            foreach (var shader in shaders) shader.Host?.Check(gpu);
            gpu = ShaderSplice.ApplyAll(gpu, shaders.Select(s => (s.Offset, File.ReadAllBytes(Path.Combine(modFolder, s.Dxbc)), s.Dxbc)).ToList());
            ShaderSplice.RenameMaterial(gpu, Hash(copy.Name));
            ShaderSplice.RenameTemplates(gpu, Hash(copy.Name));
        }
        if (copy.Mesh is { } mesh)
        {
            if (source.Stream.Length != 0) throw new InvalidDataException("the model streams part of itself; HellForge cannot replace its mesh yet.");
            var (meshMain, meshGpu) = UnitMesh.Replace(main, gpu, UnitMesh.ReadObj(File.ReadAllText(Path.Combine(modFolder, mesh.Obj)), mesh.Scale, mesh.YUp), mesh.UnitSpace);
            return new(meshMain, meshGpu, source.Stream);
        }
        return new(main, gpu, source.Stream);
    }

    // The warm colour curve keys recoloured, as many as the spec says when it says.
    static void EditCurves(byte[] main, CurveEdit curves)
    {
        var changed = ResourceEdits.RecolourCurves(main, curves.Preset == DataSpecs.WarmToBlue ? ResourceEdits.WarmToBlue : ResourceEdits.TowardsColour(curves.Colour!));
        if (changed == 0 || (curves.Keys is { } keys && changed != keys))
            throw new InvalidDataException($"{changed} warm colour curve keys found{(curves.Keys is { } k ? $", {k} expected" : "")}.");
    }

    static ulong Hash(string name) => EngineHash.Murmur64A(Encoding.UTF8.GetBytes(name));
}

// Generated mod data for sessions: <installation>/temp/mod-data/<mod id>/<key>/, built from the installation's game copy
// when a session stages mods and reused while the key holds. The key covers the builder version, the supported game build,
// the game's bundles.nxa (which changes with any game data), the spec and its input files; a mod's older keys are removed
// when a new one is built. The cache is outside the mod folder, so it is never zipped or shared with the mod and never
// counted in the modlist code (the spec is, with the builder version; ModCatalog.Digest). A spec that edits other mods'
// resources keys on those mods' patch files too (ModPatches.Stamp), so their new versions build it again.
public static class ModDataCache
{
    const string Record = "hellforge-data-build.json";

    public static string Folder(InstallLayout install) => Path.Combine(install.Temp, "mod-data");

    // The mods with their generated data (GeneratedData), and why any could not be built; those are left out. loaded: the
    // session's mods whose own patches a spec may edit (by default mods); a patch of one not among them is left out.
    public static (List<ModManifest> Mods, List<string> Problems) Prepare(InstallLayout install, IReadOnlyList<ModManifest> mods, Action<string>? log = null,
        IReadOnlyList<ModManifest>? loaded = null)
    {
        var ready = new List<ModManifest>();
        var problems = new List<string>();
        GameDataReader? game = null;
        try
        {
            foreach (var mod in mods)
            {
                if (!mod.HasDataSpec) { ready.Add(mod); continue; }
                try
                {
                    var data = Ensure(install, mod, () => game ??= new GameDataReader(Path.Combine(install.Game, "data")), log, loaded ?? mods);
                    // the mod loads; only those patches stay out, and the Mods page says why
                    problems.AddRange(data.Notes.Select(n => $"{mod.Archive ?? Path.GetFileName(mod.Folder)}: {n}"));
                    ready.Add(mod with { GeneratedData = data.Folder });
                }
                catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException)
                {
                    problems.Add($"{mod.Archive ?? Path.GetFileName(mod.Folder)}: its data could not be built: {error.Message}");
                }
            }
        }
        finally { game?.Dispose(); }
        return (ready, problems);
    }

    // The folder of a mod's generated patches, built first when there is none for the current key. loaded: the mods whose
    // own patches the spec may edit; Notes: the patches left out, and why.
    public static (string Folder, IReadOnlyList<string> Files, bool Built, IReadOnlyList<string> Notes) Ensure(InstallLayout install, ModManifest mod, Func<GameDataReader> game,
        Action<string>? log = null, IReadOnlyList<ModManifest>? loaded = null)
    {
        var spec = DataSpecs.Load(mod.Folder) ?? throw new InvalidDataException($"{DataSpecs.FileName} is missing.");
        var steamData = spec.UsesSteam ? SteamData() : null;
        var sources = spec.Mods.Select(id => loaded?.FirstOrDefault(m => m.Id == id && m.Id != mod.Id)).OfType<ModManifest>().ToDictionary(m => m.Id, StringComparer.Ordinal);
        var key = Key(spec, mod.Folder, Path.Combine(install.Game, "data"), steamData, sources);
        var cache = Path.Combine(Folder(install), mod.Id);
        var target = Path.Combine(cache, key);
        if (File.Exists(Path.Combine(target, Record)))
        {
            var record = JsonSerializer.Deserialize<BuildRecord>(File.ReadAllText(Path.Combine(target, Record)), new JsonSerializerOptions { PropertyNameCaseInsensitive = true });
            return (target, record?.Files ?? [], false, record?.Notes ?? []);
        }
        log?.Invoke($"Building the data of {mod.Id} from the game data...");
        var staging = target + ".partial-" + Guid.NewGuid().ToString("N")[..8];
        try
        {
            using var steam = steamData == null ? null : new GameDataReader(steamData);
            var notes = new List<string>();
            var files = ModDataBuilder.Build(spec, mod.Folder, game(), staging, steam, sources.ToDictionary(s => s.Key, s => new ModPatches(s.Value), StringComparer.Ordinal), notes);
            foreach (var note in notes) log?.Invoke($"{mod.Id}: {note}");
            File.WriteAllText(Path.Combine(staging, Record), JsonSerializer.Serialize(new BuildRecord(ModDataBuilder.Version, key, mod.Id, files, notes),
                new JsonSerializerOptions { WriteIndented = true, PropertyNamingPolicy = JsonNamingPolicy.CamelCase }) + "\n");
            try { Directory.Move(staging, target); }
            catch (IOException) when (Directory.Exists(target)) { Directory.Delete(staging, recursive: true); }
            foreach (var stale in Directory.GetDirectories(cache).Where(d => !string.Equals(d, target, StringComparison.OrdinalIgnoreCase)))
                try { Directory.Delete(stale, recursive: true); }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            return (target, files, true, notes);
        }
        catch
        {
            try { if (Directory.Exists(staging)) Directory.Delete(staging, recursive: true); } catch (IOException) { }
            throw;
        }
    }

    // Steam's data folder, for a spec with resources from Steam; the build cannot be made without it.
    static string SteamData()
    {
        var steam = SteamLocator.FindGame() ?? throw new InvalidDataException("it takes resources from HELLDIVERS 2 in Steam, and Steam does not have the game installed.");
        return Path.Combine(steam.Report.Source, "data");
    }

    sealed record BuildRecord(int Builder, string Key, string Mod, List<string> Files, List<string>? Notes);

    public static string Key(DataSpec spec, string modFolder, string gameData, string? steamData = null, IReadOnlyDictionary<string, ModManifest>? sources = null)
    {
        var text = new StringBuilder();
        text.Append("builder ").Append(ModDataBuilder.Version).Append('\n');
        text.Append("build ").Append(SupportedBuild.Current.BuildId).Append('\n');
        text.Append("index ").Append(FileHash(Path.Combine(gameData, GameDataReader.IndexFile))).Append('\n');
        if (steamData != null) text.Append("steam index ").Append(FileHash(Path.Combine(steamData, GameDataReader.IndexFile))).Append('\n');
        text.Append("spec ").Append(FileHash(Path.Combine(modFolder, DataSpecs.FileName))).Append('\n');
        if (spec.Builds.Count > 0) text.Append(BuildResources.Stamp(modFolder, spec));
        foreach (var input in spec.Inputs) text.Append(input).Append(' ').Append(FileHash(Path.Combine(modFolder, input))).Append('\n');
        foreach (var id in spec.Mods)
            text.Append("mod ").Append(id).Append(' ').Append(sources?.GetValueOrDefault(id) is { } source ? ModPatches.Stamp(source) : "absent").Append('\n');
        return Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(text.ToString())))[..16];
    }

    static string FileHash(string path)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        return Convert.ToHexStringLower(SHA256.HashData(stream));
    }
}
