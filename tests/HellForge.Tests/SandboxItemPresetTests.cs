using System.Text;
using System.Text.Json;
using HellForge.Core;

static class SandboxItemPresetTests
{
    const string Item = "weapons/AR-11 Arbitrator", Other = "weapons/AR-23 Liberator";
    const string Name = "Shared \U0001f680";
    static readonly string First = 1.ToString("x32"), Second = 2.ToString("x32"), Third = 3.ToString("x32");

    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Sandboxed item preset saves and explicit deletes survive normal restart handoffs", () => RoundTrip(check, root));
        test("Typed-only and mixed item presets survive sandbox save, seed and exact deletion", () => TypedRoundTrip(check, root));
        test("Copied explosion values survive item-preset sandbox handoffs", () => ExplosionReferenceRoundTrip(check, root));
        test("Native area choices survive sandbox copy-back and seed", () => NativeAreaRoundTrip(check, root));
        test("Native area Stock presets use the field slot bounds", () => NativeAreaStockStrengths(check, root));
        test("Typed Stock strengths retain their own finite-float range across sandbox handoffs", () => TypedStockStrengths(check, root));
        test("A locked item preset store does not block unrelated sandbox saves", () => LockedItem(check, root));
        test("Sandboxed item presets refuse unsafe copy-back without touching protected saved files", () => Refusals(check, root));
    }

    static void TypedRoundTrip(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "typed-item-preset-handoff"));
        install.Create(SupportedBuild.Current.BuildId);
        var saved = Path.Combine(install.Mods, BundledMods.EditorFolder);
        Write(Preset(saved, Item, 'p', First), Document(Item, "Stock", 123));
        var a = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, a.Folder);

        Write(Preset(a.Folder, Item, 'q', First), TypedDocument(Name, false));
        Write(Preset(a.Folder, Item, 'q', Second), TypedDocument("Mixed", true));
        Write(Preset(a.Folder, Item, 'q', Third), TypedDocument("Stock", false));
        check(Finish(install, a, seeded) is { Saved: 2, Deleted: 0, Refused: 1 },
            "Both versions share names but the same scoped numeric and typed IDs cannot collide.");

        var b = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, b.Folder);
        var active = Preset(b.Folder, Item, 'q', First);
        check(seeded.Files.Count == 3 && File.ReadAllText(active).Contains("0xfedcba9876543210", StringComparison.Ordinal),
            "Reseeding retains the exact 64-bit source and typed-only snapshot.");
        File.Move(active, Preset(b.Folder, Item, 'r', First));
        Write(Preset(b.Folder, Item, 'p', Third), Document(Item, Name, 42));
        check(Finish(install, b, seeded) is { Saved: 1, Deleted: 1, Refused: 0 } &&
            !File.Exists(Preset(saved, Item, 'q', First)) && File.Exists(Preset(saved, Item, 'p', First)) &&
            File.Exists(Preset(saved, Item, 'p', Third)) && File.Exists(Preset(saved, Item, 'q', Second)),
            "A typed tombstone deletes only its exact snapshot and releases the name for a numeric save.");

        var c = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, c.Folder);
        var mixed = Preset(c.Folder, Item, 'q', Second);
        var untouched = File.ReadAllText(Preset(saved, Item, 'q', Second));
        File.Delete(mixed);
        Write(Preset(c.Folder, Item, 'r', Second), TypedDocument("Mixed", true).Replace("2.25", "3.5", StringComparison.Ordinal));
        Write(Preset(c.Folder, Item, 'p', 4.ToString("x32")), TypedDocument("Wrong format family", false));
        using var dupe = JsonDocument.Parse(TypedDocument("Duplicate slot", false));
        string row = dupe.RootElement.GetProperty("custom_status_overrides")[0].GetRawText();
        string duplicate = dupe.RootElement.GetRawText().Replace(row, row + "," + row, StringComparison.Ordinal);
        Write(Preset(c.Folder, Item, 'q', 5.ToString("x32")), duplicate);
        check(Finish(install, c, seeded) is { Saved: 0, Deleted: 0, Refused: 3 } &&
            File.ReadAllText(Preset(saved, Item, 'q', Second)) == untouched,
            "An altered typed tombstone, wrong file family and duplicated slot leave the prior snapshot byte-for-byte intact.");
    }


    static void ExplosionReferenceRoundTrip(Action<bool, string> check, string root)
    {
        const string grenade = "throwables/G-12 High Explosive";
        var install = new InstallLayout(Path.Combine(root, "named-explosion-preset-handoff"));
        install.Create(SupportedBuild.Current.BuildId);
        var first = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, first.Folder);
        var document = JsonSerializer.Serialize(new
        {
            format = "hellforge-item-preset", version = 1, item = grenade, name = "Field",
            fields = new[] { new { category = "throwables", target = "G-12 High Explosive", key = "throwable.explosion",
                value = "example.mod:cyan_field" } }
        });
        Write(Preset(first.Folder, grenade, 'p', First), document);
        check(Finish(install, first, seeded) is { Saved: 1, Refused: 0 }, "Sandbox accepts the named payload.");
        var next = Start(install);
        var loaded = SandboxItemPresets.Seed(install.Mods, next.Folder);
        check(loaded.Files.Count == 1 && File.ReadAllText(Preset(next.Folder, grenade, 'p', First))
            .Contains("\"value\":\"example.mod:cyan_field\"", StringComparison.Ordinal), "The saved declaration is restored verbatim.");
    }

    static void NativeAreaRoundTrip(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "native-area-preset-handoff"));
        install.Create(SupportedBuild.Current.BuildId);
        var first = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, first.Folder);
        var document = JsonSerializer.Serialize(new
        {
            format = "hellforge-item-preset", version = 2, item = Item, name = "Native field",
            fields = Array.Empty<object>(),
            custom_status_overrides = new object[]
            {
                new { delivery = "native-area", mod_source = "example.mod:field", slot = 0,
                    mode = "stock", stock_status = 11, strength = 42 },
                new { delivery = "native-area", mod_source = "example.mod:field", slot = 1,
                    mode = "empty", strength = 0 },
                new { delivery = "native-area", mod_source = "example.mod:field", slot = 3,
                    mode = "custom", name = "example.status:amber", strength = 2.25 }
            }
        });
        Write(Preset(first.Folder, Item, 'q', First), document);
        Write(Preset(first.Folder, Item, 'q', Second), document
            .Replace("native-area", "area", StringComparison.Ordinal)
            .Replace("Native field", "Unsupported field", StringComparison.Ordinal));
        check(Finish(install, first, seeded) is { Saved: 1, Refused: 1 }, "Native typed choices are saved; reserved area rejects them.");

        var next = Start(install);
        var loaded = SandboxItemPresets.Seed(install.Mods, next.Folder);
        var staged = Preset(next.Folder, Item, 'q', First);
        check(loaded.Files.Count == 1 && File.Exists(staged), "The next sandbox receives the native area snapshot.");
        if (!File.Exists(staged)) return;
        using var actual = JsonDocument.Parse(File.ReadAllText(staged));
        using var expected = JsonDocument.Parse(document);
        check(JsonElement.DeepEquals(actual.RootElement, expected.RootElement),
            "Stock buildup, explicit Empty and a nonadjacent custom choice retain their modes, values and exact source.");
    }

    static void NativeAreaStockStrengths(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "native-area-stock-bounds"));
        install.Create(SupportedBuild.Current.BuildId);
        var first = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, first.Folder);
        (uint Id, double Strength)[] cases = [(1, 0), (127, 1000), (0, 12), (128, 12),
            (1, -1), (1, 1001), (1, 2.5), (1, 2.00000001)];
        for (int i = 0; i < cases.Length; i++)
        {
            var (id, strength) = cases[i];
            var document = JsonSerializer.Serialize(new
            {
                format = "hellforge-item-preset", version = 2, item = Item, name = "Native Stock " + i,
                fields = Array.Empty<object>(),
                custom_status_overrides = new[] { new { delivery = "native-area", mod_source = "example.mod:field",
                    slot = 0, mode = "stock", stock_status = id, strength } }
            });
            Write(Preset(first.Folder, Item, 'q', (i + 1).ToString("x32")), document);
        }
        check(Finish(install, first, seeded) is { Saved: 2, Refused: 6 },
            "Native area accepts only stock IDs 1..127 and whole buildup 0..1000.");
    }

    static void TypedStockStrengths(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "typed-stock-preset-handoff"));
        install.Create(SupportedBuild.Current.BuildId);
        var first = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, first.Folder);
        double[] valid = [0, -4.25, 1500, 3.4e38];
        for (int i = 0; i < valid.Length; i++)
            Write(Preset(first.Folder, Item, 'q', (i + 1).ToString("x32")), TypedStockDocument("stock " + i, valid[i]));
        Write(Preset(first.Folder, Item, 'q', 5.ToString("x32")), TypedStockDocument("positive overflow", 3.5e38));
        Write(Preset(first.Folder, Item, 'q', 6.ToString("x32")), TypedStockDocument("negative overflow", -3.5e38));
        Write(Preset(first.Folder, Item, 'q', 7.ToString("x32")), TypedDocument("custom over limit", false)
            .Replace("2.25", "1000.25", StringComparison.Ordinal));
        Write(Preset(first.Folder, Item, 'q', 8.ToString("x32")), TypedDocument("custom rounded to zero", false)
            .Replace("2.25", "1e-50", StringComparison.Ordinal));
        Write(Preset(first.Folder, Item, 'q', 9.ToString("x32")), TypedStockDocument("nonzero empty", 1)
            .Replace("\"mode\":\"stock\",\"stock_status\":11", "\"mode\":\"empty\"", StringComparison.Ordinal));
        Write(Preset(first.Folder, Item, 'q', 10.ToString("x32")), TypedStockDocument("nonzero inherit", -1)
            .Replace("\"mode\":\"stock\",\"stock_status\":11", "\"mode\":\"inherit\"", StringComparison.Ordinal));
        Write(Preset(first.Folder, Item, 'q', 11.ToString("x32")), TypedStockDocument("above editor storage bound", 3.401e38));
        check(Finish(install, first, seeded) is { Saved: 4, Deleted: 0, Refused: 7 },
            "Stock zero, signed and over-custom-max values survive; overflow, editor-bound violations and invalid other modes are refused.");

        var next = Start(install);
        var loaded = SandboxItemPresets.Seed(install.Mods, next.Folder);
        check(loaded.Files.Count == valid.Length && loaded.Refused == 0, "Only the valid Stock snapshots are reseeded.");
        for (int i = 0; i < valid.Length; i++)
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Preset(next.Folder, Item, 'q', (i + 1).ToString("x32"))));
            var slot = doc.RootElement.GetProperty("custom_status_overrides")[0];
            check(slot.GetProperty("mode").GetString() == "stock" &&
                slot.GetProperty("stock_status").GetUInt32() == 11 &&
                slot.GetProperty("strength").GetDouble() == valid[i],
                "Stock round trip preserves choice, ID and exact decimal strength.");
        }
    }

    static string TypedStockDocument(string name, double strength) => JsonSerializer.Serialize(new
    {
        format = "hellforge-item-preset", version = 2, item = Item, name,
        fields = Array.Empty<object>(),
        custom_status_overrides = new[] { new { delivery = "hit", stock_source = 276, slot = 0, mode = "stock",
            stock_status = 11, strength } }
    });

    static string TypedDocument(string name, bool numeric) => JsonSerializer.Serialize(new
    {
        format = "hellforge-item-preset", version = 2, item = Item, name,
        fields = numeric ? [new { category = "weapons", target = Item, key = "damage.standard_damage", value = 120 }] :
            Array.Empty<object>(),
        custom_status_overrides = new[] { new { delivery = "spray", stock_source = "0xfedcba9876543210", slot = 1,
            mode = "custom", name = "example.status:amber", strength = 2.25 } }
    });

    static void LockedItem(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "item-preset-locked"));
        install.Create(SupportedBuild.Current.BuildId);
        var persistent = Path.Combine(install.Mods, BundledMods.EditorFolder);
        var existing = Preset(persistent, Item, 'p', First);
        Write(existing, Document(Item, "Existing", 125));
        var run = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, run.Folder);
        Write(Preset(run.Folder, Item, 'p', Second), Document(Item, "Locked", 150));
        Write(Preset(run.Folder, Other, 'p', Third), Document(Other, "Unrelated", 200));
        using var held = File.Open(Path.Combine(Path.GetDirectoryName(existing)!, "write.lock"),
            FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);

        var result = Finish(install, run, seeded);
        check(result is { Saved: 1, Deleted: 0, Refused: 1 }, "Only the locked item's change was refused.");
        check(File.Exists(Preset(persistent, Other, 'p', Third)), "The unrelated item's preset was saved.");
        check(!File.Exists(Preset(persistent, Item, 'p', Second)), "The locked item's new preset was not saved.");
        check(File.ReadAllText(existing) == Document(Item, "Existing", 125), "Lock contention did not change the existing preset.");
    }

    static void RoundTrip(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "item-preset-handoff"));
        install.Create(SupportedBuild.Current.BuildId);
        var persistent = Path.Combine(install.Mods, BundledMods.EditorFolder);
        var whole = Path.Combine(persistent, "presets", "Whole.hd2rpreset.json");
        var stats = Path.Combine(install.Mods, "zz.local.stats", "hellforge-stats.json");
        Write(whole, "{\"format\":\"hd2r-editor-preset\",\"name\":\"Whole\"}");
        Write(stats, "{\"format\":1}");
        var a = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, a.Folder);
        check(seeded.Files.Count == 0, "The first sandbox session starts with no item presets.");
        Write(Preset(a.Folder, Item, 'p', First), Document(Item, Name, 125));
        Write(Preset(a.Folder, Other, 'p', Second), Document(Other, Name, 250));
        var saved = Finish(install, a, seeded);
        check(saved is { Saved: 2, Deleted: 0, Refused: 0 }, "Both scoped presets were saved by the real session handoff.");

        var b = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, b.Folder);
        var staged = Preset(b.Folder, Item, 'p', First);
        check(seeded.Files.Count == 2 && File.ReadAllText(staged).Contains(Name, StringComparison.Ordinal),
            "The next session receives a readable UTF-8 snapshot without escaping its supplementary character.");
        var deletion = Preset(b.Folder, Item, 'd', First);
        File.Move(staged, deletion);
        Write(Preset(b.Folder, Item, 'p', Third), Document(Item, Name, 160));
        var changed = Finish(install, b, seeded);
        check(changed is { Saved: 1, Deleted: 1, Refused: 0 }, "Delete permits a new save of the same name on a new ID.");

        var c = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, c.Folder);
        check(seeded.Files.Count == 2 && !File.Exists(Preset(c.Folder, Item, 'p', First)) &&
            File.Exists(Preset(c.Folder, Item, 'p', Third)) && File.Exists(Preset(c.Folder, Other, 'p', Second)),
            "Deleted preset stays gone after restart; replacement and other item's preset remain.");
        check(File.ReadAllText(stats) == "{\"format\":1}" &&
            File.ReadAllText(whole) == "{\"format\":\"hd2r-editor-preset\",\"name\":\"Whole\"}",
            "The item-preset handoff does not write Local Stats or whole-editor presets.");
    }

    static void Refusals(Action<bool, string> check, string root)
    {
        var install = new InstallLayout(Path.Combine(root, "item-preset-refusals"));
        install.Create(SupportedBuild.Current.BuildId);
        var editor = Path.Combine(install.Mods, BundledMods.EditorFolder);
        var existing = Preset(editor, Item, 'p', First);
        Write(existing, Document(Item, "First", 125));
        var run = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, run.Folder);
        var first = Preset(run.Folder, Item, 'p', First);
        File.Delete(first);
        Write(Preset(run.Folder, Item, 'd', First), Document(Item, "First", 75));
        Write(Preset(run.Folder, Item, 'p', Second), Document(Other, "Wrong item", 42));
        Write(Preset(run.Folder, Item, 'p', Third), Document(Item, "first", 32));
        Write(Path.Combine(Path.GetDirectoryName(first)!, "arbitrary.json"), Document(Item, "Not a preset path", 12));
        if (OperatingSystem.IsLinux()) AddLinks(run.Folder, first);
        var refused = Finish(install, run, seeded);
        check(refused is { Saved: 0, Deleted: 0, Refused: 3 }, "Altered tombstone, wrong item and duplicate name were refused.");
        check(File.ReadAllText(existing) == Document(Item, "First", 125) && Directory.EnumerateFiles(Path.GetDirectoryName(existing)!, "p-*.json").Count() == 1,
            "Invalid or skipped session files cannot delete, replace or add a protected preset.");

        run = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, run.Folder);
        File.Delete(Preset(run.Folder, Item, 'p', First));
        var missing = Finish(install, run, seeded);
        check(missing is { Saved: 0, Deleted: 0, Refused: 0 } && File.Exists(existing),
            "A missing working copy without an explicit tombstone does not delete the durable preset.");

        run = Start(install);
        seeded = SandboxItemPresets.Seed(install.Mods, run.Folder);
        File.Delete(Preset(run.Folder, Item, 'p', First));
        Write(Preset(run.Folder, Item, 'd', First), Document(Item, "First", 125));
        Write(existing, Document(Item, "Changed elsewhere", 180));
        var conflict = Finish(install, run, seeded);
        check(conflict is { Saved: 0, Deleted: 0, Refused: 1 } && File.ReadAllText(existing) == Document(Item, "Changed elsewhere", 180),
            "A real tombstone must not remove a durable entry changed since seeding.");
    }

    static void AddLinks(string stats, string first)
    {
        var harmless = Path.Combine(stats, "ignore-test-file.json");
        Write(harmless, Document(Item, "Linked", 9));
        File.CreateSymbolicLink(Path.Combine(Path.GetDirectoryName(first)!, $"p-{4:x32}.json"), harmless);
        SandboxCopyBackTests.Native.Link(harmless, Path.Combine(Path.GetDirectoryName(first)!, $"p-{5:x32}.json"));
    }

    static (string Run, string Folder) Start(InstallLayout install)
    {
        var run = Path.Combine(install.Sessions, Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(run, "game", "userdata"));
        var stats = Directory.CreateDirectory(Path.Combine(run, "game", "sandbox-stats")).FullName;
        return (run, stats);
    }

    static SandboxItemPresets.Applied Finish(InstallLayout install, (string Run, string Folder) run, SandboxItemPresets.Seeded seeded)
    {
        var stats = run.Folder;
        if (OperatingSystem.IsLinux())
        {
            var staged = NativeSandboxCopyBack.Run(install, run.Run, "player");
            stats = Path.Combine(staged.Staging, "game", "sandbox-stats");
        }
        return SandboxItemPresets.Apply(stats, install.Mods, seeded);
    }

    static string Preset(string root, string item, char prefix, string id) =>
        Path.Combine(root, "presets", "items", "i-" + Convert.ToHexStringLower(Encoding.UTF8.GetBytes(item)), $"{prefix}-{id}.json");

    static string Document(string item, string name, int value) => JsonSerializer.Serialize(new
    {
        format = "hellforge-item-preset", version = 1, item, name,
        fields = new[] { new { category = "weapons", target = item, key = "damage.standard_damage", value } }
    });

    static void Write(string file, string text)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.WriteAllText(file, text);
    }
}
