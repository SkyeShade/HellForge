using Avalonia.Controls;
using Avalonia.Layout;
using HellForge.Core;

namespace HellForge.Launcher;

// MainWindow's Settings > MISSION REWARDS: a row per difficulty (D1 to D11) with the medals, mission XP and
// requisition a won mission pays. The boxes show the defaults until a value is changed; mission-rewards.json keeps only changes.
public partial class MainWindow
{
    static readonly string[] RewardColumns = ["Medals", "Mission XP", "Requisition"];
    readonly NumericUpDown[,] rewardBoxes = new NumericUpDown[MissionRewardTable.LastDifficulty + 1, 3];
    static readonly int[] RewardIncrement = [1, 50, 100];
    static readonly int[] RewardMaximum = [MissionRewardTable.MaxMedals, MissionRewardTable.MaxExperience, MissionRewardTable.MaxRequisition];
    MissionRewardTable rewardTable = new();

    string MissionRewardsFile => MissionRewardTable.PathFor(paths.HostRoot);

    void InitializeMissionRewards()
    {
        for (var c = 0; c < RewardColumns.Length; c++)
            AddRewardCell(new TextBlock { Text = RewardColumns[c], FontWeight = Avalonia.Media.FontWeight.SemiBold }, 0, c + 1);
        MissionRewardsGrid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        for (var d = MissionRewardTable.FirstDifficulty; d <= MissionRewardTable.LastDifficulty; d++) AddRewardRow(d);
        MissionRewardsResetButton.Click += (_, _) => ApplyMissionRewardPreset(new MissionRewardTable());
        MissionRewardsAcceleratedButton.Click += (_, _) => ApplyMissionRewardPreset(MissionRewardTable.AcceleratedProgression());
        LoadMissionRewards();
    }

    void AddRewardRow(int difficulty)
    {
        MissionRewardsGrid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        AddRewardCell(new TextBlock { Text = "D" + difficulty, VerticalAlignment = VerticalAlignment.Center }, difficulty, 0);
        for (var c = 0; c < RewardColumns.Length; c++)
        {
            var column = c;
            var box = new NumericUpDown { Minimum = 0, Increment = RewardIncrement[column], FormatString = "0", MinWidth = 110, Maximum = RewardMaximum[column] };
            box.ValueChanged += (_, _) => RewardChanged(difficulty, column);
            rewardBoxes[difficulty, column] = box;
            AddRewardCell(box, difficulty, column + 1);
        }
    }

    // The session reads the file as it starts, so the rewards change between sessions only.
    void SetMissionRewardsLocked(bool locked)
    {
        MissionRewardsGrid.IsEnabled = MissionRewardsResetButton.IsEnabled = MissionRewardsAcceleratedButton.IsEnabled = !locked;
        MissionRewardsLockedText.IsVisible = locked;
    }

    void AddRewardCell(Control control, int row, int column)
    {
        Grid.SetRow(control, row);
        Grid.SetColumn(control, column);
        MissionRewardsGrid.Children.Add(control);
    }

    void LoadMissionRewards()
    {
        rewardTable = MissionRewardTable.Load(MissionRewardsFile, message => Append(message, Red));
        ShowMissionRewards();
    }

    void ShowMissionRewards()
    {
        updatingRewardsUi = true;
        try
        {
            for (var d = MissionRewardTable.FirstDifficulty; d <= MissionRewardTable.LastDifficulty; d++)
            {
                var reward = rewardTable.For(d);
                rewardBoxes[d, 0].Value = reward.Medals;
                rewardBoxes[d, 1].Value = reward.Experience;
                rewardBoxes[d, 2].Value = reward.Requisition;
            }
        }
        finally { updatingRewardsUi = false; }
    }

    // Saved on every change; a box left empty goes back to the default.
    void RewardChanged(int difficulty, int column)
    {
        if (updatingRewardsUi) return;
        int? Value(int c) => rewardBoxes[difficulty, c].Value is { } v ? (int)v : null;
        rewardTable.Set(difficulty, new(Value(0), Value(1), Value(2)));
        SaveMissionRewards();
        if (Value(column) == null) ShowMissionRewards();
    }

    void ApplyMissionRewardPreset(MissionRewardTable preset)
    {
        rewardTable = preset;
        SaveMissionRewards();
        ShowMissionRewards();
    }

    void SaveMissionRewards()
    {
        try { rewardTable.Save(MissionRewardsFile); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not save Mission Rewards: " + error.Message, Red); }
    }
}
