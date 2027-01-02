using Avalonia.Controls;
using Avalonia.Layout;
using HellForge.Core;

namespace HellForge.Launcher;

// MainWindow's Settings > MISSION PICKUPS: two pages (MissionPickupSettings), the one shown being the one piles pay by, as in
// MISSION REWARDS. Default Pickups has nothing to set: HellForge's own amounts, and the changes of the mods that are on
// (ModRewards), which it names. Custom Pickups is the player's alone: a box for each amount a pile can pay, with how often
// that amount comes above it, and one for each kind of sample a High-Value Pickup is worth. The boxes show the defaults until
// one is changed; mission-pickups.json keeps only changes.
public partial class MainWindow
{
    static readonly string[] PickupLabels = ["Forge Credits", "Medals", "Requisition"];
    static readonly int[] PickupIncrement = [5, 1, 10];
    readonly NumericUpDown[][] pickupBoxes = [new NumericUpDown[4], new NumericUpDown[3], new NumericUpDown[3]];
    readonly NumericUpDown[] highValueBoxes = new NumericUpDown[3];
    MissionPickupSettings pickups = new();
    bool updatingPickupsUi;

    string MissionPickupsFile => MissionPickupSettings.PathFor(paths.HostRoot);

    void InitializeMissionPickups()
    {
        foreach (var kind in Enum.GetValues<PickupKind>()) AddPickupRow(kind);
        AddHighValueRow();
        DefaultPickupsTab.Click += (_, _) => ChooseCustomPickups(false);
        CustomPickupsTab.Click += (_, _) => ChooseCustomPickups(true);
        MissionPickupsDefaultButton.Click += (_, _) => ApplyMissionPickupPreset(new MissionPickupTable());
        MissionPickupsAcceleratedButton.Click += (_, _) => ApplyMissionPickupPreset(MissionPickupTable.AcceleratedPickups());
        LoadMissionPickups();
    }

    // Two grid rows per kind: how often each amount comes, then the kind's name and its boxes.
    void AddPickupRow(PickupKind kind)
    {
        var row = AddPickupRows(PickupLabels[(int)kind]);
        for (var tier = 0; tier < MissionPickupTable.Tiers(kind); tier++)
        {
            var amount = tier;
            pickupBoxes[(int)kind][tier] = AddPickupBox(row, tier, MissionPickupTable.Chance(kind, tier) + "% of piles", PickupIncrement[(int)kind], MissionPickupTable.Max(kind), () => PickupChanged(kind, amount));
        }
    }

    void AddHighValueRow()
    {
        var row = AddPickupRows("High-Value Pickups");
        foreach (var kind in Enum.GetValues<SampleKind>())
            highValueBoxes[(int)kind] = AddPickupBox(row, (int)kind, kind + " samples", 1, MissionPickupTable.MaxSamples(kind), () => HighValueChanged(kind));
    }

    int AddPickupRows(string label)
    {
        var row = MissionPickupsGrid.RowDefinitions.Count;
        MissionPickupsGrid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        MissionPickupsGrid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        AddPickupCell(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center, FontWeight = Avalonia.Media.FontWeight.SemiBold }, row + 1, 0);
        return row;
    }

    NumericUpDown AddPickupBox(int row, int column, string above, int increment, int max, Action changed)
    {
        AddPickupCell(new TextBlock { Text = above, Classes = { "muted" } }, row, column + 1);
        var box = new NumericUpDown { Minimum = 0, Increment = increment, FormatString = "0", MinWidth = 110, Maximum = max };
        box.ValueChanged += (_, _) => changed();
        AddPickupCell(box, row + 1, column + 1);
        return box;
    }

    // The backend reads the file as the session runs, so the amounts change between sessions only.
    void SetMissionPickupsLocked(bool locked)
    {
        MissionPickupsPanel.IsEnabled = !locked;
        MissionPickupsLockedText.IsVisible = locked;
    }

    void AddPickupCell(Control control, int row, int column)
    {
        Grid.SetRow(control, row);
        Grid.SetColumn(control, column);
        MissionPickupsGrid.Children.Add(control);
    }

    void LoadMissionPickups()
    {
        pickups = MissionPickupSettings.Load(MissionPickupsFile, message => Append(message, Red));
        ShowMissionPickups();
    }

    void ShowMissionPickups()
    {
        updatingPickupsUi = true;
        try
        {
            foreach (var kind in Enum.GetValues<PickupKind>())
                for (var tier = 0; tier < MissionPickupTable.Tiers(kind); tier++) pickupBoxes[(int)kind][tier].Value = pickups.Own.Amount(kind, tier);
            foreach (var kind in Enum.GetValues<SampleKind>()) highValueBoxes[(int)kind].Value = pickups.Own.Samples(kind);
        }
        finally { updatingPickupsUi = false; }
        foreach (var (custom, tab, page) in new (bool, Button, Control)[] { (false, DefaultPickupsTab, DefaultPickupsPage), (true, CustomPickupsTab, CustomPickupsPage) })
        {
            tab.Classes.Set("selected", pickups.Custom == custom);
            page.IsVisible = pickups.Custom == custom;
        }
        ShowModRewards();
    }

    // Saved on every change. A box left empty goes back to the default, and one holding more than the table keeps (a number
    // over the cap, a fraction) shows what was kept.
    void PickupChanged(PickupKind kind, int tier)
    {
        if (updatingPickupsUi) return;
        var box = pickupBoxes[(int)kind][tier];
        pickups.Own.Set(kind, tier, Typed(box));
        SaveMissionPickups();
        if (box.Value != pickups.Own.Amount(kind, tier)) ShowMissionPickups();
    }

    void HighValueChanged(SampleKind kind)
    {
        if (updatingPickupsUi) return;
        var box = highValueBoxes[(int)kind];
        pickups.Own.SetSamples(kind, Typed(box));
        SaveMissionPickups();
        if (box.Value != pickups.Own.Samples(kind)) ShowMissionPickups();
    }

    static int? Typed(NumericUpDown box) => box.Value is { } value ? (int)Math.Min(value, int.MaxValue) : null;

    void ChooseCustomPickups(bool custom)
    {
        if (pickups.Custom == custom) return;
        pickups.Custom = custom;
        SaveMissionPickups();
        ShowMissionPickups();
    }

    void ApplyMissionPickupPreset(MissionPickupTable preset)
    {
        pickups.Own = preset;
        SaveMissionPickups();
        ShowMissionPickups();
    }

    void SaveMissionPickups()
    {
        try { pickups.Save(MissionPickupsFile); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not save Mission Pickups: " + error.Message, Red); }
    }
}
