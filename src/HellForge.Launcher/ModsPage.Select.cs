using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using HellForge.Core;

namespace HellForge.Launcher;

// The Mods page's search, filters and selection (docs/mods.md "Finding and changing several mods"). The filters only
// hide rows (ModFilter); while they hide any, dragging waits, as the hidden rows keep their places in the order. The
// ticked mods that are shown take Enable, Disable and Remove together, through the paths one row takes: its switch
// (ModSettings.SetEnabled, live when the session can take it) and REMOVE (ModBatch.Remove), under the same session lock.
public partial class MainWindow
{
    readonly HashSet<string> modsSelected = new(StringComparer.Ordinal);
    readonly Dictionary<string, (ModManifest Mod, Border Row, CheckBox Tick)> modTicks = new(StringComparer.Ordinal); // the rows drawn so far, with their ticks
    string? modsLastTicked; // where a Shift-click's range starts
    List<ModManifest>? bulkRemoveAsked; // the mods whose Remove... waits for its confirmation
    bool modsTicking; // the ticks being set from modsSelected, not clicked

    static readonly (ModFilter.State State, string Label)[] StateFilters =
        [(ModFilter.State.All, "On and off"), (ModFilter.State.On, "On"), (ModFilter.State.Off, "Off")];
    static readonly (ModFilter.Kind Kind, string Label)[] KindFilters =
    [
        (ModFilter.Kind.All, "Every kind"), (ModFilter.Kind.Gameplay, "Gameplay"), (ModFilter.Kind.PerPlayer, "Per player"),
        (ModFilter.Kind.ClientOnly, "Client only"), (ModFilter.Kind.Code, "Code"), (ModFilter.Kind.StatsOrData, "Stats or data"),
        (ModFilter.Kind.Cosmetic, "Cosmetic packs")
    ];

    void InitializeModSelection()
    {
        ModsStateFilter.ItemsSource = StateFilters.Select(f => f.Label).ToList();
        ModsStateFilter.SelectedIndex = 0;
        ModsKindFilter.ItemsSource = KindFilters.Select(f => f.Label).ToList();
        ModsKindFilter.SelectedIndex = 0;
        ModsSearchBox.TextChanged += (_, _) => FilterMods();
        ModsStateFilter.SelectionChanged += (_, _) => FilterMods();
        ModsKindFilter.SelectionChanged += (_, _) => FilterMods();
        ModsSelectAllButton.Click += (_, _) =>
        {
            modsSelected.UnionWith(ShownMods().Select(m => m.Id));
            ShowSelection();
        };
        ModsClearSelectionButton.Click += (_, _) =>
        {
            modsSelected.Clear();
            bulkRemoveAsked = null;
            ShowSelection();
        };
        ModsEnableSelectedButton.Click += (_, _) => SwitchSelected(true);
        ModsDisableSelectedButton.Click += (_, _) => SwitchSelected(false);
        ModsRemoveSelectedButton.Click += (_, _) =>
        {
            bulkRemoveAsked = SelectedMods();
            ShowSelection();
        };
    }

    bool ModsFiltered => (ModsSearchBox.Text ?? "").Trim().Length > 0 || ModsStateFilter.SelectedIndex > 0 || ModsKindFilter.SelectedIndex > 0;

    bool ModShown(ModManifest mod) => ModFilter.Matches(mod, ModsSearchBox.Text ?? "",
        StateFilters[Math.Max(0, ModsStateFilter.SelectedIndex)].State, KindFilters[Math.Max(0, ModsKindFilter.SelectedIndex)].Kind);

    // The shown mods in the page's order: its groups top first (GroupOf), each in load order.
    List<ModManifest> ShownMods() =>
        modsData is { Error: null } data ? [.. Enumerable.Range(0, 3).SelectMany(g => data.Mods.Where(m => GroupOf(m) == g)).Where(ModShown)] : [];

    List<ModManifest> SelectedMods() => [.. ShownMods().Where(m => modsSelected.Contains(m.Id))];

    // Called by DrawMods before it draws the rows: the selection keeps only mods still installed.
    void ShowModTools()
    {
        modTicks.Clear();
        if (modsData is { Error: null } data) modsSelected.IntersectWith(data.Mods.Select(m => m.Id));
        if (bulkRemoveAsked != null && modsData != null)
            bulkRemoveAsked = [.. bulkRemoveAsked.Where(m => modsData.Mods.Any(d => d.Id == m.Id))];
        ShowSelection();
        DrawModPresets();
    }

    // The tick at the start of a row, before its drag handle; the row hidden when the filters leave it out.
    Control WithTick(ModManifest mod, Border row, Control handle)
    {
        var tick = new CheckBox { IsChecked = modsSelected.Contains(mod.Id), MinWidth = 0, Padding = new(0), Margin = new(2, 0, 4, 0), VerticalAlignment = VerticalAlignment.Center };
        ToolTip.SetTip(tick, "Select, to change several mods at once. Shift-click selects a range.");
        tick.IsCheckedChanged += (_, _) =>
        {
            if (modsTicking) return;
            if (tick.IsChecked == true) modsSelected.Add(mod.Id); else modsSelected.Remove(mod.Id);
            modsLastTicked = mod.Id;
            ShowSelection();
        };
        // Shift on the tick selects the range; the tick would otherwise take the click first
        tick.AddHandler(PointerPressedEvent, (_, e) =>
        {
            if (!e.KeyModifiers.HasFlag(KeyModifiers.Shift)) return;
            e.Handled = true;
            ClickSelect(mod, range: true);
        }, RoutingStrategies.Tunnel);
        modTicks[mod.Id] = (mod, row, tick);
        row.IsVisible = ModShown(mod);
        var panel = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        panel.Children.Add(tick);
        panel.Children.Add(handle);
        return panel;
    }

    // Ctrl-click on a row toggles it, Shift-click selects from the last one ticked. Added before the row's drag, so such a
    // click neither drags nor opens the details (modDragged makes the name's tap skip it).
    void Selectable(Border row, ModManifest mod) => row.PointerPressed += (_, e) =>
    {
        var keys = e.KeyModifiers;
        if (!(keys.HasFlag(KeyModifiers.Control) || keys.HasFlag(KeyModifiers.Shift)) || !e.GetCurrentPoint(row).Properties.IsLeftButtonPressed) return;
        e.Handled = true;
        modDragged = true;
        ClickSelect(mod, range: keys.HasFlag(KeyModifiers.Shift));
    };

    void ClickSelect(ModManifest mod, bool range)
    {
        var shown = ShownMods();
        var from = shown.FindIndex(m => m.Id == modsLastTicked);
        var to = shown.FindIndex(m => m.Id == mod.Id);
        if (range && from >= 0 && to >= 0)
            modsSelected.UnionWith(shown.Skip(Math.Min(from, to)).Take(Math.Abs(to - from) + 1).Select(m => m.Id));
        else if (!modsSelected.Remove(mod.Id)) modsSelected.Add(mod.Id);
        modsLastTicked = mod.Id;
        ShowSelection();
    }

    void FilterMods()
    {
        foreach (var (mod, row, _) in modTicks.Values) row.IsVisible = ModShown(mod);
        ShowSelection();
    }

    // The bar above the list: what the filters show, what is selected, the actions, and Remove's confirmation.
    void ShowSelection()
    {
        modsTicking = true;
        foreach (var (id, (_, _, tick)) in modTicks) tick.IsChecked = modsSelected.Contains(id);
        modsTicking = false;
        var all = modsData is { Error: null } data ? data.Mods.Count : 0;
        var shown = ShownMods();
        var chosen = SelectedMods();
        var hidden = modsSelected.Count - chosen.Count;
        ModsSelectAllButton.IsEnabled = shown.Any(m => !modsSelected.Contains(m.Id));
        var text = ModsFiltered ? $"Showing {shown.Count} of {all} mods; clear the search and filters to drag mods into order. " : "";
        text += chosen.Count == 0 ? "Tick mods, or Ctrl-click and Shift-click rows, to change several at once." : $"{chosen.Count} selected.";
        if (hidden > 0) text += $" {hidden} more selected but hidden by the filters: left out.";
        ModsSelectionText.Text = text;
        var switches = paths.ModsFolder != null && (!modsLocked || LiveSwitches);
        ModsEnableSelectedButton.IsEnabled = switches && chosen.Any(m => !m.Enabled && m.Unsupported == null);
        ModsDisableSelectedButton.IsEnabled = switches && chosen.Any(m => m.Enabled && m.Unsupported == null);
        ModsRemoveSelectedButton.IsEnabled = !modsLocked && !modKitBusy && paths.InstallRoot != null && chosen.Any(ModBatch.Removable) && bulkRemoveAsked == null;
        ToolTip.SetShowOnDisabled(ModsRemoveSelectedButton, true);
        ToolTip.SetTip(ModsRemoveSelectedButton, modsLocked ? "Removing waits until the session ends: the game has the mods loaded." : "Deletes the selected mods' files (asks first).");
        ModsClearSelectionButton.IsVisible = modsSelected.Count > 0;
        ModsSelectionBar.IsVisible = chosen.Count > 0 || hidden > 0 || ModsFiltered || bulkRemoveAsked != null;
        DrawBulkRemove();
    }

    // Switches the selected mods with one write, as their rows' switches would; live while the session can take it.
    void SwitchSelected(bool on)
    {
        if (paths.ModsFolder == null || (modsLocked && !LiveSwitches)) return;
        var ids = SelectedMods().Where(m => m.Unsupported == null && m.Enabled != on).Select(m => m.Id).ToList();
        if (ids.Count == 0) return;
        try
        {
            ModSettings.SetEnabled(paths.ModsFolder, ids, on);
            Append($"Switched {ids.Count} mod{(ids.Count == 1 ? "" : "s")} {(on ? "on" : "off")}.", LauncherLine);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not save the mod switches: " + error.Message, Red); }
        if (LiveSwitches) ApplyLive();
        RefreshMods();
    }

    // Remove...'s one question for all the selected mods: what goes, and which stay because HellForge ships them.
    void DrawBulkRemove()
    {
        ModsRemovePanel.Children.Clear();
        ModsRemovePanel.IsVisible = bulkRemoveAsked != null && paths.InstallRoot != null;
        if (bulkRemoveAsked == null || paths.InstallRoot == null) return;
        var install = new InstallLayout(paths.InstallRoot);
        var going = bulkRemoveAsked.Where(ModBatch.Removable).ToList();
        var staying = bulkRemoveAsked.Where(m => !ModBatch.Removable(m)).ToList();
        ModsRemovePanel.Children.Add(new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Red, Text = going.Count == 0
            ? "None of the selected mods can be removed."
            : $"This deletes {going.Count} mod{(going.Count == 1 ? "" : "s")} permanently, sources included. Keep a copy of any you may want back:" });
        foreach (var mod in going)
            ModsRemovePanel.Children.Add(Translation.Kept(new TextBlock { Text = $"•  {mod.Name} {mod.Version}  ({ModInstaller.InstalledPath(install, mod)})",
                TextWrapping = TextWrapping.Wrap, FontSize = 12, Foreground = Light }));
        if (staying.Count > 0)
            ModsRemovePanel.Children.Add(new TextBlock { TextWrapping = TextWrapping.Wrap, FontSize = 12, Classes = { "muted" },
                Text = $"Kept, since HellForge ships them (switch them off instead): {string.Join(", ", staying.Select(m => m.Name))}." });
        var delete = new Button { Content = going.Count == 1 ? "Delete 1 mod" : $"Delete {going.Count} mods", Classes = { "danger" }, IsEnabled = !modsLocked && going.Count > 0 };
        var cancel = new Button { Content = "Cancel", Classes = { "ghost" } };
        delete.Click += async (_, _) =>
        {
            bulkRemoveAsked = null;
            delete.IsEnabled = false;
            await RemoveMods(install, going);
        };
        cancel.Click += (_, _) => { bulkRemoveAsked = null; ShowSelection(); };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        buttons.Children.Add(delete);
        buttons.Children.Add(cancel);
        ModsRemovePanel.Children.Add(buttons);
    }

    // Off the window's thread: a pack's folder can be large. One mod that can't go (a file open elsewhere) leaves the others going.
    async Task RemoveMods(InstallLayout install, List<ModManifest> mods)
    {
        if (modsLocked) return;
        try
        {
            var outcomes = await Task.Run(() => ModBatch.Remove(install, [.. mods.Select(m => m.Id)]));
            foreach (var outcome in outcomes)
            {
                var name = mods.FirstOrDefault(m => m.Id == outcome.Id)?.Name ?? outcome.Id;
                if (outcome.Error == null) { modsSelected.Remove(outcome.Id); Append($"Removed {name} ({outcome.Id}): {outcome.Path} is deleted.", Green); }
                else Append($"{name} was not removed: {outcome.Error}", Red);
            }
        }
        catch (Exception error) when (error is ArgumentException or InvalidDataException or IOException or UnauthorizedAccessException)
        {
            Append("The mods were not removed: " + error.Message, Red);
        }
        RefreshMods();
    }
}
