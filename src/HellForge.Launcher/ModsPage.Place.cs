using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.LogicalTree;

namespace HellForge.Launcher;

// The Mods page's place across a redraw (DrawMods empties the list for every switch, move, removal or update): the rows
// in view stay where they were, and the control that had the focus in a row has it again. Keeping the list's height
// alone left the view wherever the layout put it, and the focus went with the old row. Rows the search and filters hide
// (ModsPage.Select.cs) have no place in the view and are left out.
public partial class MainWindow
{
    readonly Dictionary<string, Border> modRows = []; // each drawn row by its mod's id

    // Offset: the view's; InView: each row in view, where it started in the list and the row after it; Focused and
    // FocusIndex: the row holding the focus and which of its focusable controls had it.
    sealed record ModsPlace(double Offset, List<(string Mod, double Top, string? Next)> InView, string? Focused, int FocusIndex);

    ModsPlace KeepModsPlace()
    {
        var offset = ModsScroll.Offset.Y;
        var ids = modRows.ToDictionary(r => r.Value, r => r.Key);
        var inView = new List<(string, double, string?)>();
        foreach (var (id, row) in modRows)
            if (row.IsVisible && row.TranslatePoint(default, ModsList) is { } at && at.Y + row.Bounds.Height > offset && at.Y < offset + ModsScroll.Viewport.Height)
                inView.Add((id, at.Y, NextRow(row, ids)));
        var focused = TopLevel.GetTopLevel(this)?.FocusManager?.GetFocusedElement() as InputElement;
        var holder = focused == null ? null : modRows.FirstOrDefault(r => r.Value.IsLogicalAncestorOf(focused)).Key;
        return new(offset, inView, holder, holder != null ? Focusables(modRows[holder]).IndexOf(focused!) : -1);
    }

    // Laid out at once with the rows drawn so far (the ones down to the view's bottom), so the view never shows the
    // other place first. The view keeps the top row in view that still has the same row after it: one moved away or
    // removed does not take the view along, nor does one whose details opened, and a card that came above moves the view
    // with the rows.
    void ReturnToModsPlace(ModsPlace place)
    {
        if (!ModsPage.IsVisible) return;
        ModsScroll.UpdateLayout();
        var ids = modRows.ToDictionary(r => r.Value, r => r.Key);
        var shift = 0.0;
        foreach (var (mod, top, next) in place.InView.OrderBy(r => r.Top))
            if (modRows.TryGetValue(mod, out var row) && row.IsVisible && NextRow(row, ids) == next && row.TranslatePoint(default, ModsList) is { } at)
            {
                shift = at.Y - top;
                break;
            }
        ModsScroll.Offset = ModsScroll.Offset.WithY(Math.Max(0, place.Offset + shift));
        // only a row in view: focusing one outside it would scroll to it
        if (place.Focused == null || !modRows.TryGetValue(place.Focused, out var held) || Focusables(held).ElementAtOrDefault(place.FocusIndex) is not { } control ||
            held.TranslatePoint(default, ModsList) is not { } shown || shown.Y < ModsScroll.Offset.Y || shown.Y + held.Bounds.Height > ModsScroll.Offset.Y + ModsScroll.Viewport.Height) return;
        control.Focus();
    }

    // The mod of the row after this one in its group; null for the group's last row (or one not drawn yet).
    static string? NextRow(Border row, Dictionary<Border, string> ids) =>
        row.Parent is Panel panel && panel.Children.IndexOf(row) + 1 is var next && next < panel.Children.Count && panel.Children[next] is Border after
            ? ids.GetValueOrDefault(after) : null;

    static List<InputElement> Focusables(Control row) => [.. row.GetLogicalDescendants().OfType<InputElement>().Where(e => e.Focusable)];
}
