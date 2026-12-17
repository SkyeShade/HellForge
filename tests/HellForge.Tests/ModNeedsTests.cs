using System.Text.Json;
using HellForge.Core;

// What mods' manifests need of each other (ModNeeds, ModVersion, ModDependencies): the "requires", "loadAfter" and
// "loadBefore" fields, how versions compare, each problem the Mods page and HellForge.Cli report, the order fix, and
// that none of it reaches the modlist code. Synthetic files only.
static class ModNeedsTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        test("A manifest's requires, loadAfter and loadBefore are read; without them a mod needs nothing", () =>
        {
            var needs = Parse(root, "needs-good", """
                "requires": {"owner.base": {"minVersion": "1.2.0"}, "owner.lib": {"version": "2.0.0"}, "owner.old": {"maxVersion": "0.9"},
                  "owner.any": {}, "owner.span": {"minVersion": "1.0", "maxVersion": "1.9.9"}},
                "loadAfter": ["owner.base", "owner.base"], "loadBefore": ["owner.patch"]
                """).Needs;
            check(needs.Requires.Count == 5 && needs.Requires[0] == new ModRequirement("owner.base", MinVersion: "1.2.0") &&
                needs.Requires[1].Version == "2.0.0" && needs.Requires[3].AnyVersion && needs.Requires[4].Range == "1.0 to 1.9.9",
                "The requirements were not read as written.");
            check(needs.LoadAfter.SequenceEqual(["owner.base"]) && needs.LoadBefore.SequenceEqual(["owner.patch"]), "loadAfter or loadBefore was not read, or kept a repeat.");
            check(Parse(root, "needs-none", "").Needs == ModNeeds.None, "A mod without the fields needs something.");
        });

        test("A malformed requires, loadAfter or loadBefore refuses the mod with the field's name", () =>
        {
            foreach (var (name, fields) in new[]
            {
                ("needs-list", "\"requires\": [\"owner.base\"]"),
                ("needs-string", "\"requires\": {\"owner.base\": \"1.0\"}"),
                ("needs-badid", "\"requires\": {\"Owner Base\": {}}"),
                ("needs-self", "\"requires\": {\"test.needs-self\": {}}"),
                ("needs-typo", "\"requires\": {\"owner.base\": {\"minimumVersion\": \"1.0\"}}"),
                ("needs-version", "\"requires\": {\"owner.base\": {\"minVersion\": \"latest\"}}"),
                ("needs-number", "\"requires\": {\"owner.base\": {\"version\": 1}}"),
                ("needs-both", "\"requires\": {\"owner.base\": {\"version\": \"1.0\", \"minVersion\": \"1.0\"}}"),
                ("needs-range", "\"requires\": {\"owner.base\": {\"minVersion\": \"2.0\", \"maxVersion\": \"1.0\"}}"),
                ("needs-after", "\"loadAfter\": \"owner.base\""),
                ("needs-after-item", "\"loadAfter\": [1]"),
                ("needs-after-self", "\"loadAfter\": [\"test.needs-after-self\"]"),
                ("needs-twice", "\"loadAfter\": [\"owner.base\"], \"loadBefore\": [\"owner.base\"]"),
                ("needs-many", "\"loadBefore\": [" + string.Join(",", Enumerable.Range(0, 33).Select(i => $"\"owner.m{i}\"")) + "]"),
            })
                reject(() => Parse(root, name, fields));
        });

        test("Versions compare by their numbers, a pre-release before its release, the build ignored", () =>
        {
            int Compare(string a, string b) => ModVersion.Parse(a).CompareTo(ModVersion.Parse(b));
            check(Compare("1.2", "1.2.0") == 0 && Compare("v1.2.0", "1.2.0") == 0 && Compare("1.02", "1.2") == 0 && Compare("1.0.0+abc", "1.0.0") == 0,
                "Equal versions did not compare equal.");
            check(Compare("1.10.0", "1.9.0") > 0 && Compare("2", "1.99.99") > 0 && Compare("0.6.9", "0.6.10") < 0 &&
                Compare("123456789012345678901", "99999999999999999999") > 0, "Numbers did not compare by value.");
            check(Compare("1.0.0-beta", "1.0.0") < 0 && Compare("1.0.0-alpha", "1.0.0-beta") < 0 && Compare("1.0.0-beta.2", "1.0.0-beta.11") < 0 &&
                Compare("1.0.0-1", "1.0.0-alpha") < 0 && Compare("1.0.0-beta", "1.0.0-beta.1") < 0, "Pre-releases did not compare as semantic versioning orders them.");
            foreach (var text in new[] { "", "latest", "1.", ".1", "1..2", "1.0-", "v", "1.0 beta", "1_0" })
                check(!ModVersion.TryParse(text, out _), $"\"{text}\" was taken as a version.");
            var span = new ModRequirement("x", MinVersion: "1.0", MaxVersion: "1.9.9");
            check(span.Accepts(ModVersion.Parse("1.0")) && span.Accepts(ModVersion.Parse("1.9.9")) && !span.Accepts(ModVersion.Parse("2.0")) &&
                !span.Accepts(ModVersion.Parse("1.0.0-rc.1")) && new ModRequirement("x", "1.0.0").Accepts(ModVersion.Parse("1.0")),
                "A requirement's bounds are not inclusive, or an exact version did not match its equal.");
        });

        test("A required mod that is missing, switched off or out of range is reported on the mod that needs it", () =>
        {
            var needs = new ModNeeds([new("owner.gone"), new("owner.off"), new("owner.old", MinVersion: "2.0"), new("owner.new", MaxVersion: "0.9"),
                new("owner.exact", "1.0.0"), new("owner.text", MinVersion: "1.0"), new("owner.fine", MinVersion: "1.0"), new("owner.anyoff")], [], []);
            var mods = new List<ModManifest>
            {
                Mod("owner.main", needs: needs), Mod("owner.off", enabled: false), Mod("owner.old", "1.9.9"), Mod("owner.new", "1.0"),
                Mod("owner.exact", "1.0.1"), Mod("owner.text", "build-7"), Mod("owner.fine", "1.0"), Mod("owner.anyoff", "x", enabled: false)
            };
            var problems = ModDependencies.Check(mods);
            check(problems.All(p => p.Mod == "owner.main" && p.FixOrder == null), "A problem was put on the wrong mod, or offered an order fix.");
            check(problems.Select(p => (p.Kind, p.Others[0])).SequenceEqual([(NeedKind.Missing, "owner.gone"), (NeedKind.Off, "owner.off"),
                (NeedKind.Version, "owner.old"), (NeedKind.Version, "owner.new"), (NeedKind.Version, "owner.exact"), (NeedKind.Version, "owner.text"),
                (NeedKind.Off, "owner.anyoff")]), "The problems are not one per unmet need, of the right kind: " + string.Join("; ", problems.Select(p => p.Text)));
            check(problems[0].Text.Contains("not installed") && problems[1].Text.Contains("switched off") && problems[2].Text.Contains("2.0 or later; 1.9.9 is installed") &&
                problems[5].Text.Contains("build-7"), "The texts do not say plainly what is wrong.");
            check(ModDependencies.Check([Mod("owner.main", enabled: false, needs: needs)]).Count == 0, "A mod that is off reported its needs.");
        });

        test("A broken loadAfter or loadBefore is reported with a fix that moves the declaring mod; a kept one is not", () =>
        {
            // top first: the top mod loads last, so a mod that loads after another sits above it
            var after = new ModNeeds([], ["owner.base"], []);
            var kept = ModDependencies.Check([Mod("owner.addon", needs: after), Mod("owner.base")]);
            check(kept.Count == 0, "An order that meets the need was reported.");
            var broken = ModDependencies.Check([Mod("owner.base"), Mod("owner.other"), Mod("owner.addon", needs: after)]);
            check(broken.Count == 1 && broken[0] is { Mod: "owner.addon", Kind: NeedKind.Order } && broken[0].Others.SequenceEqual(["owner.base"]) &&
                broken[0].FixOrder!.SequenceEqual(["owner.addon", "owner.base", "owner.other"]), "A broken loadAfter was not reported with a move above its mod.");
            var before = ModDependencies.Check([Mod("owner.patch", needs: new([], [], ["owner.top"])), Mod("owner.mid"), Mod("owner.top")]);
            check(before.Count == 1 && before[0] is { Mod: "owner.patch", Kind: NeedKind.Order } && before[0].FixOrder!.SequenceEqual(["owner.mid", "owner.top", "owner.patch"]),
                "A broken loadBefore was not reported with a move below its mod.");
            // the fix meets every need of the moved mod where one place does: above base, below top
            var both = ModDependencies.Check([Mod("owner.top"), Mod("owner.base"), Mod("owner.x"), Mod("owner.addon", needs: new([], ["owner.base"], ["owner.top"]))]);
            check(both.Count == 1 && both[0].FixOrder!.SequenceEqual(["owner.top", "owner.addon", "owner.base", "owner.x"]), "The fix broke the mod's other need.");
            check(ModDependencies.Check([Mod("owner.base", enabled: false), Mod("owner.addon", needs: after)]).Count == 0 &&
                ModDependencies.Check([Mod("owner.addon", needs: new([], ["owner.gone"], []))]).Count == 0, "An order need on a mod that is off or missing was reported.");
            var cross = ModDependencies.Check([Mod("owner.base"), Mod("owner.look", gameplay: false, needs: after)]);
            check(cross.Count == 1 && cross[0].Kind == NeedKind.Order && cross[0].FixOrder == null && cross[0].Text.Contains("different groups"),
                "A need across the page's groups offered a fix, or was not reported.");
        });

        test("A cycle reports every mod in it and offers no fix", () =>
        {
            var pair = ModDependencies.Check([Mod("owner.a", needs: new([], ["owner.b"], [])), Mod("owner.b", needs: new([], ["owner.a"], [])), Mod("owner.c")]);
            check(pair.Count == 2 && pair.All(p => p.Kind == NeedKind.Cycle && p.FixOrder == null) && pair[0].Mod == "owner.a" && pair[0].Others.SequenceEqual(["owner.b"]) &&
                pair[1].Mod == "owner.b" && pair[1].Others.SequenceEqual(["owner.a"]), "A two-mod cycle was not reported on both mods: " + string.Join("; ", pair.Select(p => p.Text)));
            // a loadBefore closes the circle as well as a loadAfter: a after b, b after c, a before c
            var circle = ModDependencies.Check([Mod("owner.a", needs: new([], ["owner.b"], ["owner.c"])), Mod("owner.b", needs: new([], ["owner.c"], [])), Mod("owner.c")]);
            check(circle.Count == 3 && circle.All(p => p.Kind == NeedKind.Cycle && p.Others.Count == 2) && circle[0].Text.Contains("in a circle"),
                "A three-mod cycle was not reported on each of its mods: " + string.Join("; ", circle.Select(p => p.Text)));
        });

        test("HellForge.Cli prints a problem as kind, mods, text and fixOrder", () =>
        {
            var problem = ModDependencies.Check([Mod("owner.base"), Mod("owner.addon", needs: new([], ["owner.base"], []))])[0];
            using var json = JsonDocument.Parse(JsonSerializer.Serialize(new { dependencyProblems = new[] { problem.Json() } }, CopyPreparer.JsonOptions));
            var item = json.RootElement.GetProperty("dependencyProblems")[0];
            check(item.EnumerateObject().Select(p => p.Name).SequenceEqual(["kind", "mods", "text", "fixOrder"]) && item.GetProperty("kind").GetString() == "order" &&
                item.GetProperty("mods")[0].GetString() == "owner.base" && item.GetProperty("fixOrder").GetArrayLength() == 2, "The JSON is not as documented: " + item);
            var missing = ModDependencies.Check([Mod("owner.addon", needs: new([new("owner.base")], [], []))])[0].Json();
            check(missing["kind"]!.GetValue<string>() == "missing" && missing["fixOrder"] == null, "A missing mod's JSON is not as documented.");
        });

        test("Needs and their problems leave the modlist code alone", () =>
        {
            // a coopLevel mod counts by its level: what friends compare sees neither the fields nor whether they are met
            var plain = Parse(root, "needs-digest", "\"coopLevel\": 1");
            var stated = Parse(root, "needs-digest", "\"coopLevel\": 1, \"requires\": {\"owner.base\": {\"version\": \"1.0\"}}, \"loadAfter\": [\"owner.base\"]");
            check(stated.Needs.Requires.Count == 1 && ModCatalog.Digest([plain]) == ModCatalog.Digest([stated]) &&
                ModCatalog.Digest([stated]) == ModCatalog.Digest([stated, Mod("owner.base", enabled: false) with { Gameplay = false }]),
                "A mod's needs, or an unmet one, changed the modlist code.");
        });
    }

    static ModManifest Mod(string id, string version = "1.0", bool enabled = true, bool gameplay = true, ModNeeds? needs = null) =>
        new(id, id, version, "", gameplay, Path.Combine(Path.GetTempPath(), "hf-needs-" + id), [], [], ["0123456789abcdef.patch_0"]) { Enabled = enabled, Needs = needs ?? ModNeeds.None };

    static ModManifest Parse(string root, string name, string fields)
    {
        var folder = Directory.CreateDirectory(Path.Combine(root, name, "data")).Parent!.FullName;
        File.WriteAllText(Path.Combine(folder, "data", "0123456789abcdef.patch_0"), "synthetic");
        File.WriteAllText(Path.Combine(folder, ModCatalog.ManifestName),
            "{\"format\":1,\"id\":\"test." + name + "\",\"name\":\"" + name + "\",\"version\":\"1\"" + (fields.Length > 0 ? "," + fields : "") + "}");
        return ModCatalog.Parse(folder, EntityProfile.Current);
    }
}
