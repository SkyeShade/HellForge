using HellForge.Core;

// The launcher's word lists: the in-game editor's format read the same way, the language choice, and its setting.
static class LauncherTranslationTests
{
    const string List = "# a comment\n" +
        "[exact]\n" +
        "Play\tИграть\tthe big button\n" +
        "Cancel\tОтмена\n" +
        "Skipped\t\n" +
        "[fragments]\n" +
        " results\t результатов\n" +
        " mods selected\t модов выбрано\n" +
        " mods\t модов\n" +
        "fire\tогонь\n" +
        "Joined {1}'s lobby\tВы в лобби {1}\n" +
        "[words]\n" +
        "war\t战争\n" +
        "table\t桌\n" +
        "galactic\tгалактическая\n";

    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        test("A launcher word list reads like the editor's: exact lines, capitals, notes and empty translations", () =>
        {
            var list = LauncherTranslation.Parse("﻿" + List.Replace("\n", "\r\n"), "ru");
            check(list.Active && list.Tag == "ru", "The list was not read.");
            check(list.Get("Play") == "Играть", "An exact line: " + list.Get("Play"));
            check(list.Get("PLAY") == "ИГРАТЬ", "A label in capitals is not upper-cased again: " + list.Get("PLAY"));
            check(list.Get("play") == "Играть", "Another letter case did not match: " + list.Get("play"));
            check(list.Get("Skipped") == "Skipped", "An empty translation was used.");
            check(list.Get("Something else") == "Something else", "Text with no line changed.");
            check(list.Get(null) == "" && list.Get("") == "", "No text became something.");
        });

        test("Fragments replace parts of built text, the longest first and only at a word's edge", () =>
        {
            var list = LauncherTranslation.Parse(List, "ru");
            check(list.Get("12 results") == "12 результатов", "A fragment after a number: " + list.Get("12 results"));
            check(list.Get("3 mods selected") == "3 модов выбрано", "The longer fragment did not win: " + list.Get("3 mods selected"));
            check(list.Get("Firearm") == "Firearm", "A fragment matched inside a word: " + list.Get("Firearm"));
            check(list.Get("fire") != "fire", "A fragment that is the whole text did not match.");
        });

        test("Names go where the list puts them and are never translated", () =>
        {
            var list = LauncherTranslation.Parse(List, "ru");
            check(list.Named("Joined {1}'s lobby", "Play") == "Вы в лобби Play", "A name was translated or misplaced: " + list.Named("Joined {1}'s lobby", "Play"));
            check(LauncherTranslation.English.Named("Joined {1}'s lobby", "Ava") == "Joined Ava's lobby", "English lost the name.");
        });

        test("Words translate a text only when every word is known, without spaces between Chinese words", () =>
        {
            var list = LauncherTranslation.Parse(List, "zh-cn");
            check(list.Get("War Table") == "战争桌", "Chinese words kept a space: " + list.Get("War Table"));
            check(list.Get("Galactic War") == "галактическая 战争", "Other scripts lost their space: " + list.Get("Galactic War"));
            check(list.Get("War Room") == "War Room", "A text with an unknown word was half translated: " + list.Get("War Room"));
        });

        test("Only valid tags are lists, and Auto picks the display language, then the language alone", () =>
        {
            var folder = Path.Combine(root, "launcher-translations");
            Directory.CreateDirectory(folder);
            foreach (var name in new[] { "ru.tsv", "zh-cn.tsv", "Bad Name.tsv", "-x.tsv", "notes.txt" }) File.WriteAllText(Path.Combine(folder, name), List);
            var tags = LauncherTranslation.Available(folder);
            check(tags.SequenceEqual(["ru", "zh-cn"]), "Lists found: " + string.Join(", ", tags));
            check(LauncherTranslation.AutoTag(tags, "zh-CN") == "zh-cn", "Auto missed the display language.");
            check(LauncherTranslation.AutoTag(tags, "ru-RU") == "ru", "Auto missed the language alone.");
            check(LauncherTranslation.AutoTag(tags, "de-DE") == "", "Auto chose a list for a language with none.");
            check(LauncherTranslation.Load(folder, "ru").Get("Cancel") == "Отмена", "A list was not loaded.");
            check(!LauncherTranslation.Load(folder, "../ru").Active, "A tag that is a path was opened.");
            check(!LauncherTranslation.Load(folder, "de").Active && !LauncherTranslation.Load(folder, "en").Active, "A missing list or English loaded words.");
            check(LauncherTranslation.Available(Path.Combine(folder, "missing")).Count == 0, "A missing folder had lists.");
        });

        test("The launcher's language is Auto by default and is kept by other settings' saves", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "launcher-language-setting"));
            install.Create(SupportedBuild.Current.BuildId);
            var paths = new InstallSessionPaths(install);
            check(ProfileStore.LoadLanguage(paths) == ProfileStore.LanguageAuto, "Not Auto without a settings file.");
            ProfileStore.SaveLanguage(paths, "ru");
            ProfileStore.SaveUpdateCheck(paths, false);
            ProfileStore.SaveCrashDump(paths, true);
            check(ProfileStore.LoadLanguage(paths) == "ru", "Another setting's save lost the language: " + ProfileStore.LoadLanguage(paths));
            check(!ProfileStore.LoadUpdateCheck(paths) && ProfileStore.LoadCrashDump(paths), "Saving the language changed another setting.");
        });
    }
}
