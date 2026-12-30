using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using HellForge.Core;

namespace HellForge.Launcher;

// MainWindow's Settings > MISSION REWARDS: two pages (MissionRewardSettings), the one shown being the one missions pay by.
// Default Helldivers II Rewards has nothing to set: the live game's values, and the changes of the mods that are on
// (ModRewards), which it names. Custom Helldivers II Rewards is the player's alone. Its boxes show the live game's values
// until one is changed; every change is saved at once, and mission-rewards.json keeps only changes.
public partial class MainWindow
{
    static readonly (RewardKind Kind, string Label)[] RewardPrices =
    [
        (RewardKind.SearchAndDestroy, "Search and Destroy, for each difficulty level"),
        (RewardKind.Eradicate, "Eradicate, for each difficulty level"),
        (RewardKind.RepelInvasion, "Repel Invasion (Invasion Fleet and TCS Mission), for each difficulty level"),
        (RewardKind.Rescue, "Rescue, for each difficulty level"),
        (RewardKind.MainObjective, "Flat-Reward Missions"),
        (RewardKind.SideObjective, "Each side objective"),
        (RewardKind.HiveLord, "A Hive Lord killed"),
        (RewardKind.TimeLeft, "Each 1% of mission time left"),
        (RewardKind.DiverExtracted, "Each Helldiver extracted"),
        (RewardKind.SmallOutpost, "Each light outpost destroyed"),
        (RewardKind.MediumOutpost, "Each medium outpost destroyed"),
        (RewardKind.LargeOutpost, "Each heavy outpost destroyed"),
        (RewardKind.MegaOutpost, "Each mega nest or fortress destroyed")
    ];
    MissionRewardSettings rewards = new();
    // Fills every box from the settings; a box's own change while this runs is not the player's.
    readonly List<Action> showReward = [];
    bool showingRewards;
    // Counts the reads of the mods' rewards, so an older one that ends late is not shown.
    int modRewardsRead;

    string MissionRewardsFile => MissionRewardSettings.PathFor(paths.HostRoot);

    void InitializeMissionRewards()
    {
        BuildCustomRewards();
        DefaultRewardsTab.Click += (_, _) => ChooseCustomRewards(false);
        CustomRewardsTab.Click += (_, _) => ChooseCustomRewards(true);
        RealRewardsButton.Click += (_, _) => ChangeRewards(() => rewards.Own = new());
        AcceleratedRewardsButton.Click += (_, _) => ChangeRewards(() => rewards.Own = RewardTable.Accelerated());
        rewards = MissionRewardSettings.Load(MissionRewardsFile, message => Append(message, Red));
        ShowRewards();
    }

    void BuildCustomRewards()
    {
        RewardHeaders(RewardPricesGrid, "", "XP", "Requisition");
        foreach (var (kind, label) in RewardPrices)
            RewardRow(RewardPricesGrid, label,
                RewardBox(RewardTable.MaxPrice, 5, () => rewards.Own.Price(kind).Experience, v => rewards.Own.SetPrice(kind, (int?)v, rewards.Own.Price(kind).Requisition)),
                RewardBox(RewardTable.MaxPrice, 10, () => rewards.Own.Price(kind).Requisition, v => rewards.Own.SetPrice(kind, rewards.Own.Price(kind).Experience, (int?)v)));
        RewardRow(RewardExtrasGrid, "Requisition taken for each civilian or SEAF soldier killed by a Helldiver",
            RewardBox(RewardTable.MaxKillPenalty, 5, () => rewards.Own.KillPenalty, v => rewards.Own.KillPenalty = (int)(v ?? RewardTable.DefaultKillPenalty)));
        RewardRow(RewardExtrasGrid, "XP and requisition a lost mission pays, in %",
            RewardBox(RewardTable.MaxLostPercent, 5, () => rewards.Own.LostPercent, v => rewards.Own.LostPercent = (int)(v ?? RewardTable.DefaultLostPercent)));
        RewardHeaders(RewardLevelsGrid, "", "Multiplier", "Medals, mission 1", "Mission 2", "Mission 3");
        for (var d = MissionRewardSettings.FirstDifficulty; d <= MissionRewardSettings.LastDifficulty; d++)
        {
            var level = d;
            var boxes = new List<Control> { RewardBox(RewardTable.MaxMultiplier, 0.25m, () => rewards.Own.Multiplier(level), v => rewards.Own.SetMultiplier(level, v), "0.##") };
            for (var m = 1; m <= RewardTable.Missions(level); m++)
            {
                var mission = m;
                boxes.Add(RewardBox(MissionRewardSettings.MaxMedals, 1, () => rewards.Own.Medals(level, mission), v => rewards.Own.SetMedals(level, mission, (int?)v)));
            }
            RewardRow(RewardLevelsGrid, "D" + level, [.. boxes]);
        }
    }

    static void RewardHeaders(Grid grid, params string[] titles)
    {
        grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        for (var c = 0; c < titles.Length; c++)
            PlaceReward(grid, new TextBlock { Text = titles[c], FontWeight = FontWeight.SemiBold }, 0, c);
    }

    static void RewardRow(Grid grid, string label, params Control[] boxes)
    {
        var row = grid.RowDefinitions.Count;
        grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        PlaceReward(grid, new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center, TextWrapping = TextWrapping.Wrap }, row, 0);
        for (var c = 0; c < boxes.Length; c++) PlaceReward(grid, boxes[c], row, c + 1);
    }

    static void PlaceReward(Grid grid, Control control, int row, int column)
    {
        Grid.SetRow(control, row);
        Grid.SetColumn(control, column);
        grid.Children.Add(control);
    }

    // A number box over one value. An emptied box (null) goes back to its default, and one holding what the settings do not
    // keep (a fraction) shows what was kept.
    NumericUpDown RewardBox(decimal maximum, decimal step, Func<decimal> get, Action<decimal?> set, string format = "0")
    {
        var box = new NumericUpDown { Minimum = 0, Maximum = maximum, Increment = step, FormatString = format, MinWidth = 110 };
        showReward.Add(() => box.Value = get());
        box.ValueChanged += (_, _) =>
        {
            if (showingRewards) return;
            set(box.Value);
            SaveRewards();
            if (box.Value != get()) ShowRewards();
        };
        return box;
    }

    void ChooseCustomRewards(bool custom)
    {
        if (rewards.Custom != custom) ChangeRewards(() => rewards.Custom = custom);
    }

    void ChangeRewards(Action change)
    {
        change();
        SaveRewards();
        ShowRewards();
    }

    void ShowRewards()
    {
        showingRewards = true;
        try { foreach (var show in showReward) show(); }
        finally { showingRewards = false; }
        foreach (var (custom, tab, page) in new (bool, Button, Control)[] { (false, DefaultRewardsTab, DefaultRewardsPage), (true, CustomRewardsTab, CustomRewardsPage) })
        {
            tab.Classes.Set("selected", rewards.Custom == custom);
            page.IsVisible = rewards.Custom == custom;
        }
        ShowModRewards();
    }

    // The mods that are on and change mission rewards or pickups, for the default page of each, in the Mods page's order (the
    // last to load first). Read again each time a page is shown, away from the UI thread: the mods folder can hold zips that
    // are not unpacked yet.
    void ShowModRewards()
    {
        if (rewards.Custom && pickups.Custom || paths.ModsFolder is not { } folder) return;
        var read = ++modRewardsRead;
        Task.Run(() =>
        {
            string forRewards, forPickups;
            try
            {
                var mods = ModRewards.Load(ModCatalog.LoadOrder(ModCatalog.Active(ModCatalog.Load(folder).Mods))).Mods;
                (forRewards, forPickups) = (ModRewardsSummary(mods, false), ModRewardsSummary(mods, true));
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { forRewards = forPickups = "Could not read the mods folder: " + Privacy.Scrub(error.Message); }
            Dispatcher.UIThread.Post(() => { if (read == modRewardsRead) (ModRewardsText.Text, ModPickupsText.Text) = (forRewards, forPickups); });
        });
    }

    static string ModRewardsSummary(IReadOnlyList<ModRewards.Changes> mods, bool pickups)
    {
        var set = mods.Select(m => (m.Mod, Count: m.Values.Keys.Count(name => PickupValues.Is(name) == pickups))).Where(m => m.Count > 0).ToList();
        return set.Count == 0 ? "No mod that is on changes them." :
            "Changed by your mods" + (set.Count > 1 ? ". If two set the same value, the upper one counts" : "") + ":\n" +
            string.Join("\n", Enumerable.Reverse(set).Select(m => $"•  {m.Mod}: {m.Count} value{(m.Count == 1 ? "" : "s")}"));
    }

    void SaveRewards()
    {
        try { rewards.Save(MissionRewardsFile); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not save Mission Rewards: " + error.Message, Red); }
    }

    // The results screen's prices are read as the game logs in, so the rewards change between sessions only.
    void SetMissionRewardsLocked(bool locked)
    {
        MissionRewardsPanel.IsEnabled = !locked;
        MissionRewardsLockedText.IsVisible = locked;
    }
}
