using System.Text.Json;
using HellForge.Core;

namespace HellForge.Launcher;

public partial class MainWindow
{
    Dictionary<string, ResultFile.LuaSkip> luaCompatibilitySkips = [];
    bool luaCompatibilityShown;

    // Stage problems can describe a skipped mod or a dependency warning for a mod that remains selected.
    void ShowModProblems(JsonElement state)
    {
        if (modProblemsShown || !state.TryGetProperty("mods", out var mods) || mods.ValueKind != JsonValueKind.Object) return;
        modProblemsShown = true;
        foreach (var key in new[] { "problems", "notices" })
        {
            if (!mods.TryGetProperty(key, out var lines) || lines.ValueKind != JsonValueKind.Array) continue;
            foreach (var line in lines.EnumerateArray())
                if (line.ValueKind == JsonValueKind.String) Append("Mod notice: " + line.GetString(), Orange);
        }
    }

    void InitializeLuaCompatibility()
    {
        SkipIncompatibleLuaBox.IsEnabled = paths.ModsFolder != null;
        var saved = paths.ModsFolder is not { } folder || ModSettings.SkipIncompatibleLua(folder);
        SkipIncompatibleLuaBox.IsChecked = saved;
        SkipIncompatibleLuaBox.IsCheckedChanged += (_, _) =>
        {
            var next = SkipIncompatibleLuaBox.IsChecked == true;
            if (next == saved || paths.ModsFolder is not { } modsFolder) return;
            try
            {
                ModSettings.SetSkipIncompatibleLua(modsFolder, next);
                saved = next;
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                SkipIncompatibleLuaBox.IsChecked = saved;
                Append("Could not save Skip incompatible Lua mods: " + error.Message, Red);
            }
        };
    }

    void ResetLuaCompatibility()
    {
        luaCompatibilityShown = false;
        if (luaCompatibilitySkips.Count == 0) return;
        luaCompatibilitySkips.Clear();
        RedrawLuaCompatibility();
    }

    // The stage result is fixed for this run, so polling does not repeat the Play notice.
    void ShowLuaCompatibility(JsonElement result)
    {
        if (luaCompatibilityShown || ResultFile.ReadLuaSkips(result) is not { } skips) return;
        luaCompatibilityShown = true;
        luaCompatibilitySkips = skips;
        if (skips.Count == 0) return;
        foreach (var skip in skips.Values)
            Append($"Lua mod skipped for this launch: {skip.Name}: {skip.Reason}", Orange);
        Append("Update the mod or turn off Skip incompatible Lua mods in Settings > Experimental to try it anyway.", Orange);
        RedrawLuaCompatibility();
    }

    void RedrawLuaCompatibility()
    {
        modsDrawn = null; // The status isn't part of the catalogue fingerprint.
        if (modDrag != null) modsDrawAfterDrag = true;
        else if (ModsPage.IsVisible) DrawMods();
    }
}
