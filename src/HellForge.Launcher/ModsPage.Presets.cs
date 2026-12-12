using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using HellForge.Core;

namespace HellForge.Launcher;

// The Mods page's PRESETS card (ModPresets, ModList; docs/mods.md "Presets and mod lists"): save the mods as they are
// under a name, switch to one after seeing what changes, rename and delete them, and export or import a mod list. Every
// change but Export waits for the session to end: the session holds the presets file read-only (ModsHold), and a
// preset changes the order, which a running session keeps.
public partial class MainWindow
{
    bool presetsOpen;
    string? presetShown, presetRenaming, presetDeleting; // the preset whose plan, rename box or delete question is open
    string presetsNote = "";
    string presetName = "", presetRename = ""; // typed into the boxes, kept when the page draws again (a status line, the folder changing)
    IBrush presetsNoteColour = Light;

    void InitializeModPresets()
    {
        ModPresetsButton.IsEnabled = paths.ModsFolder != null;
        ToolTip.SetTip(ModPresetsButton, "Save your mod set under a name, switch between sets, and share a mod list.");
        ModPresetsButton.Click += (_, _) =>
        {
            presetsOpen = !presetsOpen;
            DrawModPresets();
        };
    }

    void PresetsSay(string text, IBrush colour)
    {
        presetsNote = text;
        presetsNoteColour = colour;
        Append(text, colour == Red ? Red : LauncherLine);
    }

    // Drawn with the page (ShowModTools) and after the card's own changes; reads nothing from disk.
    void DrawModPresets()
    {
        ModPresetsCard.IsVisible = presetsOpen && paths.ModsFolder != null;
        ModPresetsPanel.Children.Clear();
        if (!ModPresetsCard.IsVisible || paths.ModsFolder == null) return;
        var data = modsData is { Error: null } d ? d : null;
        var presets = data?.Presets ?? [];
        var locked = modsLocked || data == null || data.PresetsError != null;

        var header = new DockPanel();
        var tools = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        var export = new Button { Content = "Export list...", Classes = { "flat" }, IsEnabled = data != null };
        ToolTip.SetTip(export, "Write the mods that are on to a file a friend can read and import.");
        export.Click += async (_, _) => await ExportModList();
        var import = new Button { Content = "Import list...", Classes = { "flat" }, IsEnabled = !locked };
        ToolTip.SetTip(import, "Make a preset from a friend's mod list. It installs nothing: mods you lack show as missing.");
        import.Click += async (_, _) => await ImportModList();
        var close = new Button { Content = "Close", Classes = { "flat" } };
        close.Click += (_, _) => { presetsOpen = false; DrawModPresets(); };
        tools.Children.Add(export);
        tools.Children.Add(import);
        tools.Children.Add(close);
        DockPanel.SetDock(tools, Dock.Right);
        header.Children.Add(tools);
        header.Children.Add(new TextBlock { Text = "PRESETS", Classes = { "h2" }, Margin = new(0), VerticalAlignment = VerticalAlignment.Center });
        ModPresetsPanel.Children.Add(header);
        ModPresetsPanel.Children.Add(new TextBlock { TextWrapping = TextWrapping.Wrap, Classes = { "muted" }, Text = modsLocked
            ? "Presets wait until the session ends: the game keeps the mods it started with."
            : "A preset keeps which mods are on and their order. Switching to one never installs or deletes a mod." });
        if (data?.PresetsError is { } broken) ModPresetsPanel.Children.Add(new TextBlock { Text = broken, TextWrapping = TextWrapping.Wrap, Foreground = Red });

        var name = new TextBox { Watermark = "Name for the mods as they are now", MaxLength = ModPresets.MaxName, MinWidth = 260, IsEnabled = !locked };
        var save = new Button { Content = "Save", Classes = { "ghost" }, IsEnabled = false, Margin = new(10, 0, 0, 0) };
        name.TextChanged += (_, _) =>
        {
            presetName = name.Text ?? "";
            var typed = presetName.Trim();
            save.IsEnabled = !locked && typed.Length > 0;
            save.Content = ModPresets.Find(presets, typed) != null ? "Replace" : "Save";
        };
        name.Text = presetName;
        save.Click += (_, _) => Act(() =>
        {
            var preset = ModPresets.Save(paths.ModsFolder!, name.Text ?? "", data!.Mods);
            presetName = "";
            PresetsSay($"Saved preset {preset.Name}: {preset.On} of {preset.Mods.Count} mods on.", Green);
        });
        var saveRow = new DockPanel();
        DockPanel.SetDock(save, Dock.Right);
        saveRow.Children.Add(save);
        saveRow.Children.Add(name);
        ModPresetsPanel.Children.Add(saveRow);
        if (presetsNote.Length > 0) ModPresetsPanel.Children.Add(new TextBlock { Text = presetsNote, TextWrapping = TextWrapping.Wrap, Foreground = presetsNoteColour, FontSize = 12 });
        if (presets.Count == 0 && data?.PresetsError == null)
            ModPresetsPanel.Children.Add(new TextBlock { Text = "No presets yet.", Classes = { "muted" }, FontSize = 12 });
        foreach (var preset in presets) ModPresetsPanel.Children.Add(PresetRow(preset, data!, locked));
    }

    // A preset's line, and under it whichever of its plan, rename box or delete question is open.
    Control PresetRow(ModPresets.Preset preset, ModsPageData data, bool locked)
    {
        var plan = ModPresets.Compare(preset, data.Mods);
        var panel = new StackPanel { Spacing = 6, Margin = new(0, 6, 0, 0) };
        var row = new DockPanel();
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        var show = new Button { Content = "Switch to...", Classes = { "ghost" }, IsEnabled = !locked };
        show.Click += (_, _) => { presetShown = presetShown == preset.Name ? null : preset.Name; presetRenaming = presetDeleting = null; DrawModPresets(); };
        var rename = new Button { Content = "Rename", Classes = { "flat" }, IsEnabled = !locked };
        rename.Click += (_, _) => { presetRenaming = presetRename = preset.Name; presetShown = presetDeleting = null; DrawModPresets(); };
        var delete = new Button { Content = "Delete", Classes = { "flat" }, IsEnabled = !locked };
        delete.Click += (_, _) => { presetDeleting = preset.Name; presetShown = presetRenaming = null; DrawModPresets(); };
        buttons.Children.Add(show);
        buttons.Children.Add(rename);
        buttons.Children.Add(delete);
        DockPanel.SetDock(buttons, Dock.Right);
        row.Children.Add(buttons);
        var text = new StackPanel { Spacing = 1, VerticalAlignment = VerticalAlignment.Center };
        text.Children.Add(Translation.Kept(new TextBlock { Text = preset.Name, FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap }));
        text.Children.Add(new TextBlock { FontSize = 12, Classes = { "muted" }, Text = $"{preset.On} mod{(preset.On == 1 ? "" : "s")} on" +
            (plan.Missing.Count > 0 ? $" · {plan.Missing.Count} not installed" : "") + (plan.Changes ? "" : " · matches your mods") });
        row.Children.Add(text);
        panel.Children.Add(row);
        if (presetShown == preset.Name) panel.Children.Add(PresetPlan(plan, locked));
        if (presetRenaming == preset.Name) panel.Children.Add(PresetRename(preset, locked));
        if (presetDeleting == preset.Name) panel.Children.Add(PresetDelete(preset, locked));
        return panel;
    }

    // What switching changes, before it is done: mods switched on and off, the order, and the mods it lacks.
    Control PresetPlan(ModPresets.Plan plan, bool locked)
    {
        var box = new StackPanel { Spacing = 4 };
        static string Names(List<ModManifest> mods) => string.Join(", ", mods.Select(m => m.Name));
        if (!plan.Changes) box.Children.Add(new TextBlock { Text = "Your mods already match this preset.", FontSize = 12, Foreground = Light });
        if (plan.TurnOn.Count > 0) box.Children.Add(PlanLine("Switches on: " + Names(plan.TurnOn), Green));
        if (plan.TurnOff.Count > 0) box.Children.Add(PlanLine("Switches off: " + Names(plan.TurnOff), Orange));
        if (plan.Reorders) box.Children.Add(PlanLine("Changes the load order to the preset's.", Light));
        if (plan.Missing.Count > 0)
        {
            box.Children.Add(PlanLine("Not installed, so left out (add them with Add mods..., then switch again):", Gold));
            foreach (var missing in plan.Missing)
            {
                var line = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new(12, 0, 0, 0) };
                line.Children.Add(Translation.Kept(new TextBlock { Text = $"{missing.Name} {missing.Version} ({missing.Id})", FontSize = 12, Foreground = Light, VerticalAlignment = VerticalAlignment.Center }));
                if (missing.Url is { } url)
                {
                    var get = new Button { Content = "GET IT", Classes = { "flat" }, FontSize = 11, Padding = new(4, 0) };
                    ToolTip.SetTip(get, url);
                    get.Click += (_, _) => OpenLink(url);
                    line.Children.Add(get);
                }
                box.Children.Add(line);
            }
        }
        var apply = new Button { Content = "Switch", Classes = { "primary" }, IsEnabled = !locked && plan.Changes };
        var cancel = new Button { Content = "Cancel", Classes = { "ghost" } };
        apply.Click += async (_, _) => await SwitchPreset(plan.Preset.Name);
        cancel.Click += (_, _) => { presetShown = null; DrawModPresets(); };
        box.Children.Add(Buttons(apply, cancel));
        return Framed(box);
    }

    static TextBlock PlanLine(string text, IBrush colour) => new() { Text = text, FontSize = 12, Foreground = colour, TextWrapping = TextWrapping.Wrap };

    Control PresetRename(ModPresets.Preset preset, bool locked)
    {
        var box = new StackPanel { Spacing = 6 };
        var name = new TextBox { Text = presetRename, MaxLength = ModPresets.MaxName, IsEnabled = !locked };
        name.TextChanged += (_, _) => presetRename = name.Text ?? "";
        var save = new Button { Content = "Rename", Classes = { "primary" }, IsEnabled = !locked };
        var cancel = new Button { Content = "Cancel", Classes = { "ghost" } };
        save.Click += (_, _) => Act(() =>
        {
            ModPresets.Rename(paths.ModsFolder!, preset.Name, name.Text ?? "");
            presetRenaming = null;
            PresetsSay($"Renamed preset {preset.Name} to {ModPresets.CheckName(name.Text ?? "")}.", Green);
        });
        cancel.Click += (_, _) => { presetRenaming = null; DrawModPresets(); };
        box.Children.Add(name);
        box.Children.Add(Buttons(save, cancel));
        return Framed(box);
    }

    Control PresetDelete(ModPresets.Preset preset, bool locked)
    {
        var box = new StackPanel { Spacing = 6 };
        box.Children.Add(new TextBlock { Text = $"Delete the preset {preset.Name}? Your mods stay as they are.", FontSize = 12, TextWrapping = TextWrapping.Wrap });
        var delete = new Button { Content = "Delete preset", Classes = { "danger" }, IsEnabled = !locked };
        var cancel = new Button { Content = "Cancel", Classes = { "ghost" } };
        delete.Click += (_, _) => Act(() =>
        {
            ModPresets.Delete(paths.ModsFolder!, preset.Name);
            presetDeleting = null;
            PresetsSay($"Deleted preset {preset.Name}.", Green);
        });
        cancel.Click += (_, _) => { presetDeleting = null; DrawModPresets(); };
        box.Children.Add(Buttons(delete, cancel));
        return Framed(box);
    }

    static StackPanel Buttons(params Button[] buttons)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10, Margin = new(0, 4, 0, 0) };
        foreach (var button in buttons) row.Children.Add(button);
        return row;
    }

    static Border Framed(Control child) =>
        new() { BorderBrush = Solid("#282C33"), BorderThickness = new(1), CornerRadius = new(4), Padding = new(12, 10), Child = child };

    // A change of the presets file, then the page loaded again (the file's watcher would too, a moment later).
    void Act(Action change)
    {
        if (paths.ModsFolder == null || modsLocked) return;
        try { change(); }
        catch (Exception error) when (error is ArgumentException or InvalidDataException or IOException or UnauthorizedAccessException)
        {
            PresetsSay(Privacy.Scrub(error.Message), Red);
        }
        DrawModPresets();
        RefreshMods();
    }

    // Read again off the window's thread as the folder is now, then one write of the mod settings (ModPresets.Apply).
    async Task SwitchPreset(string name)
    {
        if (paths.ModsFolder == null || modsLocked) return;
        var folder = paths.ModsFolder;
        try
        {
            var plan = await Task.Run(() => ModPresets.Apply(folder, name));
            presetShown = null;
            var parts = new List<string>();
            if (plan.TurnOn.Count > 0) parts.Add($"{plan.TurnOn.Count} on");
            if (plan.TurnOff.Count > 0) parts.Add($"{plan.TurnOff.Count} off");
            if (plan.Reorders) parts.Add("order changed");
            PresetsSay($"Switched to preset {plan.Preset.Name}: " + (parts.Count > 0 ? string.Join(", ", parts) : "nothing to change") +
                (plan.Missing.Count > 0 ? $". Not installed: {string.Join(", ", plan.Missing.Select(m => m.Name))}." : "."), Green);
        }
        catch (Exception error) when (error is ArgumentException or InvalidDataException or IOException or UnauthorizedAccessException)
        {
            PresetsSay("The preset was not switched: " + Privacy.Scrub(error.Message), Red);
        }
        DrawModPresets();
        RefreshMods();
    }

    async Task ExportModList()
    {
        if (modsData is not { Error: null } data) return;
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = Translation.T("Export the mods that are on"),
            SuggestedFileName = "my-mods" + ModList.Extension,
            DefaultExtension = "json",
            FileTypeChoices = [new FilePickerFileType("HellForge mod list") { Patterns = ["*.json"] }],
        });
        if (file?.TryGetLocalPath() is not { } path) return;
        try
        {
            var name = Path.GetFileName(path).EndsWith(ModList.Extension, StringComparison.OrdinalIgnoreCase) ? Path.GetFileName(path)[..^ModList.Extension.Length] : Path.GetFileNameWithoutExtension(path);
            ModList.Write(path, name.Trim().Length > 0 ? name : "My mods", data.Mods);
            PresetsSay($"Exported {ModList.Exported(data.Mods).Count} mods to {path}. A friend imports it with Presets, Import list.", Green);
            if (OperatingSystem.IsWindows()) ShowFile(path);
        }
        catch (Exception error) when (error is ArgumentException or IOException or UnauthorizedAccessException)
        {
            PresetsSay("The mod list was not exported: " + Privacy.Scrub(error.Message), Red);
        }
        DrawModPresets();
    }

    // The imported list becomes a preset and its plan opens at once: what switching to it would change, missing mods included.
    async Task ImportModList()
    {
        if (paths.ModsFolder == null || modsLocked) return;
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = Translation.T("Import a mod list as a preset"),
            AllowMultiple = false,
            FileTypeFilter = [new FilePickerFileType("HellForge mod list") { Patterns = ["*.json"] }]
        });
        if (files.Count == 0 || files[0].TryGetLocalPath() is not { } path) return;
        Act(() =>
        {
            var preset = ModPresets.Add(paths.ModsFolder!, ModList.Read(path));
            presetShown = preset.Name;
            PresetsSay($"Imported {Path.GetFileName(path)} as preset {preset.Name}: {preset.Mods.Count} mods. Switch to it to use them.", Green);
        });
    }
}
