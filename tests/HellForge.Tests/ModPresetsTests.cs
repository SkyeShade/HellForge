using HellForge.Core;
using HellForge.Core.GameData;

// Mod presets and mod lists (the Mods page's PRESETS card): a preset only switches and orders installed mods, names the
// missing ones, and is one write of hellforge-mods.json; a list exported and imported comes back as the same mods.
static class ModPresetsTests
{
    static void WriteMod(string folder, string id, string? url = null)
    {
        Directory.CreateDirectory(Path.Combine(folder, "data"));
        var link = url != null ? $$""","url":"{{url}}" """ : "";
        File.WriteAllText(Path.Combine(folder, ModCatalog.ManifestName),
            $$"""{"format":1,"id":"{{id}}","name":"{{id}} mod","version":"1.0.0","gameplay":false{{link}}}""");
        var (archive, _, _) = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts>
        {
            [new(ResourceTypes.Texture, 0x1234)] = new([1, 2, 3, 4], [], [])
        });
        File.WriteAllBytes(Path.Combine(folder, "data", "9ba626afa44a3aa3.patch_0"), archive);
    }

    static InstallLayout Install(string root, string name, params string[] ids)
    {
        var install = new InstallLayout(Path.Combine(root, name));
        install.Create("12345");
        foreach (var id in ids) WriteMod(Path.Combine(install.Mods, id.Replace('.', '-')), id, id == "test.one" ? "https://example.com/one" : null);
        return install;
    }

    static List<ModManifest> Mods(InstallLayout install) => ModCatalog.Load(install.Mods).Mods;
    static string Ids(IEnumerable<ModManifest> mods) => string.Join(",", mods.Select(m => m.Id));
    static string On(InstallLayout install) => Ids(Mods(install).Where(m => m.Enabled));

    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        // a wrong name is the caller's mistake (ArgumentException), which the harness's reject does not take
        static void Refused(Action action)
        {
            try { action(); }
            catch (ArgumentException) { return; }
            throw new Exception("Expected a refusal.");
        }

        test("A preset saves which mods are on and their order, and switching back restores both", () =>
        {
            var install = Install(root, "preset-switch", "test.one", "test.two", "test.three");
            ModSettings.SetOrder(install.Mods, ["test.three", "test.one", "test.two"]);
            ModSettings.SetEnabled(install.Mods, "test.two", false);
            var saved = ModPresets.Save(install.Mods, " Co-op night ", Mods(install));
            check(saved.Name == "Co-op night" && saved.On == 2 && saved.Mods.Count == 3, "Saved: " + saved);
            check(saved.Mods.Single(m => m.Id == "test.one").Url == "https://example.com/one", "The mod's link was not kept.");

            ModSettings.SetOrder(install.Mods, ["test.two", "test.one", "test.three"]);
            ModSettings.SetEnabled(install.Mods, ["test.two"], true);
            ModSettings.SetEnabled(install.Mods, ["test.three"], false);
            var plan = ModPresets.Compare(ModPresets.Read(install.Mods).Single(), Mods(install));
            check(Ids(plan.TurnOn) == "test.three" && Ids(plan.TurnOff) == "test.two" && plan.Reorders && plan.Missing.Count == 0,
                $"The plan is wrong: on {Ids(plan.TurnOn)}, off {Ids(plan.TurnOff)}, reorders {plan.Reorders}.");
            check(Ids(Mods(install)) == "test.two,test.one,test.three", "Comparing changed the mods.");

            var applied = ModPresets.Apply(install.Mods, "co-op NIGHT");
            check(applied.Changes, "Apply found nothing to change.");
            check(Ids(Mods(install)) == "test.three,test.one,test.two" && On(install) == "test.three,test.one", $"After the switch: {Ids(Mods(install))}, on {On(install)}.");
            check(!ModPresets.Compare(ModPresets.Read(install.Mods).Single(), Mods(install)).Changes, "Switching again would still change something.");
        });

        test("A preset never installs or deletes mods: one it names that is gone is missing, and new mods go off", () =>
        {
            var install = Install(root, "preset-missing", "test.one", "test.two");
            ModPresets.Save(install.Mods, "Both", Mods(install));
            ModBatch.Remove(install, ["test.one"]);
            WriteMod(Path.Combine(install.Mods, "test-new"), "test.new");
            var folders = Directory.GetDirectories(install.Mods).Length;
            var plan = ModPresets.Apply(install.Mods, "Both");
            check(plan.Missing.Select(m => m.Id).SequenceEqual(["test.one"]) && plan.Missing[0].Url == "https://example.com/one",
                "The missing mod was not named with its link.");
            check(Ids(plan.TurnOff) == "test.new" && On(install) == "test.two", "A mod new since the preset was not switched off: on " + On(install));
            check(Directory.GetDirectories(install.Mods).Length == folders, "Switching to a preset added or deleted mod folders.");
        });

        test("Presets are renamed and deleted by name, and a taken or empty name is refused", () =>
        {
            var install = Install(root, "preset-names", "test.one");
            ModPresets.Save(install.Mods, "First", Mods(install));
            ModPresets.Save(install.Mods, "Second", Mods(install));
            Refused(() => ModPresets.Rename(install.Mods, "First", "second"));
            Refused(() => ModPresets.Rename(install.Mods, "First", "  "));
            Refused(() => ModPresets.Rename(install.Mods, "Nope", "Third"));
            ModPresets.Rename(install.Mods, "first", "Third");
            check(string.Join(",", ModPresets.Read(install.Mods).Select(p => p.Name)) == "Third,Second", "Renaming lost the preset's place.");
            ModPresets.Save(install.Mods, "THIRD", Mods(install));
            check(ModPresets.Read(install.Mods).Count == 2, "Saving under a taken name added a preset instead of replacing it.");
            ModPresets.Delete(install.Mods, "second");
            Refused(() => ModPresets.Delete(install.Mods, "Second"));
            check(string.Join(",", ModPresets.Read(install.Mods).Select(p => p.Name)) == "THIRD", "Delete left: " + string.Join(",", ModPresets.Read(install.Mods).Select(p => p.Name)));
        });

        test("An unreadable presets file refuses changes instead of being written over", () =>
        {
            var install = Install(root, "preset-broken", "test.one");
            var path = Path.Combine(install.Mods, ModPresets.FileName);
            File.WriteAllText(path, "{ not json");
            reject(() => ModPresets.Read(install.Mods));
            reject(() => ModPresets.Save(install.Mods, "New", Mods(install)));
            check(File.ReadAllText(path) == "{ not json", "The broken file was written over.");
        });

        test("An exported mod list imports as a preset of the same mods, and the mods a friend lacks show as missing", () =>
        {
            var mine = Install(root, "list-mine", "test.one", "test.two", "test.three");
            ModSettings.SetOrder(mine.Mods, ["test.two", "test.one", "test.three"]);
            ModSettings.SetEnabled(mine.Mods, "test.three", false);
            var file = Path.Combine(root, "list-out", "friends" + ModList.Extension);
            ModList.Write(file, "Friday", Mods(mine));
            var text = File.ReadAllText(file);
            check(text.Contains("\"kind\": \"hellforge-mod-list\"") && !text.Contains("test.three") && !text.Contains(ModCatalog.LocalStatsId),
                "The list holds more than the enabled mods: " + text);

            var friend = Install(root, "list-friend", "test.two", "test.four");
            var imported = ModPresets.Add(friend.Mods, ModList.Read(file));
            check(imported.Name == "Friday" && imported.Mods.All(m => m.On) && string.Join(",", imported.Mods.Select(m => m.Id)) == "test.two,test.one",
                "Imported: " + string.Join(",", imported.Mods.Select(m => m.Id)));
            check(ModPresets.Add(friend.Mods, ModList.Read(file)).Name == "Friday (2)", "A second import did not get a name of its own.");
            var plan = ModPresets.Apply(friend.Mods, "Friday");
            check(plan.Missing.Select(m => m.Id).SequenceEqual(["test.one"]) && plan.Missing[0].Url == "https://example.com/one", "The missing mod or its link is wrong.");
            check(On(friend) == "test.two", "The friend's mods after the switch: " + On(friend));
        });

        test("A mod list from someone else keeps only valid ids, one-line names and https links", () =>
        {
            var file = Path.Combine(root, "list-odd.json");
            File.WriteAllText(file, """
                {"format":1,"kind":"hellforge-mod-list","name":"Line\none",
                 "mods":[{"id":"ok.mod","name":"Fine\u0007","url":"javascript:alert(1)"},{"id":"../bad"},{"id":"ok.mod"},{"name":"no id"}]}
                """);
            var preset = ModList.Read(file);
            check(preset.Name == "Line one" && preset.Mods.Count == 1 && preset.Mods[0].Name == "Fine" && preset.Mods[0].Url == null,
                $"Read: {preset.Name} / {string.Join(",", preset.Mods)}");
            File.WriteAllText(file, """{"format":1,"presets":[]}""");
            reject(() => ModList.Read(file));
        });

        test("The page's search and filters match name or id in any case, the switch state and the kind", () =>
        {
            var install = Install(root, "filter", "owner.alpha", "owner.beta");
            ModSettings.SetEnabled(install.Mods, "owner.beta", false);
            var mods = Mods(install);
            var alpha = mods.Single(m => m.Id == "owner.alpha");
            var beta = mods.Single(m => m.Id == "owner.beta");
            check(ModFilter.Matches(alpha, "ALPHA", ModFilter.State.All, ModFilter.Kind.All), "The name did not match in another case.");
            check(ModFilter.Matches(beta, "owner beta", ModFilter.State.All, ModFilter.Kind.All), "Two words of the id did not match.");
            check(!ModFilter.Matches(alpha, "beta", ModFilter.State.All, ModFilter.Kind.All), "Another mod's name matched.");
            check(ModFilter.Matches(alpha, "", ModFilter.State.On, ModFilter.Kind.All) && !ModFilter.Matches(beta, "", ModFilter.State.On, ModFilter.Kind.All),
                "The on filter is wrong.");
            check(ModFilter.Matches(beta, "", ModFilter.State.Off, ModFilter.Kind.StatsOrData) && ModFilter.Matches(beta, "", ModFilter.State.All, ModFilter.Kind.ClientOnly),
                "A data patch mod is not data, or a cosmetic mod not client-only.");
            check(!ModFilter.Matches(alpha, "", ModFilter.State.All, ModFilter.Kind.Gameplay) && !ModFilter.Matches(alpha, "", ModFilter.State.All, ModFilter.Kind.Code),
                "A cosmetic data mod counted as gameplay or code.");
        });

        test("Bulk switching from the page changes only the chosen mods, with one write", () =>
        {
            var install = Install(root, "bulk", "test.one", "test.two", "test.three");
            ModSettings.SetEnabled(install.Mods, ["test.one", "test.three"], false);
            var written = ModSettings.LastWritten;
            check(On(install) == "test.two", "Bulk off: on " + On(install));
            ModSettings.SetEnabled(install.Mods, ["test.one", "test.two", "test.three"], true);
            check(On(install) == "test.one,test.three,test.two", "Bulk on: on " + On(install));
            check(ModSettings.LastWritten != written, "The second bulk change was not written.");
        });
    }
}
