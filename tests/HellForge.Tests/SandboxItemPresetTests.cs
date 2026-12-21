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
        test("A locked item preset store does not block unrelated sandbox saves", () => UnavailableItem(check, root, locked: true));
        test("A failed writer open does not abort unrelated item copy-back", () => UnavailableItem(check, root, locked: false));
        test("Sandboxed item presets refuse unsafe copy-back without touching protected saved files", () => Refusals(check, root));
    }

    static void UnavailableItem(Action<bool, string> check, string root, bool locked)
    {
        var install = new InstallLayout(Path.Combine(root, locked ? "item-preset-locked" : "item-preset-busy-directory"));
        install.Create(SupportedBuild.Current.BuildId);
        var persistent = Path.Combine(install.Mods, BundledMods.EditorFolder);
        var existing = Preset(persistent, Item, 'p', First);
        Write(existing, Document(Item, "Existing", 125));
        var run = Start(install);
        var seeded = SandboxItemPresets.Seed(install.Mods, run.Folder);
        Write(Preset(run.Folder, Item, 'p', Second), Document(Item, "Locked", 150));
        Write(Preset(run.Folder, Other, 'p', Third), Document(Other, "Unrelated", 200));
        var writer = Path.Combine(Path.GetDirectoryName(existing)!, "write.lock");
        if (!locked) Directory.CreateDirectory(writer);
        using var held = locked ? File.Open(writer, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None) : null;

        var result = Finish(install, run, seeded);
        check(result is { Saved: 1, Deleted: 0, Refused: 1 }, "Only the unavailable item's change was refused.");
        check(File.Exists(Preset(persistent, Other, 'p', Third)), "The unrelated item's preset was saved.");
        check(!File.Exists(Preset(persistent, Item, 'p', Second)), "The unavailable item's new preset was not saved.");
        check(File.ReadAllText(existing) == Document(Item, "Existing", 125), "Writer failure did not change the existing preset.");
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
