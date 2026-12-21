using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using HellForge.Core;

namespace HellForge.Launcher;

// What mods' manifests need of each other (requires, loadAfter, loadBefore; HellForge.Core ModDependencies): a tag and
// a line under each row, and the Console when a session starts. Warnings only. An order fix is a button, because the
// saved order changes only when the player asks.
public partial class MainWindow
{
    Dictionary<string, List<NeedProblem>> modNeeds = [];

    void FindModNeeds(List<ModManifest> mods) =>
        modNeeds = ModDependencies.Check(mods).GroupBy(p => p.Mod).ToDictionary(g => g.Key, g => g.ToList(), StringComparer.Ordinal);

    IEnumerable<(string Label, string Colour)> NeedTags(ModManifest mod)
    {
        var problems = modNeeds.GetValueOrDefault(mod.Id) ?? [];
        if (problems.Any(p => p.Kind is NeedKind.Missing or NeedKind.Off or NeedKind.Version)) yield return ("NEEDS MODS", "#FF6054");
        if (problems.Any(p => p.Kind is NeedKind.Order or NeedKind.Cycle)) yield return ("LOAD ORDER", "#FFA235");
    }

    // The row's unmet needs, each with its fix when one exists; null without any.
    Control? NeedLines(ModManifest mod)
    {
        if (modNeeds.GetValueOrDefault(mod.Id) is not { Count: > 0 } problems) return null;
        var lines = new StackPanel { Spacing = 4, Margin = new(12, 6, 0, 0) };
        foreach (var problem in problems)
        {
            var line = new DockPanel();
            if (problem.FixOrder is { } order)
            {
                var fix = new Button { Content = "Fix order", Classes = { "flat" }, FontSize = 12, Padding = new(8, 0), Margin = new(8, 0, 0, 0),
                    VerticalAlignment = VerticalAlignment.Center, IsEnabled = !modsLocked };
                ToolTip.SetTip(fix, "Moves this mod and saves the new order.");
                fix.Click += (_, _) => FixModOrder(mod, order);
                DockPanel.SetDock(fix, Dock.Right);
                line.Children.Add(fix);
            }
            var colour = problem.Kind is NeedKind.Order or NeedKind.Cycle ? Orange : Red;
            line.Children.Add(new TextBlock { Text = problem.Text, FontSize = 12, Foreground = colour, TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center });
            lines.Children.Add(line);
        }
        return lines;
    }

    void FixModOrder(ModManifest mod, IReadOnlyList<string> order)
    {
        if (paths.ModsFolder == null || modsLocked) return;
        try
        {
            ModSettings.SetOrder(paths.ModsFolder, order);
            Append($"Moved {mod.Name} in the load order, as its manifest needs.", LauncherLine);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not save the mod order: " + error.Message, Red); }
        RefreshMods();
    }

    // At a session's start, from the page's last load. A session that plays a host's mods (modSync) is not the page's.
    void AppendModNeeds(string? modSync)
    {
        if (modSync != null || modsData is not { Error: null } data) return;
        foreach (var problem in ModDependencies.Check(data.Mods)) Append("Mod dependency: " + problem.Text, Orange);
    }
}
