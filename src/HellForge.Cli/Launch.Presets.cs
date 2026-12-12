using HellForge.Core;

// The Mods page's presets and mod lists for other launchers (ModPresets, ModList; docs/external-launchers.md "Presets").
// Changes wait for the session to end, as the page's do: a session holds the mods folder read-only (ModsHold).
static partial class Launch
{
    // mod-presets: every preset with what switching to it would change now.
    public static object ModPresetsList(Dictionary<string, string> options)
    {
        var install = Install(options);
        var mods = ModCatalog.Load(install.Mods).Mods;
        return new
        {
            presets = ModPresets.Read(install.Mods).Select(p => PresetJson(p, mods)),
            file = Path.Combine(install.Mods, ModPresets.FileName)
        };
    }

    // mod-preset --name <name> with one of --save yes, --apply yes, --rename <new name> or --delete yes.
    public static object ModPreset(Dictionary<string, string> options, string name)
    {
        var install = Install(options);
        string[] actions = ["--save", "--apply", "--rename", "--delete"];
        var chosen = actions.Where(options.ContainsKey).ToList();
        if (chosen.Count != 1) throw new ArgumentException("Give one of --save yes, --apply yes, --rename <new name> or --delete yes.");
        if (chosen[0] != "--rename" && options[chosen[0]] != "yes") throw new ArgumentException($"{chosen[0]} takes yes.");
        NoSession();
        switch (chosen[0])
        {
            case "--save":
                var mods = ModCatalog.Load(install.Mods).Mods;
                return PresetJson(ModPresets.Save(install.Mods, name, mods), mods);
            case "--apply":
                var plan = ModPresets.Apply(install.Mods, name);
                return new { applied = plan.Changes, changes = PlanJson(plan) };
            case "--rename":
                ModPresets.Rename(install.Mods, name, options["--rename"]);
                return new { renamed = name, to = ModPresets.CheckName(options["--rename"]) };
            default:
                ModPresets.Delete(install.Mods, name);
                return new { deleted = name };
        }
    }

    // mod-list --export <file> [--name <name>] writes the enabled mods for a friend; --import <file> saves a list as a preset.
    public static object ModListCommand(Dictionary<string, string> options)
    {
        var install = Install(options);
        if (options.ContainsKey("--export") == options.ContainsKey("--import")) throw new ArgumentException("Give --export <file> or --import <file>.");
        if (options.TryGetValue("--export", out var export))
        {
            var mods = ModCatalog.Load(install.Mods).Mods;
            var path = Path.GetFullPath(export);
            ModList.Write(path, options.GetValueOrDefault("--name") ?? "My mods", mods);
            return new { exported = path, mods = ModList.Exported(mods).Select(m => m.Id) };
        }
        NoSession();
        var list = ModList.Read(options["--import"]);
        var preset = ModPresets.Add(install.Mods, options.TryGetValue("--name", out var named) ? list with { Name = named } : list);
        return PresetJson(preset, ModCatalog.Load(install.Mods).Mods);
    }

    static object PresetJson(ModPresets.Preset preset, IReadOnlyList<ModManifest> mods)
    {
        var installed = mods.Select(m => m.Id).ToHashSet(StringComparer.Ordinal);
        return new
        {
            preset.Name, on = preset.On,
            mods = preset.Mods.Select(e => new { e.Id, e.Name, e.Version, e.On, e.Url, installed = installed.Contains(e.Id) }),
            changes = PlanJson(ModPresets.Compare(preset, mods))
        };
    }

    static object PlanJson(ModPresets.Plan plan) => new
    {
        turnOn = plan.TurnOn.Select(m => m.Id),
        turnOff = plan.TurnOff.Select(m => m.Id),
        plan.Reorders,
        missing = plan.Missing.Select(e => new { e.Id, e.Name, e.Version, e.Url })
    };
}
