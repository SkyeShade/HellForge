using Avalonia.Controls;
using HellForge.Core;

namespace HellForge.Launcher;

// MainWindow's Settings > LAUNCHER LANGUAGE (Translation.cs).
public partial class MainWindow
{
    void ShowLanguageChoice(LauncherPaths paths)
    {
        var saved = ProfileStore.LoadLanguage(paths);
        var choices = Translation.Choices();
        LauncherLanguageBox.ItemsSource = choices.Select(choice => new ComboBoxItem { Content = choice.Name, Tag = choice.Choice }).ToList();
        LauncherLanguageBox.SelectedIndex = Math.Max(0, choices.ToList().FindIndex(choice => choice.Choice == saved));
        LauncherLanguageBox.SelectionChanged += (_, _) =>
        {
            if (LauncherLanguageBox.SelectedItem is not ComboBoxItem { Tag: string choice } || choice == ProfileStore.LoadLanguage(paths)) return;
            ProfileStore.SaveLanguage(paths, choice);
            Translation.Switch(choice);
        };
    }
}
