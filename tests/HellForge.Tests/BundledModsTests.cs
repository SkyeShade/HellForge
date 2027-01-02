using HellForge.Core;

static class BundledModsTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {

        test("Megapack native and opt-in Lua menus stage independently", () =>
        {
            const string nativeId = "cowboybingus.vanilla-plus-megapack";
            const string companionId = "cowboybingus.vpm-lua-menus";
            const string nativeName = "Vanilla Plus Megapack";
            const string companionName = "Vanilla Plus Megapack Lua Menus";
            const string patch = "9ba626afa44a3aa3.patch_0";
            var install = new InstallLayout(Path.Combine(root, "megapack-optional-lua"));
            install.Create(SupportedBuild.Current.BuildId);
            Directory.CreateDirectory(install.Mods);

            var shipped = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(install), "vanilla-plus-megapack")).FullName;
            File.WriteAllText(Path.Combine(shipped, "hellforge-mod.json"),
                """{"format":1,"id":"cowboybingus.vanilla-plus-megapack","name":"Vanilla Plus Megapack","version":"0.2.8","code":{"dll":"vanilla_plus_megapack.dll","sdk":15}}""");
            File.WriteAllText(Path.Combine(shipped, "vanilla_plus_megapack.dll"), "fixture");

            static byte[] LuaHeader()
            {
                var bytes = new byte[104];
                System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(bytes, 0xF0000011);
                System.Buffers.Binary.BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(4), 1);
                System.Buffers.Binary.BinaryPrimitives.WriteUInt64LittleEndian(bytes.AsSpan(80), HellForge.Core.GameData.ResourceTypes.Lua);
                return bytes;
            }
            static void LuaZip(string path, string id, string name, string version)
            {
                using var archive = System.IO.Compression.ZipFile.Open(path, System.IO.Compression.ZipArchiveMode.Create);
                using (var writer = new StreamWriter(archive.CreateEntry("hellforge-mod.json").Open()))
                    writer.Write(System.Text.Json.JsonSerializer.Serialize(new { format = 1, id, name, version, gameplay = false }));
                using var data = archive.CreateEntry("data/9ba626afa44a3aa3.patch_0").Open();
                data.Write(LuaHeader());
            }
            var shippedOptional = Directory.CreateDirectory(Path.Combine(install.App, "optional-mods")).FullName;
            var companion = Path.Combine(shippedOptional, "vanilla-plus-megapack-lua-menus.zip");
            LuaZip(companion, companionId, companionName, "0.2.8");
            var older = Path.Combine(install.Mods, "standalone-megapack.zip");
            LuaZip(older, nativeId, nativeName, "0.2.7");

            check(BundledMods.Sync(install).Count == 0, "Native bundle sync succeeds.");
            check(!File.Exists(older) && Directory.EnumerateFiles(Path.Combine(install.Root, BundledMods.RetiredFolder)).Count() == 1,
                "The earlier standalone Lua+native Megapack is retired rather than staged in duplicate.");
            var baseOnly = ModCatalog.Load(install.Mods);
            check(baseOnly.Problems.Count == 0 && baseOnly.Mods.Single() is { Id: nativeId, Lua: false, CodeDll: not null },
                "Native install is active without BSL, and the optional ZIP is not installed automatically.");
            check(ModStaging.Stage(install, ModCatalog.Active(baseOnly.Mods)).Count == 0, "No Lua patch is staged by default.");

            File.Copy(companion, Path.Combine(install.Mods, Path.GetFileName(companion)));
            var noBsl = ModCatalog.Load(install.Mods);
            check(noBsl.Mods.Single(m => m.Id == nativeId).CodeDll is not null &&
                noBsl.Mods.Single(m => m.Id == companionId) is { Lua: true, Gameplay: false, CodeDll: null },
                "The companion is independently classified; the native mod remains available.");
            check(noBsl.Problems.Single().StartsWith(companionName + " needs Bingus Shared Loader", StringComparison.Ordinal),
                "Only the opted-in companion reports its missing runtime.");

            var loader = Directory.CreateDirectory(Path.Combine(install.Mods, "test-bsl")).FullName;
            File.WriteAllText(Path.Combine(loader, "hellforge-mod.json"),
                """{"format":1,"id":"test.bsl","name":"Test loader","version":"1","gameplay":false}""");
            File.WriteAllText(Path.Combine(loader, "BingusSharedLoader-manifest.json"), "{}");
            var dataFolder = Directory.CreateDirectory(Path.Combine(loader, "data")).FullName;
            const string loaderPatch = "0123456789abcdef.patch_0";
            File.WriteAllBytes(Path.Combine(dataFolder, loaderPatch), LuaHeader());
            var withBsl = ModCatalog.Load(install.Mods);
            check(withBsl.Problems.Count == 0 && ModCatalog.Active(withBsl.Mods).Count == 3,
                "The recognized provider clears only the companion warning.");
            var staged = ModStaging.Stage(install, ModCatalog.LoadOrder(ModCatalog.Active(withBsl.Mods)));
            check(staged.Count == 2 && staged.Count(n => n.StartsWith(patch.Split('.')[0], StringComparison.Ordinal)) == 1,
                "Only one companion patch is staged alongside the existing loader.");
        });

        test("Bundled mods (the in-game editor) are put into mods before a session, updated with the app, and keep what the player saved", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "bundled-install"));
            install.Create(SupportedBuild.Current.BuildId);
            var shipped = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(install), BundledMods.EditorFolder)).FullName;
            File.WriteAllText(Path.Combine(shipped, "hellforge-mod.json"), "{\"format\": 1}");
            File.WriteAllText(Path.Combine(shipped, "hellforge_editor.dll"), "version 1");
            var target = Path.Combine(install.Mods, BundledMods.EditorFolder);

            var lines = new List<string>();
            check(BundledMods.Sync(install, lines.Add).Count == 0, "No problems.");
            check(File.ReadAllText(Path.Combine(target, "hellforge_editor.dll")) == "version 1" && lines.Count == 1, "Installed: " + string.Join(" | ", lines));
            var catalog = Path.Combine(target, EditorCatalog.FileName);
            check(File.Exists(catalog) && new FileInfo(catalog).Length > 1000, "The catalogue is made in the installation.");
            check(!File.Exists(Path.Combine(target, HellForge.Core.GameData.EditorIcons.FileName)), "No game copy: no icons, and no problem.");

            File.WriteAllText(Path.Combine(target, "editor-settings.json"), "{\"mine\": true}");
            Directory.CreateDirectory(Path.Combine(target, "presets"));
            File.WriteAllText(Path.Combine(target, "presets", "a.hd2rpreset.json"), "{}");
            lines.Clear();
            var stamp = File.GetLastWriteTimeUtc(catalog);
            BundledMods.Sync(install, lines.Add);
            check(lines.Count == 0 && File.GetLastWriteTimeUtc(catalog) == stamp, "Unchanged: nothing copied or rewritten.");
            // a catalogue from another HellForge (a fix to it alone, the editor unchanged) is written again
            File.WriteAllText(catalog, "{\"objects\": []}");
            var primary = Path.Combine(target, EditorCatalog.CategoryFile("primary"));
            File.WriteAllText(primary, "{}");
            var gone = Path.Combine(target, EditorCatalog.CategoryFile("removed"));
            File.WriteAllText(gone, "{}");
            BundledMods.Sync(install, lines.Add);
            check(EditorCatalog.Files().All(f => File.ReadAllText(Path.Combine(target, f.Name)) == f.Text) && lines.Count == 0,
                "A stale catalogue (its index and a category's file) is replaced though the editor did not change.");
            check(!File.Exists(gone), "A category file the index no longer names is deleted.");

            File.WriteAllText(Path.Combine(shipped, "hellforge_editor.dll"), "version 2");
            BundledMods.Sync(install, lines.Add);
            check(File.ReadAllText(Path.Combine(target, "hellforge_editor.dll")) == "version 2" && lines.Count == 1, "An update replaces the shipped files.");
            check(File.ReadAllText(Path.Combine(target, "editor-settings.json")) == "{\"mine\": true}" &&
                File.Exists(Path.Combine(target, "presets", "a.hd2rpreset.json")), "The player's settings and presets stay.");

            // A second bundled mod, and a modder's own copy of it with sources: left alone, the others still installed.
            var difficulty = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(install), "hell-forge")).FullName;
            File.WriteAllText(Path.Combine(difficulty, "hellforge-mod.json"), "{\"shipped\": true}");
            var own = Directory.CreateDirectory(Path.Combine(install.Mods, "hell-forge", "src")).Parent!.FullName;
            File.WriteAllText(Path.Combine(own, "hellforge-mod.json"), "{\"mine\": true}");
            lines.Clear();
            check(BundledMods.Sync(install, lines.Add).Count == 0 && File.ReadAllText(Path.Combine(own, "hellforge-mod.json")) == "{\"mine\": true}" &&
                lines.Any(l => l.Contains("sources of its own")), "A copy with its own sources is not overwritten: " + string.Join(" | ", lines));
            Directory.Delete(Path.Combine(own, "src"));
            BundledMods.Sync(install);
            check(File.ReadAllText(Path.Combine(own, "hellforge-mod.json")) == "{\"shipped\": true}", "Without sources it is HellForge's copy again.");

            // Copies of a bundled mod by its id (downloaded before it was bundled): an older modder's copy, a built copy in a
            // folder of another name and a zip are retired; what the player saved in an editor copy comes along.
            var update = new InstallLayout(Path.Combine(root, "bundled-update"));
            update.Create(SupportedBuild.Current.BuildId);
            static string Manifest(string id, string version) =>
                $"{{\"format\": 1, \"id\": \"{id}\", \"name\": \"M\", \"version\": \"{version}\", \"description\": \"d\", \"gameplay\": true}}";
            var plus = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(update), "vanilla-plus")).FullName;
            File.WriteAllText(Path.Combine(plus, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.2.0"));
            File.WriteAllText(Path.Combine(plus, "vanilla_plus.dll"), "bundled");
            File.WriteAllText(Path.Combine(plus, "old.txt"), "shipped once");
            var oldSource = Directory.CreateDirectory(Path.Combine(update.Mods, "vanilla-plus", "src")).Parent!.FullName;
            File.WriteAllText(Path.Combine(oldSource, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.1.0"));
            var renamed = Directory.CreateDirectory(Path.Combine(update.Mods, "Vanilla Plus 0.1")).FullName;
            File.WriteAllText(Path.Combine(renamed, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.1.0"));
            using (var zip = System.IO.Compression.ZipFile.Open(Path.Combine(update.Mods, "vanilla-plus-0.1.0.zip"), System.IO.Compression.ZipArchiveMode.Create))
            using (var writer = new StreamWriter(zip.CreateEntry("vanilla-plus/hellforge-mod.json").Open()))
                writer.Write(Manifest("skyeshade.vanilla-plus", "0.1.0"));
            var editorApp = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(update), BundledMods.EditorFolder)).FullName;
            File.WriteAllText(Path.Combine(editorApp, "hellforge-mod.json"), Manifest("hellforge.editor", "0.4.0"));
            var oldEditor = Directory.CreateDirectory(Path.Combine(update.Mods, "hellforge-editor-0.3", "presets")).Parent!.FullName;
            File.WriteAllText(Path.Combine(oldEditor, "hellforge-mod.json"), Manifest("hellforge.editor", "0.3.0"));
            File.WriteAllText(Path.Combine(oldEditor, "editor-settings.json"), "{\"old\": true}");
            File.WriteAllText(Path.Combine(oldEditor, "presets", "mine.hd2rpreset.json"), "{}");
            Directory.CreateDirectory(Path.Combine(oldEditor, "translations"));
            File.WriteAllText(Path.Combine(oldEditor, "translations", "xx.tsv"), "Settings\tX");
            lines.Clear();
            check(BundledMods.Sync(update, lines.Add).Count == 0, "Update: no problems: " + string.Join(" | ", lines));
            var retired = Path.Combine(update.Root, BundledMods.RetiredFolder);
            var installedPlus = Path.Combine(update.Mods, "vanilla-plus");
            check(File.ReadAllText(Path.Combine(installedPlus, "vanilla_plus.dll")) == "bundled" && !Directory.Exists(Path.Combine(installedPlus, "src")) &&
                Directory.Exists(Path.Combine(retired, "vanilla-plus-0.1.0", "src")), "An older modder's copy in its folder is retired, the bundled one installed.");
            check(!Directory.Exists(renamed) && Directory.Exists(Path.Combine(retired, "Vanilla Plus 0.1-0.1.0")) &&
                !File.Exists(Path.Combine(update.Mods, "vanilla-plus-0.1.0.zip")) && File.Exists(Path.Combine(retired, "vanilla-plus-0.1.0-0.1.0.zip")),
                "A copy in another folder and a zip of it are retired: " + string.Join(", ", Directory.GetFileSystemEntries(retired).Select(Path.GetFileName)));
            var installedEditor = Path.Combine(update.Mods, BundledMods.EditorFolder);
            check(!Directory.Exists(oldEditor) && File.ReadAllText(Path.Combine(installedEditor, "editor-settings.json")) == "{\"old\": true}" &&
                File.Exists(Path.Combine(installedEditor, "presets", "mine.hd2rpreset.json")) &&
                File.Exists(Path.Combine(installedEditor, "translations", "xx.tsv")), "The retired editor's settings, presets and word lists come along.");
            File.Delete(Path.Combine(plus, "old.txt"));
            BundledMods.Sync(update);
            check(!File.Exists(Path.Combine(installedPlus, "old.txt")) && File.Exists(Path.Combine(installedPlus, "vanilla_plus.dll")),
                "A file the new version no longer ships is removed.");
            var working = Directory.CreateDirectory(Path.Combine(update.Mods, "my-plus", "src")).Parent!.FullName;
            File.WriteAllText(Path.Combine(working, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.2.0"));
            lines.Clear();
            BundledMods.Sync(update, lines.Add);
            check(Directory.Exists(working) && !Directory.Exists(installedPlus) && lines.Any(l => l.Contains("my-plus") && l.Contains("sources of its own")),
                "A modder's copy of the same version stays, and the bundled one is not added beside it: " + string.Join(" | ", lines));

            // Friends compare a bundled gameplay mod by what HellForge ships, not what each player saved beside it.
            var fingerprints = new Dictionary<string, List<ModFingerprint>>();
            string Digest(string name, string settings, string dll)
            {
                var player = new InstallLayout(Path.Combine(root, name));
                player.Create(SupportedBuild.Current.BuildId);
                var app = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(player), BundledMods.EditorFolder)).FullName;
                File.WriteAllText(Path.Combine(app, "hellforge-mod.json"),
                    "{\"format\": 1, \"id\": \"hellforge.editor\", \"name\": \"Editor\", \"version\": \"1.0.0\", \"description\": \"d\", \"gameplay\": true, \"code\": {\"dll\": \"hellforge_editor.dll\", \"sdk\": 6}}");
                File.WriteAllText(Path.Combine(app, "hellforge_editor.dll"), dll);
                BundledMods.Sync(player);
                File.WriteAllText(Path.Combine(player.Mods, BundledMods.EditorFolder, "editor-settings.json"), settings);
                var (mods, problems) = ModCatalog.Load(player.Mods);
                check(problems.Count == 0 && mods.Single().Gameplay, "The bundled editor loads as a gameplay mod: " + string.Join(" | ", problems));
                var (digest, compared) = ModCatalog.Modlist(mods);
                check(digest == ModCatalog.Digest(mods), "The modlist's digest is the modlist code.");
                fingerprints[name] = compared;
                return digest;
            }
            var first = Digest("digest-a", "{\"a\": 1}", "build 1");
            check(first != "none" && first == Digest("digest-b", "{\"b\": 2}", "build 1"), "Same editor, different saved settings: friends match.");
            check(first != Digest("digest-c", "{\"a\": 1}", "build 2"), "A different editor build does not match.");

            // A refused join says which mods differ (ModlistDiff), from each player's side, through its wire form.
            var host = ModlistDiff.Decode(ModlistDiff.Encode(fingerprints["digest-a"]));
            check(host.Count == 1 && host[0] == fingerprints["digest-a"][0] && host[0].Name == "Editor", "A modlist survives its wire form.");
            check(ModlistDiff.Describe(fingerprints["digest-b"], host, asHost: false).Count == 0, "Same editor: no difference.");
            var joiner = fingerprints["digest-c"];
            check(ModlistDiff.Describe(joiner, host, asHost: false).SequenceEqual(["Editor 1.0.0: your files differ from the host's"]) &&
                ModlistDiff.Describe(host, joiner, asHost: true).SequenceEqual(["Editor 1.0.0: their files differ from yours"]), "Other files of the same version.");
            List<ModFingerprint> extra = [new("z.mod", "Zeta\tTabbed", "2.0", "ffff"), new("a.mod", "Alpha", "1.0", "aaaa")];
            var wire = ModlistDiff.Decode(ModlistDiff.Encode(extra) + "\nmalformed line");
            check(wire.Count == 2 && wire[0].Name == "ZetaTabbed", "Names lose their tabs, malformed lines are skipped.");
            check(ModlistDiff.Describe(host, wire, asHost: false).SequenceEqual(["Missing: Alpha 1.0 (the host has it)", "Not on the host: Editor 1.0.0", "Missing: ZetaTabbed 2.0 (the host has it)"]) &&
                ModlistDiff.Describe(host, [new("hellforge.editor", "Editor", "1.1.0", "x")], asHost: true).SequenceEqual(["Editor: they have 1.1.0, you have 1.0.0"]),
                "Mods only one side has, and other versions, by name.");

            var empty = new InstallLayout(Path.Combine(root, "bundled-none"));
            empty.Create(SupportedBuild.Current.BuildId);
            check(BundledMods.Sync(empty).Count == 0 && !Directory.Exists(Path.Combine(empty.Mods, BundledMods.EditorFolder)), "An app without bundled mods adds none.");
        });

        test("Vanilla Plus is no longer bundled: its bundled copy is retired, the Megapack replaces the player's own copies", () =>
        {
            static string Manifest(string id, string version) =>
                $"{{\"format\": 1, \"id\": \"{id}\", \"name\": \"M\", \"version\": \"{version}\", \"description\": \"d\", \"gameplay\": true}}";
            var install = new InstallLayout(Path.Combine(root, "bundled-withdrawn"));
            install.Create(SupportedBuild.Current.BuildId);
            var pack = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(install), "vanilla-plus-megapack")).FullName;
            File.WriteAllText(Path.Combine(pack, "hellforge-mod.json"), """
                {"format": 1, "id": "cowboybingus.vanilla-plus-megapack", "name": "Vanilla Plus Megapack", "version": "0.1.1",
                 "description": "d", "gameplay": true, "coopLevel": 1, "code": {"dll": "vanilla_plus_megapack.dll", "sdk": 15}}
                """);
            File.WriteAllText(Path.Combine(pack, "vanilla_plus_megapack.dll"), "bundled");
            // the copy an earlier HellForge bundled: its shipped-files list, no sources
            var plus = Directory.CreateDirectory(Path.Combine(install.Mods, "vanilla-plus")).FullName;
            File.WriteAllText(Path.Combine(plus, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.2.0"));
            File.WriteAllText(Path.Combine(plus, ".hellforge-bundled.txt"), "hellforge-mod.json\n");
            // the player's own Megapack, downloaded before it was bundled (a newer prebuilt), and a zip of it
            var downloaded = Directory.CreateDirectory(Path.Combine(install.Mods, "Vanilla-Plus-Megapack-0.2.1")).FullName;
            File.WriteAllText(Path.Combine(downloaded, "hellforge-mod.json"), Manifest("cowboybingus.vanilla-plus-megapack", "0.2.1"));
            using (var zip = System.IO.Compression.ZipFile.Open(Path.Combine(install.Mods, "megapack.zip"), System.IO.Compression.ZipArchiveMode.Create))
            using (var writer = new StreamWriter(zip.CreateEntry("hellforge-mod.json").Open()))
                writer.Write(Manifest("cowboybingus.vanilla-plus-megapack", "0.1.0"));
            var lines = new List<string>();
            check(BundledMods.Sync(install, lines.Add).Count == 0, "No problems: " + string.Join(" | ", lines));
            var retired = Path.Combine(install.Root, BundledMods.RetiredFolder);
            check(!Directory.Exists(plus) && File.Exists(Path.Combine(retired, "vanilla-plus-0.2.0", "hellforge-mod.json")) &&
                lines.Any(l => l.Contains("no longer bundled")), "The bundled Vanilla Plus is retired: " + string.Join(" | ", lines));
            check(File.ReadAllText(Path.Combine(install.Mods, "vanilla-plus-megapack", "vanilla_plus_megapack.dll")) == "bundled" &&
                !Directory.Exists(downloaded) && !File.Exists(Path.Combine(install.Mods, "megapack.zip")) &&
                Directory.Exists(Path.Combine(retired, "Vanilla-Plus-Megapack-0.2.1-0.2.1")), "The Megapack is installed, the player's copies retired.");
            var (mods, problems) = ModCatalog.Load(install.Mods);
            check(problems.Count == 0 && mods.Count == 1 && mods[0].Id == "cowboybingus.vanilla-plus-megapack" && mods[0].Enabled,
                "The Megapack is the one mod, on by default: " + string.Join(" | ", problems));
            // a Vanilla Plus the player put there (the SDK example, sources and all; or one without the list) stays
            var example = Directory.CreateDirectory(Path.Combine(install.Mods, "vanilla-plus", "src")).Parent!.FullName;
            File.WriteAllText(Path.Combine(example, "hellforge-mod.json"), Manifest("skyeshade.vanilla-plus", "0.2.0"));
            File.WriteAllText(Path.Combine(example, ".hellforge-bundled.txt"), "hellforge-mod.json\n");
            BundledMods.Sync(install);
            check(Directory.Exists(example), "A modder's Vanilla Plus with sources stays.");
            Directory.Delete(Path.Combine(example, "src"));
            File.Delete(Path.Combine(example, ".hellforge-bundled.txt"));
            BundledMods.Sync(install);
            check(Directory.Exists(example), "A Vanilla Plus HellForge did not put there stays.");
        });

        test("Bundled mods count by their coopLevel, and a change of level splits players", () =>
        {
            string Player(string name, string dll, int level)
            {
                var install = new InstallLayout(Path.Combine(root, name));
                install.Create(SupportedBuild.Current.BuildId);
                var app = Directory.CreateDirectory(Path.Combine(BundledMods.Folder(install), "test.bundled")).FullName;
                File.WriteAllText(Path.Combine(app, ModCatalog.ManifestName), $$$"""
                    {"format":1,"id":"test.bundled","name":"Bundled","version":"1","gameplay":true,"coopLevel":{{{level}}},
                     "code":{"dll":"mod.dll","sdk":1}}
                    """);
                File.WriteAllText(Path.Combine(app, "mod.dll"), dll);
                var problems = BundledMods.Sync(install);
                var (mods, loadProblems) = ModCatalog.Load(install.Mods);
                check(problems.Count == 0 && loadProblems.Count == 0 && mods.Count == 1 && mods[0].CoopLevel == level,
                    $"{name}: the bundled mod loads: " + string.Join(" | ", problems.Concat(loadProblems)));
                return ModCatalog.Digest(mods);
            }
            var one = Player("bundled-level-a", "build one", 1);
            check(one == Player("bundled-level-b", "build two", 1), "Two bundled mods with the same coopLevel split friends by their files.");
            check(one != Player("bundled-level-c", "build one", 2), "A changed coopLevel kept the same modlist code.");
        });
    }
}
