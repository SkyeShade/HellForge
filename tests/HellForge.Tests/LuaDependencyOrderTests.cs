using HellForge.Core;
using HellForge.Core.GameData;

static class LuaDependencyOrderTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Lua dependency order keeps the saved settings and moves only declared providers", () =>
        {
            var folder = Path.Combine(root, "lua-dependency-order");
            ModManifest Make(string id, string? json = null, bool bingus = false)
            {
                var mod = Directory.CreateDirectory(Path.Combine(folder, id)).FullName;
                if (json != null) File.WriteAllText(Path.Combine(mod, "hd2runtime.json"), json);
                if (bingus) File.WriteAllText(Path.Combine(mod, "BingusSharedLoader-manifest.json"), "{}");
                return new(id, id, "1", "", false, mod, [], [], []) { Lua = json != null || bingus };
            }

            const string runtimeJson = """{"resource":"mods/skyeshade/hd2runtime","requires":{"bingus":{"api":1}}}""";
            const string modJson = """{"requires":{"hd2runtime":{"module":"mods/skyeshade/hd2runtime"}}}""";
            var before = Make("first");
            var addOn = Make("client", modJson);
            var middle = Make("middle");
            var runtime = Make("provider", runtimeJson);
            var tail = Make("last", """{"requires":{"hd2runtime":true,"bingus":null}}""");
            var bingus = Make("bingus", bingus: true);
            var none = new HashSet<string>(StringComparer.Ordinal);

            ModManifest[] launch = [before, addOn, middle, runtime, tail, bingus];
            ModSettings.SetOrder(folder, launch.Select(m => m.Id).Reverse().ToArray());
            var settingsPath = Path.Combine(folder, ModSettings.FileName);
            var saved = File.ReadAllBytes(settingsPath);
            var (ordered, problems) = LuaDependencyOrder.ForLaunch(launch, none);
            check(ordered.SequenceEqual([before, bingus, runtime, addOn, middle, tail]) && problems.Count == 0,
                "Declared transitive providers precede the caller; unrelated mods stay in order.");
            check(File.ReadAllBytes(settingsPath).SequenceEqual(saved) && launch.All(m => m.Enabled),
                "Launch ordering must not rewrite the user's saved priority or enabled switches.");

            check(LuaDependencyOrder.ForLaunch([bingus, runtime, tail], none).Ordered.SequenceEqual([bingus, runtime, tail]),
                "An already valid launch order is unchanged.");
            check(LuaDependencyOrder.ForLaunch([tail, runtime, bingus], none).Ordered.SequenceEqual([tail, bingus, runtime]),
                "Malformed requirement values must not create edges.");

            check(LuaDependencyOrder.ForLaunch([addOn, tail], none).Ordered.SequenceEqual([addOn, tail]),
                "An absent runtime must not move or disable an add-on.");
            var disabled = runtime with { Enabled = false };
            check(LuaDependencyOrder.ForLaunch([addOn, tail, disabled, bingus], none).Ordered.SequenceEqual([addOn, tail, disabled, bingus]),
                "A disabled runtime must not act as a provider.");

            var duplicate = Make("second-provider", runtimeJson);
            var ambiguous = LuaDependencyOrder.ForLaunch([addOn, tail, bingus, runtime, duplicate], none);
            check(ambiguous.Ordered.SequenceEqual([addOn, tail, bingus, runtime, duplicate]) &&
                ambiguous.Problems.Single().Contains("more than one HD2Runtime"),
                "Do not pick among duplicate providers.");

            var cycleBingus = Make("circular-bingus", modJson, bingus: true);
            var cycle = LuaDependencyOrder.ForLaunch([addOn, middle, runtime, cycleBingus], none);
            check(cycle.Ordered.SequenceEqual([addOn, middle, runtime, cycleBingus]) &&
                cycle.Problems.Single().Contains("cycle"), "A cycle must keep the full input order.");

            var host = LuaDependencyOrder.ForLaunch(launch, new HashSet<string> { addOn.Id, runtime.Id });
            check(host.Ordered.SequenceEqual(launch) && host.Problems.Single().Contains("host"),
                "Do not change an agreed host priority.");
            var local = LuaDependencyOrder.ForLaunch(launch, new HashSet<string> { before.Id, addOn.Id, middle.Id });
            check(local.Ordered.SequenceEqual([before, bingus, runtime, addOn, middle, tail]) && local.Problems.Count == 0,
                "Local providers can move without reordering the agreed host mods.");
        });
        test("Lua dependency order reaches deployed patch precedence without changing optional or unrelated order", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "lua-order-deployed"));
            install.Create(SupportedBuild.Current.BuildId);
            const string bundle = "9ba626afa44a3aa3";
            const string archive = bundle + ".patch_0";
            var addonKey = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash("mods/test/addon"));
            var runtimeKey = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash(LuaRuntimes.HD2RuntimeResource));
            ModManifest Make(string id, string spec, ResourceKey key, byte marker)
            {
                var folder = Path.Combine(install.Mods, id);
                var data = Directory.CreateDirectory(Path.Combine(folder, "data")).FullName;
                File.WriteAllText(Path.Combine(folder, "hd2runtime.json"), spec);
                var payload = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [key] = new([marker], [], []) });
                File.WriteAllBytes(Path.Combine(data, archive), payload.Archive);
                return new(id, id, "1", "", false, folder, [], [], [archive]) { Lua = true };
            }
            var addOn = Make("qa.addon", """{"requires":{"hd2runtime":{}},"optional":{"optionsMenu":{}}}""", addonKey, 3);
            var runtime = Make("qa.runtime", """{"resource":"mods/skyeshade/hd2runtime","requires":{"bingus":{}}}""", runtimeKey, 2);
            var bingus = Make("qa.bingus", "{}", new(ResourceTypes.Lua, 8), 1);
            File.WriteAllText(Path.Combine(bingus.Folder, "BingusSharedLoader-manifest.json"), "{}");
            var unrelated = Make("qa.first", "{}", addonKey, 4);
            var optionalMenu = Make("qa.menu", "{}", new(ResourceTypes.Lua, 10), 5);
            ModManifest[] savedLaunch = [unrelated, addOn, optionalMenu, runtime, bingus];
            ModSettings.SetOrder(install.Mods, savedLaunch.Select(m => m.Id).Reverse().ToArray());
            var settings = Path.Combine(install.Mods, ModSettings.FileName);
            var snapshot = File.ReadAllBytes(settings);
            var order = LuaDependencyOrder.ForLaunch(savedLaunch, new HashSet<string>());
            var staged = ModStaging.Stage(install, order.Ordered);
            var dataFolder = Path.Combine(install.Game, "data");
            var markers = staged.Select(name => ResourceArchive.Read(
                File.ReadAllBytes(Path.Combine(dataFolder, name)), [], []).Single().Value.Main[0]).ToArray();
            check(markers.SequenceEqual(new byte[] { 4, 1, 2, 3, 5 }), "Dispatched paths did not produce the checked patch precedence.");
            var foundAddon = staged.Reverse().Select(name => ResourceArchive.Read(
                File.ReadAllBytes(Path.Combine(dataFolder, name)), [], [])).First(contents => contents.ContainsKey(addonKey));
            check(foundAddon[addonKey].Main[0] == 3 && File.ReadAllBytes(settings).SequenceEqual(snapshot),
                "The expected entry must still win with descending patch discovery and the saved list must be unchanged.");
        });
    }
}
