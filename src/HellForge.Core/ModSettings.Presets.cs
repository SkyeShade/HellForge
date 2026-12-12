namespace HellForge.Core;

// A preset switched to (ModPresets.Apply) is one write of the Mods page's settings, as one switch is: a session that
// reads the file meanwhile sees the old list or the new one, never half of each.
public static partial class ModSettings
{
    // The given mods on, the others given off, and the order (top first) when one is given.
    public static void SetList(string modsFolder, IEnumerable<string> on, IEnumerable<string> off, IReadOnlyList<string>? topFirst) => Change(modsFolder, state =>
    {
        foreach (var id in on) state.Disabled.Remove(id);
        state.Disabled.UnionWith(off);
        if (topFirst == null) return;
        state.Order.Clear();
        state.Order.AddRange(topFirst.Distinct(StringComparer.Ordinal));
    });
}
