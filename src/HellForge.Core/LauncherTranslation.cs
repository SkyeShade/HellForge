using System.Globalization;

namespace HellForge.Core;

// A word list for the launcher's text, in the in-game editor's format (docs/editor-translations.md), so one list format
// serves both and a translator learns it once. The launcher keeps its English strings and looks each one up where a
// control shows it (the launcher's Translation). No Avalonia here, so the tests use it alone.
public sealed class LauncherTranslation
{
    public static readonly LauncherTranslation English = new("");

    readonly Dictionary<string, string> exact = new(StringComparer.Ordinal), folded = new(StringComparer.Ordinal), words = new(StringComparer.Ordinal);
    readonly List<(string Find, string Replace)> fragments = [];
    // Every text the launcher shows passes through Get; bounded so log and status lines cannot grow it without end.
    readonly Dictionary<string, string> cache = new(StringComparer.Ordinal);
    const int CacheMax = 8192;

    public string Tag { get; }
    public bool Active => exact.Count > 0 || fragments.Count > 0 || words.Count > 0;

    LauncherTranslation(string tag) => Tag = tag;

    // A tag a list may have: 1 to 16 of a-z, 0-9 and '-' ("zh-cn"). Nothing else is ever opened.
    public static bool ValidTag(string tag) =>
        tag.Length is > 0 and <= 16 && tag[0] != '-' && tag[^1] != '-' && tag.All(c => c is (>= 'a' and <= 'z') or (>= '0' and <= '9') or '-');

    // The languages the folder has a word list for, as tags, sorted.
    public static IReadOnlyList<string> Available(string folder)
    {
        if (!Directory.Exists(folder)) return [];
        return Directory.GetFiles(folder, "*.tsv")
            .Select(path => Path.GetFileNameWithoutExtension(path).ToLowerInvariant())
            .Where(ValidTag).Distinct().Order(StringComparer.Ordinal).ToList();
    }

    // The tag "auto" stands for: the display language ("zh-CN"), else its language alone ("zh"), when a list has it;
    // "" (English) otherwise.
    public static string AutoTag(IReadOnlyList<string> tags, string cultureName)
    {
        var want = cultureName.ToLowerInvariant();
        if (tags.Contains(want)) return want;
        var language = want.Split('-')[0];
        return tags.Contains(language) ? language : "";
    }

    // The list for a tag ("" or "en": English). English when the tag is not valid or the list cannot be read.
    public static LauncherTranslation Load(string folder, string tag)
    {
        if (tag is "" or "en" || !ValidTag(tag)) return English;
        try { return Parse(File.ReadAllText(Path.Combine(folder, tag + ".tsv")), tag); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return English; }
    }

    enum Section { Exact, Fragments, Words }

    public static LauncherTranslation Parse(string text, string tag)
    {
        var list = new LauncherTranslation(tag);
        var section = Section.Exact;
        foreach (var raw in text.TrimStart('﻿').Split('\n'))
        {
            var line = raw.TrimEnd('\r');
            if (line.Length == 0 || line[0] == '#') continue;
            // [rules] and [extra] are the names the first community word list gave its fragments and a second exact block
            switch (line.Trim().ToLowerInvariant())
            {
                case "[exact]" or "[extra]": section = Section.Exact; continue;
                case "[fragments]" or "[rules]": section = Section.Fragments; continue;
                case "[words]": section = Section.Words; continue;
            }
            // a third column (a translator's note) is not part of the translation
            var columns = line.Split('\t');
            if (columns.Length < 2 || columns[0].Length == 0 || columns[1].Length == 0) continue;
            var (english, shown) = (columns[0], columns[1]);
            switch (section)
            {
                case Section.Fragments: list.fragments.Add((english, shown)); break;
                case Section.Words: list.words[english.ToLowerInvariant()] = shown; break;
                default: list.exact[english] = shown; list.folded.TryAdd(english.ToLowerInvariant(), shown); break;
            }
        }
        // the longest fragment first, so "fields" never cuts into "3 fields selected" before the whole phrase does
        var ordered = list.fragments.OrderByDescending(f => f.Find.Length).ToList();
        list.fragments.Clear();
        list.fragments.AddRange(ordered);
        return list.Active ? list : English;
    }

    // The text in this language (the same string when nothing matches).
    public string Get(string? english)
    {
        if (string.IsNullOrEmpty(english) || !Active) return english ?? "";
        lock (cache)
        {
            if (cache.TryGetValue(english, out var known)) return known;
            if (cache.Count >= CacheMax) cache.Clear();
            return cache[english] = Translate(english);
        }
    }

    // A sentence with names in it: the sentence translated with {1}, {2} where the names go, then the names put in as
    // they are, so a list can move them and a name is never translated.
    public string Named(string english, params string[] names)
    {
        var text = Get(english);
        for (var k = 0; k < names.Length; k++) text = text.Replace("{" + (k + 1).ToString(CultureInfo.InvariantCulture) + "}", names[k]);
        return text;
    }

    string Translate(string english)
    {
        if (exact.TryGetValue(english, out var found)) return found;
        // the launcher writes some labels in capitals: one entry serves both, upper-cased again
        if (folded.TryGetValue(english.ToLowerInvariant(), out var any))
            return english.Any(char.IsLetter) && !english.Any(char.IsLower) ? any.ToUpperInvariant() : any;
        var changed = false;
        var text = english;
        foreach (var (find, replace) in fragments)
            for (var at = 0; (at = text.IndexOf(find, at, StringComparison.Ordinal)) >= 0;)
            {
                if (!AtWordEdges(text, at, find)) { at++; continue; }
                text = text[..at] + replace + text[(at + find.Length)..];
                at += replace.Length;
                changed = true;
            }
        if (Words(text) is { } byWords) return byWords;
        return changed ? text : english;
    }

    static bool Alnum(char c) => c is (>= 'A' and <= 'Z') or (>= 'a' and <= 'z') or (>= '0' and <= '9');

    // A fragment that starts or ends with a letter or digit matches only at a word's edge: "fire" is not inside "Firearm".
    static bool AtWordEdges(string text, int at, string find)
    {
        if (Alnum(find[0]) && at > 0 && Alnum(text[at - 1])) return false;
        var end = at + find.Length;
        return !(Alnum(find[^1]) && end < text.Length && Alnum(text[end]));
    }

    // A string whose every word the [words] list knows becomes those words' translations; one unknown word (a name,
    // mostly) keeps the whole string in English, so a name never comes out half translated.
    string? Words(string text)
    {
        if (words.Count == 0) return null;
        var tokens = Tokens(text);
        var shown = new string?[tokens.Count];
        for (var k = 0; k < tokens.Count; k++)
        {
            if (!Alnum(tokens[k][0]) || char.IsDigit(tokens[k][0])) continue;
            if (!words.TryGetValue(tokens[k].ToLowerInvariant(), out shown[k])) return null;
        }
        if (shown.All(s => s == null)) return null;
        var output = new System.Text.StringBuilder();
        for (var k = 0; k < tokens.Count; k++)
        {
            // Chinese and Japanese put no space between words; every other script keeps it
            var gap = tokens[k] == " " && k > 0 && k + 1 < tokens.Count && EdgeUnspaced(shown[k - 1], last: true) && EdgeUnspaced(shown[k + 1], last: false);
            if (!gap) output.Append(shown[k] ?? tokens[k]);
        }
        return output.ToString();
    }

    // The string as words and the single characters between them. A '-' joins a word only between letters or digits
    // ("anti-tank"), so "-5" stays a sign and a number.
    static List<string> Tokens(string text)
    {
        var tokens = new List<string>();
        for (var i = 0; i < text.Length;)
        {
            var j = i + 1;
            if (Alnum(text[i]))
                while (j < text.Length && (Alnum(text[j]) || (text[j] == '-' && j + 1 < text.Length && Alnum(text[j + 1])))) j++;
            tokens.Add(text[i..j]);
            i = j;
        }
        return tokens;
    }

    static bool EdgeUnspaced(string? text, bool last)
    {
        if (string.IsNullOrEmpty(text)) return false;
        var at = last ? text.Length - 1 : 0;
        if (last && at > 0 && char.IsLowSurrogate(text[at])) at--;
        if (char.IsSurrogate(text[at])) return at + 1 < text.Length && char.IsSurrogatePair(text[at], text[at + 1]) && Unspaced(char.ConvertToUtf32(text, at));
        return Unspaced(text[at]);
    }

    // A character of a script written without spaces (Chinese, Japanese). Korean and every other script keep spaces.
    public static bool Unspaced(int c) =>
        c is (>= 0x2E80 and <= 0x2FDF) or (>= 0x3000 and <= 0x30FF) or (>= 0x3100 and <= 0x312F) or (>= 0x31F0 and <= 0x31FF)
            or (>= 0x3400 and <= 0x4DBF) or (>= 0x4E00 and <= 0x9FFF) or (>= 0xF900 and <= 0xFAFF) or (>= 0xFF00 and <= 0xFFEF)
            or (>= 0x20000 and <= 0x3FFFF);
}
