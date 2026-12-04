using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.VisualTree;
using HellForge.Core;

namespace HellForge.Launcher;

// The launcher in another language (docs/launcher-translations.md). The code and the XAML keep their English strings:
// every TextBlock's text (buttons, check boxes, list items, watermarks and tooltips draw theirs through one) and every
// window's title is looked up when it is set, so no string needs wrapping. The English stays beside the shown text, so
// a change of language redraws what is open without a restart.
static class Translation
{
    // Lists ship next to the launcher: app\launcher\translations\<tag>.tsv in an installation.
    public static string Folder => Path.Combine(AppContext.BaseDirectory, "translations");
    public static LauncherTranslation Current { get; private set; } = LauncherTranslation.English;

    // Text that is not the launcher's own (the console's log lines) stays as it is. Inherited by everything inside.
    public static readonly AttachedProperty<bool> KeepProperty =
        AvaloniaProperty.RegisterAttached<Control, bool>("Keep", typeof(Translation), inherits: true);
    public static bool GetKeep(Control control) => control.GetValue(KeepProperty);
    public static void SetKeep(Control control, bool keep) => control.SetValue(KeepProperty, keep);
    // A control made in code whose text is a name, a path or a command: new TextBlock { ... } wrapped in Kept(...).
    public static T Kept<T>(T control) where T : Control
    {
        SetKeep(control, true);
        return control;
    }

    static readonly AttachedProperty<string?> EnglishProperty =
        AvaloniaProperty.RegisterAttached<AvaloniaObject, string?>("English", typeof(Translation));
    static bool hooked, applying;

    // The tag a saved choice stands for ("" is English).
    public static string Resolve(string choice) =>
        choice == ProfileStore.LanguageAuto
            ? LauncherTranslation.AutoTag(LauncherTranslation.Available(Folder), System.Globalization.CultureInfo.CurrentUICulture.Name)
            : choice;

    // Before the first window: loads the chosen list and starts looking up text as controls set it.
    public static void Start(string choice)
    {
        Current = LauncherTranslation.Load(Folder, Resolve(choice));
        if (hooked) return;
        hooked = true;
        TextBlock.TextProperty.Changed.AddClassHandler<TextBlock>((block, change) => Remember(block, change.GetNewValue<string?>(), TextBlock.TextProperty));
        Window.TitleProperty.Changed.AddClassHandler<Window>((window, change) => Remember(window, change.GetNewValue<string?>(), Window.TitleProperty));
        // a block set before it joined a kept panel is put back to English once it joins
        KeepProperty.Changed.AddClassHandler<TextBlock>((block, _) => Show(block, TextBlock.TextProperty));
        // a block outside every window's tree at a switch (a closed menu, flyout or drop-down) catches up when it shows
        Control.LoadedEvent.AddClassHandler<TextBlock>((block, _) => Show(block, TextBlock.TextProperty));
    }

    // A choice made in Settings: every open window shows the new language at once.
    public static void Switch(string choice)
    {
        Current = LauncherTranslation.Load(Folder, Resolve(choice));
        if (Application.Current?.ApplicationLifetime is not IClassicDesktopStyleApplicationLifetime desktop) return;
        foreach (var window in desktop.Windows)
        {
            Show(window, Window.TitleProperty);
            foreach (var block in window.GetVisualDescendants().OfType<TextBlock>()) Show(block, TextBlock.TextProperty);
        }
    }

    // The English behind what a block shows, for code that adds to its text: X.Text = Translation.Source(X) + more, as
    // X.Text += more would keep the shown language as the new English.
    public static string Source(TextBlock block) => block.GetValue(EnglishProperty) ?? block.Text ?? "";

    // For text no control shows (file pickers' titles, which Windows draws).
    public static string T(string english) => Current.Get(english);

    static void Remember(AvaloniaObject target, string? english, StyledProperty<string?> property)
    {
        if (applying) return;
        target.SetValue(EnglishProperty, english);
        Show(target, property);
    }

    // SetCurrentValue keeps a binding or a template's value in charge: when it changes, the new English comes through
    // Remember again.
    static void Show(AvaloniaObject target, StyledProperty<string?> property)
    {
        var english = target.GetValue(EnglishProperty);
        if (english == null) return;
        var shown = target is Control control && GetKeep(control) ? english : Current.Get(english);
        if (shown == target.GetValue(property)) return;
        applying = true;
        try { target.SetCurrentValue(property, shown); }
        finally { applying = false; }
    }

    // What the language choice lists: Auto, English, then each list by its own name ("русский").
    public static IReadOnlyList<(string Choice, string Name)> Choices()
    {
        var auto = Resolve(ProfileStore.LanguageAuto);
        var choices = new List<(string, string)> { (ProfileStore.LanguageAuto, auto == "" ? "Auto (English)" : "Auto (" + NativeName(auto) + ")"), ("en", "English") };
        choices.AddRange(LauncherTranslation.Available(Folder).Select(tag => (tag, NativeName(tag))));
        return choices;
    }

    static string NativeName(string tag)
    {
        try
        {
            var culture = System.Globalization.CultureInfo.GetCultureInfo(tag);
            return culture.NativeName.Length > 0 ? culture.TextInfo.ToTitleCase(culture.NativeName) : tag;
        }
        catch (System.Globalization.CultureNotFoundException) { return tag; }
    }
}
