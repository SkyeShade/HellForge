using System.IO.Compression;
using HellForge.Core;
using HellForge.Core.GameData;

static class CosmeticPacksTests
{
    // A pack in the community's format: an option with sub-options, a plain option, and its folders of patches.
    static string Pack(string root, string name, string guid)
    {
        var folder = Directory.CreateDirectory(Path.Combine(root, name)).FullName;
        File.WriteAllText(Path.Combine(folder, CosmeticPacks.ManifestName), $$"""
            {
              "Version": 1, "Guid": "{{guid}}", "Name": "{{name}} Pack", "Description": "Skins.", "IconPath": ".jpgs/icon.png",
              "Options": [
                { "Name": "Rifle", "Description": "A rifle skin.", "Image": ".jpgs/rifle.jpg",
                  "SubOptions": [ { "Name": "Rifle/A", "Include": ["Rifle A"] }, { "Name": "Rifle/B", "Include": ["Rifle B"] } ], },
                { "Name": "Pistol", "Include": ["Pistol"] }
              ]
            }
            """);
        foreach (var variant in new[] { "Rifle A", "Rifle B", "Pistol" })
        {
            var at = Directory.CreateDirectory(Path.Combine(folder, variant)).FullName;
            foreach (var suffix in new[] { "", ".gpu_resources", ".stream" })
                File.WriteAllText(Path.Combine(at, "9ba626afa44a3aa3.patch_0" + suffix), variant + suffix);
        }
        Directory.CreateDirectory(Path.Combine(folder, ".jpgs"));
        File.WriteAllText(Path.Combine(folder, ".jpgs", "icon.png"), "png");
        return folder;
    }

    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        test("Cosmetic packs: options and sub-options choose the folders staged, renumbered after the game's own patches", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "pack-install"));
            install.Create("25480438");
            Directory.CreateDirectory(install.Mods);
            var data = Directory.CreateDirectory(Path.Combine(install.Game, "data")).FullName;
            File.WriteAllText(Path.Combine(data, "9ba626afa44a3aa3.patch_0"), "the player's own"); // a patch HellForge did not stage
            var folder = Pack(install.Mods, "kinetic", "0967dcdf-f9c8-4e3c-b8ac-184d2ba16f2a");

            var (mods, problems) = ModCatalog.Load(install.Mods);
            var pack = mods.Single();
            check(problems.Count == 0 && pack is { Id: "pack.0967dcdf-f9c8-4e3c-b8ac-184d2ba16f2a", Name: "kinetic Pack", Cosmetic: true } &&
                pack.Pack!.Options.Count == 2 && pack.Pack.Icon == Path.Combine(folder, ".jpgs", "icon.png"), "Read as a cosmetic mod: " + string.Join(" | ", problems));
            check(pack.PackFolders.Select(Path.GetFileName).SequenceEqual(["Rifle A", "Pistol"]), "By default: every option, each with its first sub-option.");

            ModSettings.SetChoice(install.Mods, pack.Id, new(new HashSet<string> { "Pistol" }, new Dictionary<string, string> { ["Rifle"] = "Rifle/B" }));
            ModSettings.SetEnabled(install.Mods, "some.other-mod", false);
            pack = ModCatalog.Load(install.Mods).Mods.Single();
            check(pack.PackFolders.Select(Path.GetFileName).SequenceEqual(["Rifle B"]), "The choice is kept: Pistol off, Rifle/B.");
            check(ModSettings.Read(install.Mods).Choices.ContainsKey(pack.Id), "Switching another mod off keeps the pack's choice.");

            var staged = ModStaging.Stage(install, [pack]);
            check(staged.Order().SequenceEqual(["9ba626afa44a3aa3.patch_1", "9ba626afa44a3aa3.patch_1.gpu_resources", "9ba626afa44a3aa3.patch_1.stream"]) &&
                File.ReadAllText(Path.Combine(data, "9ba626afa44a3aa3.patch_1")) == "Rifle B", "Staged after the game's own patch_0: " + string.Join(", ", staged));
            ModStaging.Unstage(install);
            check(File.Exists(Path.Combine(data, "9ba626afa44a3aa3.patch_0")) && !File.Exists(Path.Combine(data, "9ba626afa44a3aa3.patch_1")), "Unstaged; the player's own patch stays.");

            check(ModCatalog.Digest([pack]) == "none", "Friends do not need the same cosmetic packs.");
        });

        test("Zipped cosmetic packs go in as folders, also ones in mods/ already, with their settings; gameplay zips stay zips", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "zip-pack-install"));
            install.Create("25480438");
            Directory.CreateDirectory(install.Mods);
            var source = Directory.CreateDirectory(Path.Combine(root, "zip-pack-source")).FullName;
            // added as zips by an earlier HellForge and loaded from them: a pack in its top-level folder, a pack of bare patches
            // (no manifest: its id comes from its folder's name), and a gameplay mod
            ZipFile.CreateFromDirectory(Pack(source, "kinetic", "0967dcdf-f9c8-4e3c-b8ac-184d2ba16f2a"), Path.Combine(install.Mods, "kinetic.zip"), CompressionLevel.Fastest, includeBaseDirectory: true);
            var bare = Directory.CreateDirectory(Path.Combine(source, "bare")).FullName;
            File.WriteAllText(Path.Combine(bare, "9ba626afa44a3aa3.patch_0"), "bare");
            ZipFile.CreateFromDirectory(bare, Path.Combine(install.Mods, "Bare Pack.zip"));
            var gameplay = Directory.CreateDirectory(Path.Combine(source, "gameplay", "data")).Parent!.FullName;
            File.WriteAllText(Path.Combine(gameplay, ModCatalog.ManifestName), """{"format":1,"id":"test.gameplay","name":"Gameplay","version":"1","gameplay":true}""");
            File.WriteAllText(Path.Combine(gameplay, "data", "9ba626afa44a3aa3.patch_0"), "gameplay");
            ZipFile.CreateFromDirectory(gameplay, Path.Combine(install.Mods, "gameplay.zip"));
            var before = ModCatalog.Load(install.Mods).Mods;
            var kineticId = "pack.0967dcdf-f9c8-4e3c-b8ac-184d2ba16f2a";
            var bareBefore = before.Single(m => m.Archive == "Bare Pack.zip");
            check(before.Count == 3 && before.Count(m => m.Archive != null) == 3, "Loaded from their zips: " + string.Join(", ", before.Select(m => m.Id)));
            ModSettings.SetChoice(install.Mods, kineticId, new(new HashSet<string> { "Pistol" }, new Dictionary<string, string> { ["Rifle"] = "Rifle/B" }));
            ModSettings.SetEnabled(install.Mods, bareBefore.Id, false);
            ModSettings.SetOrder(install.Mods, [bareBefore.Id, kineticId, "test.gameplay"]);

            var gameData = Directory.CreateDirectory(Path.Combine(install.Game, "data")).FullName;
            ModStaging.Stage(install, before); // staged from the zips' unpacked copies: links on both systems

            var notes = ModInstaller.TakeDropped(install);
            var (after, problems) = ModCatalog.Load(install.Mods);
            check(notes.Count == 0 && problems.Count == 0, "Taken without a line: " + string.Join(" | ", notes.Concat(problems)));
            check(Directory.Exists(Path.Combine(install.Mods, "kinetic")) && Directory.Exists(Path.Combine(install.Mods, "Bare Pack")) &&
                !File.Exists(Path.Combine(install.Mods, "kinetic.zip")) && !File.Exists(Path.Combine(install.Mods, "Bare Pack.zip")) &&
                File.Exists(Path.Combine(install.Mods, "gameplay.zip")), "The packs are folders, their zips gone; the gameplay zip stays.");
            check(Directory.GetDirectories(Path.Combine(install.Mods, ModArchives.UnpackedFolder)).Length == 1 &&
                !Directory.EnumerateDirectories(install.Temp).Any(d => Path.GetFileName(d).StartsWith("mod-", StringComparison.Ordinal)),
                "Only the gameplay zip has an unpacked copy, and nothing is left in temp.");
            var kinetic = after.Single(m => m.Id == kineticId);
            var bareAfter = after.Single(m => m.Folder == Path.Combine(install.Mods, "Bare Pack"));
            var settings = ModSettings.Read(install.Mods);
            check(kinetic.Archive == null && kinetic.PackFolders.Select(Path.GetFileName).SequenceEqual(["Rifle B"]), "The pack kept its choice.");
            check(bareAfter.Id != bareBefore.Id && !bareAfter.Enabled && settings.Order.SequenceEqual([bareAfter.Id, kineticId, "test.gameplay"]) &&
                !settings.Disabled.Contains(bareBefore.Id), $"The bare pack's new id {bareAfter.Id} kept its switch and place: {string.Join(", ", settings.Order)}.");

            // the moved folder's files were the staged links; staged again, a mod folder is linked on Windows and copied on
            // Linux, where nothing stops a program writing to a file the game reads
            ModStaging.Stage(install, after);
            using (var stream = new FileStream(Path.Combine(install.Mods, "Bare Pack", "9ba626afa44a3aa3.patch_0"), FileMode.Open, FileAccess.Write))
                stream.Write("B"u8);
            var stagedBare = Directory.GetFiles(gameData).Select(File.ReadAllText).Where(t => t.EndsWith("are", StringComparison.Ordinal)).ToList();
            check(stagedBare.SequenceEqual([OperatingSystem.IsWindows() ? "Bare" : "bare"]), "The bare pack's staged patch: " + string.Join(", ", stagedBare));

            // one dropped and never loaded, and one chosen on Add mods: folders too
            File.WriteAllText(Path.Combine(bare, "9ba626afa44a3aa3.patch_0"), "fresh");
            ZipFile.CreateFromDirectory(bare, Path.Combine(install.Mods, "fresh.zip"));
            var chosen = Pack(Directory.CreateDirectory(Path.Combine(source, "chosen")).FullName, "chosen", "11111111-2222-3333-4444-555555555555");
            ZipFile.CreateFromDirectory(chosen, Path.Combine(source, "chosen.zip"), CompressionLevel.Fastest, includeBaseDirectory: true);
            check(ModInstaller.TakeDropped(install).Count == 0 && Directory.Exists(Path.Combine(install.Mods, "fresh")) && !File.Exists(Path.Combine(install.Mods, "fresh.zip")),
                "A dropped zipped pack is a folder.");
            var (candidates, inspectProblems) = ModInstaller.Inspect(install, [Path.Combine(source, "chosen.zip")]);
            check(inspectProblems.Count == 0 && candidates.Single() is { IsZip: false, Id: "pack.11111111-2222-3333-4444-555555555555" }, "Add mods takes a zipped pack as a folder.");
            var added = ModInstaller.Add(install, candidates.Single());
            check(Directory.Exists(added) && Path.GetFileName(added) == "chosen" && CosmeticPacks.IsPack(added), "Added as the folder " + added);

            // the same pack zipped again beside its folder: a second copy of its files, removed
            ZipFile.CreateFromDirectory(Path.Combine(install.Mods, "kinetic"), Path.Combine(install.Mods, "kinetic copy.zip"), CompressionLevel.Fastest, includeBaseDirectory: true);
            var copyNotes = ModInstaller.TakeDropped(install);
            check(copyNotes.SequenceEqual([$"kinetic copy.zip: {kineticId} is installed already with the same files, so this copy was removed."]) &&
                !File.Exists(Path.Combine(install.Mods, "kinetic copy.zip")), "The copy is removed: " + string.Join(" | ", copyNotes));
        });

        test("Cosmetic packs: an empty Include (a VANILLA choice) stages nothing; a folder outside the pack is still refused", () =>
        {
            var mods = Directory.CreateDirectory(Path.Combine(root, "vanilla-mods")).FullName;
            var folder = Pack(mods, "reticles", "22222222-2222-3333-4444-555555555555");
            var manifest = Path.Combine(folder, CosmeticPacks.ManifestName);
            File.WriteAllText(manifest, File.ReadAllText(manifest).Replace("""{ "Name": "Rifle/A", "Include": ["Rifle A"] }""", """{ "Name": "VANILLA", "Include": [""] }"""));
            var (loaded, problems) = ModCatalog.Load(mods);
            check(problems.Count == 0 && loaded.Single().PackFolders.Select(Path.GetFileName).SequenceEqual(["Pistol"]),
                "Loads; VANILLA (the default sub-option) adds no folder: " + string.Join(" | ", problems));

            File.WriteAllText(manifest, File.ReadAllText(manifest).Replace("""["Pistol"]""", """["../elsewhere"]"""));
            (loaded, problems) = ModCatalog.Load(mods);
            check(loaded.Count == 0 && problems.Single().Contains("Pistol includes a folder outside the pack"), "Refused: " + string.Join(" | ", problems));
        });

        test("Cosmetic packs: folders named as Windows matches them (other case, a trailing dot) load; a missing one is named as written", () =>
        {
            // Packs from Nexus mods 11057 and 5466: "Reticle (55)/RL-77/PGO-7V3." is stored without its dot, and a folder's
            // case differs from the manifest's. Windows opens both; native Linux refused them.
            var mods = Directory.CreateDirectory(Path.Combine(root, "windows-names-mods")).FullName;
            var folder = Pack(mods, "scopes", "33333333-2222-3333-4444-555555555555");
            var manifest = Path.Combine(folder, CosmeticPacks.ManifestName);
            Directory.Move(Path.Combine(folder, "Pistol"), Path.Combine(folder, "PGO-7V3"));
            Directory.Move(Path.Combine(folder, "Rifle A"), Path.Combine(folder, "rifle a"));
            File.WriteAllText(manifest, File.ReadAllText(manifest).Replace("""["Pistol"]""", """["PGO-7V3."]""")
                .Replace(""".jpgs/icon.png""", """.JPGS/Icon.PNG"""));
            var (loaded, problems) = ModCatalog.Load(mods);
            var pack = loaded.SingleOrDefault();
            // Windows opens the manifest's own spelling, so only Linux is given the name as stored.
            check(problems.Count == 0 && pack != null && pack.PackFolders.Count == 2 && pack.PackFolders.All(Directory.Exists) &&
                (!OperatingSystem.IsLinux() || pack.PackFolders.SequenceEqual([Path.Combine(folder, "rifle a"), Path.Combine(folder, "PGO-7V3")])),
                "Loads, staging the folders as stored: " + string.Join(" | ", problems) + " " + string.Join(", ", pack?.PackFolders ?? []));
            check(pack?.Icon is { } icon && File.Exists(icon) && (!OperatingSystem.IsLinux() || icon == Path.Combine(folder, ".jpgs", "icon.png")),
                "The icon is found whatever its case: " + pack?.Icon);
            check(pack != null && pack.PackFolders.Sum(f => CosmeticPacks.PatchFiles(f).Count()) == 6, "Each folder's patches are found.");

            File.WriteAllText(manifest, File.ReadAllText(manifest).Replace("""["PGO-7V3."]""", """["Reticle (55)/RL-77"]"""));
            (loaded, problems) = ModCatalog.Load(mods);
            check(loaded.Count == 0 && problems.Single().Contains($"an option includes {Path.Combine("Reticle (55)", "RL-77")}, which the pack does not have"),
                "A folder no name matches is still refused, named as the manifest names it: " + string.Join(" | ", problems));
        });

        test("The Mods page's order: gameplay then cosmetic, saved, new mods on top; sessions load it bottom first", () =>
        {
            var mods = Directory.CreateDirectory(Path.Combine(root, "order-mods")).FullName;
            foreach (var id in new[] { "a.one", "a.two", "a.three" })
            {
                var folder = Directory.CreateDirectory(Path.Combine(mods, id)).FullName;
                File.WriteAllText(Path.Combine(folder, ModCatalog.ManifestName), $$"""{"format":1,"id":"{{id}}","name":"{{id}}","version":"1","gameplay":true}""");
                Directory.CreateDirectory(Path.Combine(folder, "data"));
                File.WriteAllText(Path.Combine(folder, "data", "9ba626afa44a3aa3.patch_0"), id);
            }
            File.WriteAllText(Path.Combine(mods, "a.one", "icon.png"), "png");
            File.WriteAllText(Path.Combine(mods, "a.one", ModCatalog.ManifestName), File.ReadAllText(Path.Combine(mods, "a.one", ModCatalog.ManifestName)).Replace("\"gameplay\"", "\"icon\":\"icon.png\",\"gameplay\""));
            File.WriteAllText(Path.Combine(mods, "a.two", ModCatalog.ManifestName), File.ReadAllText(Path.Combine(mods, "a.two", ModCatalog.ManifestName)).Replace("\"gameplay\"", "\"icon\":\"../a.one/icon.png\",\"gameplay\""));
            Pack(mods, "skins", "11111111-2222-3333-4444-555555555555");
            ModSettings.SetOrder(mods, ["pack.11111111-2222-3333-4444-555555555555", "a.three", "a.one"]);
            var (listed, problems) = ModCatalog.Load(mods);
            check(problems.Count == 0 && listed.Select(m => m.Id).SequenceEqual(["a.two", "a.three", "a.one", "pack.11111111-2222-3333-4444-555555555555"]),
                "Gameplay first (the new a.two on top), then the cosmetic group: " + string.Join(", ", listed.Select(m => m.Id)) + " " + string.Join(" | ", problems));
            check(ModCatalog.LoadOrder(listed).Select(m => m.Id).First() == "pack.11111111-2222-3333-4444-555555555555", "The bottom mod loads first.");
            check(listed.Single(m => m.Id == "a.one").Icon == Path.Combine(mods, "a.one", "icon.png") && listed.Single(m => m.Id == "a.two").Icon == null,
                "A manifest's icon is a file in its own folder, never outside it.");
            var gameplay = listed.Where(m => m.Gameplay).ToList();
            check(ModCatalog.Digest(gameplay) == ModCatalog.Digest(Enumerable.Reverse(gameplay)), "The modlist code does not depend on the gameplay order.");
            check(ModCatalog.Digest(gameplay) != ModCatalog.Digest(gameplay.Skip(1)), "It still needs the same gameplay mods.");
            check(ModCatalog.Digest(listed) == ModCatalog.Digest(listed.Where(m => m.Gameplay)), "Cosmetic packs are not in it, wherever they sit.");
        });

        test("Lua script mods load, marked Lua and outside the modlist code: a pack, a zip of one, or a HellForge mod's data with a lua resource", () =>
        {
            static void Archive(string path, ulong type)
            {
                var (archive, gpu, _) = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [new(type, 0x1234)] = new([1, 2, 3, 4], [], []) });
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                File.WriteAllBytes(path, archive);
                File.WriteAllBytes(path + ".gpu_resources", gpu);
            }
            var install = new InstallLayout(Path.Combine(root, "lua-install"));
            install.Create("25480438");
            var mods = Directory.CreateDirectory(install.Mods).FullName;
            // as the community ships them: manifest.json with no options, the script patch at the root
            var lua = Path.Combine(mods, "frv-swap");
            Directory.CreateDirectory(lua);
            File.WriteAllText(Path.Combine(lua, CosmeticPacks.ManifestName), """{"Version":1,"Guid":"7a41fd46-5db0-4f09-9a96-22a832e5bb62","Name":"FRV Weapon Swap","Options":[]}""");
            Archive(Path.Combine(lua, "9ba626afa44a3aa3.patch_0"), ResourceTypes.Lua);
            var skin = Path.Combine(mods, "skin");
            Directory.CreateDirectory(skin);
            Archive(Path.Combine(skin, "9ba626afa44a3aa3.patch_0"), ResourceTypes.Texture);
            var coded = Path.Combine(mods, "wrapped");
            File.WriteAllText(Path.Combine(Directory.CreateDirectory(coded).FullName, ModCatalog.ManifestName), """{"format":1,"id":"a.wrapped","name":"Wrapped","version":"1"}""");
            Archive(Path.Combine(coded, "data", "9ba626afa44a3aa3.patch_0"), ResourceTypes.Lua);

            var (loaded, problems) = ModCatalog.Load(mods);
            check(problems.Count == 1 && problems[0].Contains("need Bingus Shared Loader") && loaded.Count == 3,
                "All three load (their Lua needs Bingus Shared Loader, not here): " + string.Join(", ", loaded.Select(m => m.Id)) + " | " + string.Join(" | ", problems));
            var frv = loaded.Single(m => m.Id == "pack.7a41fd46-5db0-4f09-9a96-22a832e5bb62");
            var wrapped = loaded.Single(m => m.Id == "a.wrapped");
            check(frv.Lua && wrapped.Lua && !loaded.Single(m => m.Id == "pack.skin").Lua, "The Lua ones are marked Lua, the skin is not.");
            check(ModCatalog.Digest(loaded) == ModCatalog.Digest(loaded.Where(m => !m.Lua)), "Lua mods are not in the modlist code.");

            var zip = Path.Combine(root, "lua-source", "frv.zip");
            Directory.CreateDirectory(Path.GetDirectoryName(zip)!);
            ZipFile.CreateFromDirectory(lua, zip);
            Directory.Delete(lua, recursive: true);
            var (candidates, refused) = ModInstaller.Inspect(install, [zip]);
            check(candidates.Count == 1 && refused.Count == 0, "Add mods takes its zip: " + string.Join(" | ", refused));
        });

        test("Lua runtimes: a Lua mod without Bingus Shared Loader, an HD2Runtime mod without HD2Runtime, an HD2Runtime without the bridge", () =>
        {
            var mods = Directory.CreateDirectory(Path.Combine(root, "lua-runtimes")).FullName;
            string LuaMod(string name, string guid, string? runtimeSpec = null, bool bingus = false)
            {
                var folder = Directory.CreateDirectory(Path.Combine(mods, name)).FullName;
                File.WriteAllText(Path.Combine(folder, CosmeticPacks.ManifestName), $$"""{"Version":1,"Guid":"{{guid}}","Name":"{{name}}","Options":[]}""");
                var (archive, gpu, _) = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [new(ResourceTypes.Lua, 0x1234)] = new([1, 2, 3, 4], [], []) });
                File.WriteAllBytes(Path.Combine(folder, "9ba626afa44a3aa3.patch_0"), archive);
                File.WriteAllBytes(Path.Combine(folder, "9ba626afa44a3aa3.patch_0.gpu_resources"), gpu);
                if (runtimeSpec != null) File.WriteAllText(Path.Combine(folder, "hd2runtime.json"), runtimeSpec);
                if (bingus) File.WriteAllText(Path.Combine(folder, "BingusSharedLoader-manifest.json"), """{"name":"Bingus Shared Loader","provides":{"shared_loader_api":1}}""");
                return folder;
            }
            List<string> Problems() => ModCatalog.Load(mods).Problems;
            LuaMod("Railgun", "11111111-0000-0000-0000-000000000001",
                """{"format":1,"resource":"mods/azura/railgun","requires":{"bingus":{"api":1},"hd2runtime":{"module":"mods/skyeshade/hd2runtime"}}}""");
            var problems = Problems();
            check(problems.Count == 2 && problems.Any(p => p.StartsWith("Railgun needs Bingus Shared Loader")) && problems.Any(p => p.StartsWith("Railgun needs HD2Runtime")),
                "Both runtimes missing: " + string.Join(" | ", problems));
            LuaMod("Bingus", "11111111-0000-0000-0000-000000000002", bingus: true);
            var runtime = LuaMod("HD2Runtime", "11111111-0000-0000-0000-000000000003",
                """{"format":1,"name":"HD2Runtime","resource":"mods/skyeshade/hd2runtime","requires":{"bingus":{"api":1}}}""");
            problems = Problems();
            check(problems.Count == 1 && problems[0].Contains("has no HellForge bridge"), "An HD2Runtime from before the bridge: " + string.Join(" | ", problems));
            File.WriteAllText(Path.Combine(runtime, "hd2runtime.json"),
                """{"format":1,"name":"HD2Runtime","resource":"mods/skyeshade/hd2runtime","requires":{"bingus":{"api":1}},"hellforge":{"bridge":1}}""");
            check(Problems().Single().Contains("was made for HellForge's bridge 1"), "An older bridge.");
            File.WriteAllText(Path.Combine(runtime, "hd2runtime.json"),
                """{"format":1,"name":"HD2Runtime","resource":"mods/skyeshade/hd2runtime","requires":{"bingus":{"api":1}},"hellforge":{"bridge":""" + LuaRuntimes.Bridge + "}}");
            check(Problems().Count == 0, "With both, and this bridge: " + string.Join(" | ", Problems()));
            // a disabled runtime counts as absent
            ModSettings.SetEnabled(mods, "pack.11111111-0000-0000-0000-000000000002", false);
            check(Problems().Single().StartsWith("Railgun, HD2Runtime need Bingus Shared Loader"), "Bingus turned off: " + string.Join(" | ", Problems()));
            ModSettings.SetEnabled(mods, "pack.11111111-0000-0000-0000-000000000002", true);

            // HD2R Editor (its release zip's hd2runtime.json and manifest.json): listed, always off, said to be unsupported
            var editor = LuaMod("HD2R Editor 1.0.1", LuaRuntimes.EditorGuid,
                """{"format":1,"name":"HD2R Editor","resource":"mods/skyeshade/hd2runtime_editor","guid":"e4b62702-7e11-557e-8413-2b0facb4c1ff","requires":{"bingus":{"api":1},"hd2runtime":{"min_version":"0.40.0","api":1,"module":"mods/skyeshade/hd2runtime"}}}""");
            var (loaded, editorProblems) = ModCatalog.Load(mods);
            var listed = loaded.Single(m => m.Name == "HD2R Editor 1.0.1");
            check(!listed.Enabled && listed.Unsupported == LuaRuntimes.EditorUnsupported && listed.Lua, "The editor is listed, off and marked unsupported.");
            check(!ModCatalog.Active(loaded).Contains(listed), "It is never in a session's mods.");
            check(editorProblems.Single() == "HD2R Editor 1.0.1: " + LuaRuntimes.EditorUnsupported && editorProblems[0].Contains("press F8"),
                "One notice, saying how to open HellForge's editor: " + string.Join(" | ", editorProblems));
            check(loaded.Where(m => m != listed).All(m => m.Enabled && m.Unsupported == null), "HD2Runtime and its other mods still load.");
            // the Mods page's switch cannot turn it on
            ModSettings.SetEnabled(mods, listed.Id, true);
            check(!ModCatalog.Load(mods).Mods.Single(m => m.Id == listed.Id).Enabled, "Switched on, it stays off.");
            // known by its resource alone, or by its manifest's guid alone
            File.WriteAllText(Path.Combine(editor, "hd2runtime.json"), """{"format":1,"resource":"mods/skyeshade/hd2runtime_editor"}""");
            File.WriteAllText(Path.Combine(editor, CosmeticPacks.ManifestName), """{"Version":1,"Guid":"11111111-0000-0000-0000-000000000009","Name":"Renamed","Options":[]}""");
            check(LuaRuntimes.IsEditor(editor), "By its resource.");
            File.Delete(Path.Combine(editor, "hd2runtime.json"));
            check(!LuaRuntimes.IsEditor(editor), "Neither: another mod.");
            File.WriteAllText(Path.Combine(editor, CosmeticPacks.ManifestName), """{"Version":1,"Guid":"E4B62702-7E11-557E-8413-2B0FACB4C1FF","Name":"HD2R Editor","Options":[]}""");
            check(LuaRuntimes.IsEditor(editor), "By its manifest's guid, in any case.");
            check(!LuaRuntimes.IsEditor(runtime), "HD2Runtime is not the editor.");
            File.WriteAllText(Path.Combine(editor, CosmeticPacks.ManifestName), "{not json");
            check(!LuaRuntimes.IsEditor(editor), "A broken manifest is not the editor (and does not throw).");
            Directory.Delete(editor, recursive: true);
        });

        test("Lua launch compatibility stages only confirmed standalone runtime mismatches out", () =>
        {
            const string build = "12345";
            const string patch = "9ba626afa44a3aa3.patch_0";
            var install = new InstallLayout(Path.Combine(root, "lua-launch-check"));
            install.Create(build);
            Directory.CreateDirectory(Path.Combine(install.Game, "data"));
            var folder = Directory.CreateDirectory(Path.Combine(install.Mods, "Runtime")).FullName;
            var assets = Directory.CreateDirectory(Path.Combine(folder, "Assets")).FullName;
            File.WriteAllText(Path.Combine(folder, CosmeticPacks.ManifestName),
                """{"Version":1,"Name":"Runtime","Guid":"11111111-0000-0000-0000-000000000010","Options":[{"Name":"Assets","Include":["Assets"]}]}""");
            var manifest = Path.Combine(folder, "hd2runtime.json");
            var runtime = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash(LuaRuntimes.HD2RuntimeResource));
            var texture = new ResourceKey(ResourceTypes.Texture, 42);
            var content = new ResourceParts([1, 2, 3, 4], [], []);
            void Metadata(string bridge) => File.WriteAllText(manifest,
                $$$"""{"format":1,"resource":"mods/skyeshade/hd2runtime","hellforge":{"bridge":{{{bridge}}}}}""");
            void Patch(string at, params ResourceKey[] keys) =>
                File.WriteAllBytes(Path.Combine(at, patch), ResourceArchive.Write(keys.ToDictionary(key => key, _ => content)).Archive);
            Patch(folder, runtime);
            Patch(assets, texture);
            Metadata("1");
            var mixed = CosmeticPacks.Parse(folder, CosmeticPacks.Choice.Default);
            var standalone = CosmeticPacks.Parse(folder, new CosmeticPacks.Choice(new[] { "Assets" }, new Dictionary<string, string>()));
            List<LuaRuntimes.LaunchSkip> Check(ModManifest mod, bool enabled = true, params string[] hostIds) =>
                LuaRuntimes.IncompatibleForLaunch([mod], build, enabled, hostIds.ToHashSet(StringComparer.Ordinal));

            check(Check(mixed).Count == 0, "Do not skip a pack whose selected options stage non-Lua assets.");
            var mismatch = Check(standalone).Single();
            check(mismatch.Id == standalone.Id && mismatch.Reason.Contains("bridge 1") && mismatch.Reason.Contains(build), "Report the exact mismatch.");
            var stage = ModStaging.Stage(install, [.. new[] { standalone }.Where(m => m.Id != mismatch.Id)]);
            check(stage.Count == 0, "The skipped patch is not staged.");
            check(Check(standalone, false).Count == 0 && ModStaging.Stage(install, [standalone]).Count == 1, "Turning the setting off keeps the patch.");
            check(Check(standalone, true, standalone.Id).Count == 0, "The host's agreed mod is not silently pruned.");
            check(Check(standalone with { CodeDll = "mod.dll" }).Count == 0, "Keep an unrelated native DLL.");
            var dependentFolder = Directory.CreateDirectory(Path.Combine(install.Mods, "Dependent")).FullName;
            File.WriteAllText(Path.Combine(dependentFolder, "hd2runtime.json"), """{"requires":{"hd2runtime":{}}}""");
            var dependent = standalone with { Id = "dependent", Name = "Dependent", Folder = dependentFolder };
            var hosted = LuaRuntimes.IncompatibleForLaunch([dependent, standalone], build, true, new HashSet<string> { dependent.Id });
            check(hosted.Count == 0, "An accepted host mod's explicit dependency keeps a local runtime staged.");
            var own = LuaRuntimes.IncompatibleForLaunch([dependent, standalone], build, true, new HashSet<string>());
            check(own.Single().Id == standalone.Id && LuaRuntimes.Problems([dependent]).Any(p => p == "Dependent needs HD2Runtime, a Lua mod you add yourself."),
                "A local dependent stays enabled and gets the existing missing-runtime advice.");
            check(Check(standalone with { PackFolders = [] }).Count == 0, "Do not count unselected runtime files.");

            Patch(folder, runtime, texture);
            check(Check(standalone).Count == 0, "Keep mixed archive resources even with an older bridge.");
            Patch(folder, new ResourceKey(ResourceTypes.Lua, 42));
            check(Check(standalone).Count == 0, "The manifest alone does not prove the runtime is staged.");
            Patch(folder, runtime);
            Metadata(LuaRuntimes.Bridge.ToString(System.Globalization.CultureInfo.InvariantCulture));
            check(Check(standalone).Count == 0, "A current bridge does not trigger a skip.");
            Metadata("\"unknown\"");
            check(Check(standalone).Count == 0, "An unknown bridge is not a confirmed mismatch.");
            check(ModSettings.Read(install.Mods).Disabled.Count == 0, "Compatibility decisions do not change saved mod switches.");
        });

        test("Lua launch compatibility keeps a synced dependency and only skips a local runtime for the current staging", () =>
        {
            var build = SupportedBuild.Current.BuildId;
            var install = new InstallLayout(Path.Combine(root, "lua-launch-mode"));
            install.Create(build);
            var data = Path.Combine(install.Game, "data");
            const string runtimePatch = "9ba626afa44a3aa3.patch_0", hostPatch = "9ba626afa44a3aa4.patch_0";
            const string runtimeId = "test.compat-runtime", hostId = "test.compat-host", disabledId = "test.compat-off";
            string Mod(string id, string name, string native = "")
            {
                var dir = Path.Combine(install.Mods, id);
                Directory.CreateDirectory(Path.Combine(dir, "data"));
                File.WriteAllText(Path.Combine(dir, ModCatalog.ManifestName),
                    $$"""{"format":1,"id":"{{id}}","name":"{{name}}","version":"1"{{native}}}""");
                return dir;
            }
            byte[] Patch(string dir, string file, ResourceKey key, byte value)
            {
                var bytes = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [key] = new([value], [], []) }).Archive;
                File.WriteAllBytes(Path.Combine(dir, "data", file), bytes);
                return bytes;
            }
            var runtime = Mod(runtimeId, "Existing runtime");
            var hostAddon = Mod(hostId, "Host add-on",
                ""","native":{"networkFieldTypes":[{"name":"deposit_value","expect":{"kind":1,"bits":10,"min":0},"bits":14}]}""");
            var disabled = Mod(disabledId, "Disabled mod");
            File.WriteAllText(Path.Combine(runtime, "hd2runtime.json"),
                """{"format":1,"resource":"mods/skyeshade/hd2runtime","hellforge":{"bridge":1}}""");
            File.WriteAllText(Path.Combine(hostAddon, "hd2runtime.json"), """{"requires":{"hd2runtime":{}}}""");
            var runtimeBytes = Patch(runtime, runtimePatch, new(ResourceTypes.Lua, ResourceTypes.Hash(LuaRuntimes.HD2RuntimeResource)), 1);
            var hostBytes = Patch(hostAddon, hostPatch, new(ResourceTypes.Lua, 42), 2);
            Patch(disabled, runtimePatch, new(ResourceTypes.Texture, 43), 3);
            ModSettings.SetOrder(install.Mods, [hostId, disabledId, runtimeId]);
            ModSettings.SetEnabled(install.Mods, disabledId, false);

            var (catalog, _) = ModCatalog.Load(install.Mods);
            var hostMod = catalog.Single(m => m.Id == hostId);
            check(ModCatalog.Counted(hostMod) && !ModCatalog.Counted(catalog.Single(m => m.Id == runtimeId)),
                "Only the host add-on is part of the agreed gameplay digest.");
            var host = ModSet.Of([hostMod]);
            var session = new ModSyncSession("1100001DEADBEEF", "Host", "hellforge1-lobby;x;1100001DEADBEEF", host.Digest,
                [.. host.Mods.Select(m => new ModSyncSession.Mod(m.Id, m.Hash, m.Order))]);
            var settingsPath = Path.Combine(install.Mods, ModSettings.FileName);

            void Stage(List<ModManifest> active, IReadOnlySet<string> hostIds, bool expectSkip)
            {
                var settings = File.ReadAllBytes(settingsPath);
                var skips = LuaRuntimes.IncompatibleForLaunch(active, build, ModSettings.SkipIncompatibleLua(install.Mods), hostIds);
                check(skips.Select(m => m.Id).SequenceEqual(expectSkip ? [runtimeId] : Array.Empty<string>()),
                    "Only a local standalone mismatch is skipped for this staging.");
                var stagedMods = active.Where(m => !skips.Any(s => s.Id == m.Id)).ToList();
                var staged = ModStaging.Stage(install, stagedMods);
                check(staged.Count == (expectSkip ? 1 : 2) && File.Exists(Path.Combine(data, runtimePatch)) == !expectSkip,
                    "A prior runtime patch is removed from staged game data when skipped and restored when allowed.");
                check(File.ReadAllBytes(Path.Combine(data, hostPatch)).SequenceEqual(hostBytes) &&
                    (expectSkip || File.ReadAllBytes(Path.Combine(data, runtimePatch)).SequenceEqual(runtimeBytes)),
                    "The host add-on, and the allowed runtime, keep their original bytes.");
                check(File.ReadAllBytes(settingsPath).SequenceEqual(settings) &&
                    File.ReadAllBytes(Path.Combine(runtime, "data", runtimePatch)).SequenceEqual(runtimeBytes),
                    "Staging leaves the saved switches, order and installed mod files untouched.");
                if (hostIds.Count > 0) check(ModSet.Of(stagedMods).Digest == ModSet.Of([hostMod]).Digest,
                    "Lua staging must not change the agreed host digest.");
            }

            var own = ModCatalog.LoadOrder(ModCatalog.Active(catalog));
            Stage(own, new HashSet<string>(), expectSkip: true);
            foreach (var sandboxed in new[] { false, true })
            {
                var (resolved, problem) = session.Resolve(install.Mods, catalog, sandboxed: sandboxed);
                check(resolved != null && problem == null && resolved.Any(m => m.Id == runtimeId),
                    $"The accepted host and local runtime must resolve with sandboxed={sandboxed}: {problem}");
                Stage(resolved!, session.Mods.Select(m => m.Id).ToHashSet(StringComparer.Ordinal), expectSkip: false);
            }
            var agreedHostIds = new HashSet<string> { hostId };
            var legacy = Path.Combine(hostAddon, "hd2runtime.json");
            var standalone = Path.Combine(hostAddon, "hellforge-lua.json");
            const string needsRuntime = """{"format":1,"requires":{"hd2runtime":{}}}""";
            var padding = new string(' ', 4096);

            File.WriteAllText(legacy, needsRuntime + padding);
            var localRuntime = own.Single(mod => mod.Id == runtimeId);
            check(LuaDependencyOrder.ForLaunch([hostMod, localRuntime], agreedHostIds).Ordered[0].Id == runtimeId,
                "A valid long legacy declaration still moves a local provider ahead of the host add-on.");
            check(LuaRuntimes.Problems([hostMod]).Any(problem => problem.Contains("needs HD2Runtime")),
                "A valid long legacy declaration still reports missing HD2Runtime.");
            Stage(own, agreedHostIds, expectSkip: false);

            File.WriteAllText(legacy, """{"requires":{"hd2runtime":true}}""" + padding);
            Stage(own, agreedHostIds, expectSkip: true);
            File.WriteAllText(legacy, needsRuntime + "}" + padding);
            Stage(own, agreedHostIds, expectSkip: true);
            File.Delete(legacy);

            File.WriteAllText(standalone, needsRuntime);
            check(LuaRuntimes.Problems([hostMod]).Any(problem => problem.Contains("needs HD2Runtime")),
                "A current-format required runtime that is absent must be reported.");
            Stage(own, agreedHostIds, expectSkip: false);
            File.WriteAllText(standalone, needsRuntime + padding);
            Stage(own, agreedHostIds, expectSkip: true);

            File.WriteAllText(standalone, """{"format":1,"optional":{"hd2runtime":{}}}""");
            check(!LuaRuntimes.Problems([hostMod]).Any(problem => problem.Contains("needs HD2Runtime")),
                "An optional runtime must not be reported as missing or protect a mismatched runtime.");
            Stage(own, agreedHostIds, expectSkip: true);
            Stage(own, new HashSet<string>(), expectSkip: true);
            ModSettings.SetSkipIncompatibleLua(install.Mods, false);
            Stage(own, new HashSet<string>(), expectSkip: false);
            ModSettings.SetSkipIncompatibleLua(install.Mods, true);
            Stage(own, new HashSet<string>(), expectSkip: true);
        });

        test("A cosmetic pack zipped loads like a folder, and Add mods takes it as a folder", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "pack-zip-install"));
            install.Create("25480438");
            Directory.CreateDirectory(install.Mods);
            var source = Directory.CreateDirectory(Path.Combine(root, "pack-zip-source")).FullName;
            var folder = Pack(source, "zipped", "99999999-2222-3333-4444-555555555555");
            var zip = Path.Combine(source, "zipped.zip");
            ZipFile.CreateFromDirectory(folder, zip, CompressionLevel.Fastest, includeBaseDirectory: true);
            var (candidates, problems) = ModInstaller.Inspect(install, [zip, Path.Combine(folder, CosmeticPacks.ManifestName)]);
            check(problems.Count == 1 && candidates.Single() is { Id: "pack.99999999-2222-3333-4444-555555555555", IsZip: false },
                "The zip is a pack, taken as a folder; the same pack again (its folder) is refused as chosen twice: " + string.Join(" | ", problems));
            ModInstaller.Add(install, candidates.Single());
            var (mods, loadProblems) = ModCatalog.Load(install.Mods);
            check(loadProblems.Count == 0 && mods.Single() is { Cosmetic: true, Archive: null } p && p.PackFolders.Count == 2 &&
                Directory.GetFiles(install.Mods, "*.zip").Length == 0, "Added as a folder: " + string.Join(" | ", loadProblems));
            // a zipped pack copied into mods/ loads from its zip until TakeDropped makes it a folder
            var copied = new InstallLayout(Path.Combine(root, "pack-zip-copied"));
            copied.Create("25480438");
            File.Copy(zip, Path.Combine(Directory.CreateDirectory(copied.Mods).FullName, "zipped.zip"));
            check(ModCatalog.Load(copied.Mods) is { Problems.Count: 0 } loaded && loaded.Mods.Single() is { Cosmetic: true, Archive: "zipped.zip" } fromZip &&
                fromZip.PackFolders.Count == 2, "Loaded from the zip.");
        });

        test("A .7z (the system's tar writes it) is unpacked and added as a folder: a pack with its files at the root, a mod in a folder", () =>
        {
            if ((!OperatingSystem.IsWindows() && !OperatingSystem.IsLinux()) ||
                (OperatingSystem.IsLinux() && !File.Exists("/usr/bin/bsdtar")))
            {
                Console.WriteLine("  (skipped: no libarchive tar)");
                return;
            }
            var install = new InstallLayout(Path.Combine(root, "pack-7z-install"));
            install.Create("25480438");
            Directory.CreateDirectory(install.Mods);
            var source = Directory.CreateDirectory(Path.Combine(root, "pack-7z-source")).FullName;
            var pack = Pack(source, "sevenzip", "33333333-2222-3333-4444-555555555555");
            var mod = Directory.CreateDirectory(Path.Combine(source, "a-mod")).FullName;
            File.WriteAllText(Path.Combine(mod, ModCatalog.ManifestName), """{"format":1,"id":"a.sevenzip","name":"Seven","version":"1","gameplay":true}""");
            File.WriteAllText(Path.Combine(Directory.CreateDirectory(Path.Combine(mod, "data")).FullName, "9ba626afa44a3aa3.patch_0"), "mod");
            static void SevenZip(string from, string what, string archive)
            {
                var tar = OperatingSystem.IsLinux() ? "bsdtar" : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "tar.exe");
                using var process = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(tar) { ArgumentList = { "--format", "7zip", "-cf", archive, "-C", from, what }, UseShellExecute = false, CreateNoWindow = true })!;
                process.WaitForExit();
                if (process.ExitCode != 0) throw new InvalidOperationException("tar could not write " + archive);
            }
            var packArchive = Path.Combine(source, "Pack Download.7z");
            var modArchive = Path.Combine(source, "a-mod.7z");
            SevenZip(pack, ".", packArchive);
            SevenZip(source, "a-mod", modArchive);

            var (candidates, problems) = ModInstaller.Inspect(install, [packArchive, modArchive]);
            check(problems.Count == 0 && candidates.Select(c => c.Id).SequenceEqual(["pack.33333333-2222-3333-4444-555555555555", "a.sevenzip"]) && candidates.All(c => !c.IsZip),
                "Both are read: " + string.Join(" | ", problems));
            foreach (var candidate in candidates) ModInstaller.Add(install, candidate);
            var (mods, loadProblems) = ModCatalog.Load(install.Mods);
            check(loadProblems.Count == 0 && Directory.Exists(Path.Combine(install.Mods, "Pack Download")) && Directory.Exists(Path.Combine(install.Mods, "a-mod")) &&
                mods.Single(m => m.Cosmetic).PackFolders.Count == 2 && mods.Any(m => m.Id == "a.sevenzip"),
                "Copied as folders (the pack named after its archive) and loaded: " + string.Join(" | ", loadProblems));
            check(!Directory.EnumerateDirectories(install.Temp, "mod-unpacked-*").Any(), "The unpacked copies are gone.");
        });
    }
}
