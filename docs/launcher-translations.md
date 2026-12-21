# Translating the launcher

<!-- diataxis: how-to -->

The launcher shows its text in another language when its folder has a word list for that language. The lists use the
same format as the in-game editor's, so one translator can write both. The launcher's code keeps its English strings and
looks each one up where a control shows it.

## Choose the language

1. Open **Settings**.
2. Choose a language under **LAUNCHER LANGUAGE**. The open pages change at once.

| Choice | What the launcher shows |
|---|---|
| Auto (the default) | the list for Windows' display language (`ru-RU`), or for its language alone (`ru`); English when there is none |
| English | the launcher's own strings |
| a language's name | that list |

The choice is saved in `launcher-settings.json` as `language`. The game's own text language is set in the game's
options, and its voices under **Settings** > **LANGUAGES**.

## Add a word list

1. Save the list as UTF-8 in `app\launcher\translations\<tag>.tsv` in the installation. The `<tag>` is a language tag
   such as `ru` or `zh-cn`: up to 16 lower-case letters, digits and `-`. The launcher ignores files with other names.
2. Close and open the launcher, then choose the list under **LAUNCHER LANGUAGE**.

A list in the repository goes in `src/HellForge.Launcher/translations/<tag>.tsv`. The build copies it next to the
launcher, and every HellForge release ships it. An update replaces a player's file of the same name, so a list of your
own keeps a tag that HellForge does not ship.

## Write the list

Write it as [Write the list](editor-translations.md#write-the-list) says for the editor: `[exact]`, `[fragments]` and
`[words]` sections, `{1}` and `{2}` for names, and `#` for comments. The launcher differs in a few things:

- The launcher writes its labels as they are drawn, in capitals or not. One `[exact]` line serves both forms, and a
  translation is upper-cased again for a label in capitals.
- The launcher's lists are its own files. A string the editor and the launcher both show goes in both lists.

## What stays in English

- The console's log lines, and what the player types.
- Mod names, versions and ids, the Settings page's paths, and the Steam console commands: never translated, not even
  by a fragment. Other names (profiles, players, lobbies) stay as they are unless one is exactly a string the list
  translates.
- Messages from the session runner and the game, unless the list has a line or a fragment for them.
- The window's title bar and the file pickers' titles follow the list. The rest of the file pickers are Windows' own.

## Fonts

The launcher draws its text with Inter, which has Latin, Greek and Cyrillic letters. For other scripts, such as Chinese,
Japanese or Korean, it uses a system font that has them.
