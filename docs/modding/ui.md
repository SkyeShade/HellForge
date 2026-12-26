# Screens in the game's own UI

<!-- diataxis: how-to -->

A code mod can show screens made the way the game makes its own: XAML, parsed and drawn by the game's NoesisGUI. The
game's fonts, text styles, colours and themed controls are all there, so a mod's screen looks like part of the game.
The calls are SDK 19 (`ui_open`, `ui_set`, `ui_on`, `ui_close`); the types are in `hellforge_ui.h`, which
`hellforge_mod.h` includes.

For a screen drawn with HellForge's own drawing calls (a map, a graph), see [Screens over the game](overlay.md).

## Contents

- [A first screen](#a-first-screen)
- [Kinds of screen](#kinds-of-screen)
- [XAML](#xaml)
- [Changing a screen from code](#changing-a-screen-from-code)
- [Clicks and closing](#clicks-and-closing)
- [Texts for the game's own widgets](#texts-for-the-games-own-widgets)
- [Tabs on the game's tab bars](#tabs-on-the-games-tab-bars)
- [Limits](#limits)

## A first screen

Put the XAML in your mod's folder, say `ui/shop.xaml`, and name the elements your code talks to with `x:Name`:

```xml
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" Background="#B0000000">
  <Border HorizontalAlignment="Center" VerticalAlignment="Center" Width="560" Background="#F0101214"
          BorderThickness="0,4,0,0" Padding="36,22,36,26">
    <Border.BorderBrush><SolidColorBrush Color="{StaticResource BrandYellow}"/></Border.BorderBrush>
    <StackPanel>
      <TextBlock x:Name="Title" Style="{StaticResource Headerstyle}" Text="REQUISITION"/>
      <TextBlock x:Name="Body" Style="{StaticResource Body_Medium}" Text="Nothing bought yet."/>
      <Button x:Name="Buy" Content="BUY" Padding="24,8" Margin="0,18,0,0" HorizontalAlignment="Left"/>
    </StackPanel>
  </Border>
</Grid>
```

Then open it and listen to its button:

```c
static void Bought(HfMod* mod, int screen, const char* element, void* user)
{
    HF_API(mod)->ui_set(mod, screen, "Body", "Text", "Bought one.");
}

static void Closed(HfMod* mod, int screen, const char* element, void* user)
{
    HF_API(mod)->log(mod, "the shop closed");
}

/* from hellforge_mod_init, a game event or the game thread */
int shop = hf->ui_open(mod, "ui/shop.xaml", HF_UI_MENU);
hf->ui_on(mod, shop, "Buy", Bought, NULL);
hf->ui_on(mod, shop, NULL, Closed, NULL);
```

The manifest needs `"sdk": 19`. Every call may come from any thread: HellForge queues it and runs it on the game thread
at the next game update, the only thread that may touch the game's UI. Callbacks run on the game thread.

## Kinds of screen

| Kind | What it is |
|---|---|
| `HF_UI_MENU` | A menu, as the game's own: the cursor shows, the player's movement, camera and buttons are held, and Back (Esc) closes it. It opens once no game menu is open or opening, on the ship or in a mission. One mod menu is open at a time; another mod's `ui_open` of a menu is refused while one is up. |
| `HF_UI_OVERLAY` | Over the game, on the ship and in missions, with no cursor of its own: for timers, counters and small panels. It does not take clicks. It stays until the mod closes it. |

A menu takes the game's unused menu slot 40, which the game itself never opens, so no game screen is lost.

## XAML

The XAML is parsed by the game's NoesisGUI 3.2.5, which reads WPF's XAML. `ui_open` takes a file of the mod's folder
(a relative path, no `..`, 4 MB at most) or the XAML text itself, starting with `<`.

The game's global resources are in reach with `{StaticResource ...}`, among them:

| Resource | What it is |
|---|---|
| `Headerstyle` | the game's heading text style |
| `Body_Medium` | its body text style |
| `BrandYellow` | the game's yellow, a `Color` (use it in a `SolidColorBrush`) |

Stock controls (`Button`, `CheckBox`, `Slider`, `TextBox`, `ScrollViewer`...) already have the game's look. A screen has
no code behind it: leave out `x:Class`, and wire it up from C with the calls below.

When the XAML does not parse, `ui_open` still returns an id; the screen is refused when it would open, and the mod's
log says so. The game's Noesis log line says why.

## Changing a screen from code

`ui_set(mod, screen, element, property, value)` sets a property of a named element (`""` or NULL: the screen's root)
from text, the way XAML would read it:

```c
hf->ui_set(mod, shop, "Body", "Text", "3 left");
hf->ui_set(mod, shop, "Title", "Foreground", "#FFE900");
hf->ui_set(mod, shop, "Buy", "Visibility", "Collapsed");
hf->ui_set(mod, shop, "Buy", "IsEnabled", "False");
```

Any dependency property of the element or its base types works, through that property's own type converter. A name
that is not there, a property the element does not have, or text that is not a value of it is logged in the mod's log
(`ui(1): no element named "Nobody"`).

## Clicks and closing

`ui_on(mod, screen, element, callback, user)` calls `callback` when the named element is clicked. It takes anything
with a `Command` property: a `Button`, a `MenuItem`, a `Hyperlink`. Only a menu screen takes clicks.

`ui_on` with element NULL calls `callback` when the screen closes, with element `""`: after `ui_close`, or when the
player presses Back on a menu. A screen that closed is gone; open it again for a new one.

`ui_close(mod, screen)` closes a screen. A menu closes the way the game closes its own, at the end of that UI frame, so
it is safe from inside a click callback.

## Texts for the game's own widgets

Some of the game's widgets take a text id, not a string: a tab bar's labels, for one. `add_text` (SDK 23) gives the
mod's own string an id that the game's text lookup answers:

```c
#define HAS(hf, call) ((hf)->size >= offsetof(HfApi, call) + sizeof (hf)->call)
uint32_t label = HAS(hf, add_text) ? hf->add_text(mod, "support_tab", "SUPPORT") : 0;
```

- The key is unique within the mod. The same key gives the same id in every session.
- A new text for a key takes the old one's place, so a label can change. A mod has room for 128 keys.
- The id is served from the call on, on any thread. It returns 0 when refused, and the mod's log says why.

`set_text` (SDK 23) answers one of the game's own text ids with the mod's string, in every language:

```c
if (HAS(hf, set_text)) hf->set_text(mod, 0x1234ABCDu, "SUPPORT WEAPONS");
```

- It shares `add_text`'s table and room. Another mod's later `set_text` of the same id takes its place.
- 0 done, 1 refused; the mod's log says why.

## Tabs on the game's tab bars

`add_menu_tab` (SDK 23) puts a label of the mod's on one of the game's own tab bars, after the game's labels. Clicks
and Q/E reach it as they reach the game's tabs:

```c
static void OnSupport(HfMod* mod, uint32_t tab, int selected, void* user)
{
    /* selected 1: the player picked SUPPORT; 0: another tab, or the screen closed */
}

uint32_t tab = HAS(hf, add_menu_tab) ? hf->add_menu_tab(mod, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", OnSupport, NULL) : 0;
```

| Bar | Where it shows | Vanilla labels |
| --- | --- | --- |
| `HF_MENU_TABS_ARMORY_CATEGORIES` | the Armory's overview, before a page opens | 5 |
| `HF_MENU_TABS_ARMORY_WEAPONS` | the Armory's weapons page: PRIMARY, SECONDARY, THROWABLE | 3 |
| `HF_MENU_TABS_ARMORY_ARMOUR` | the Armory's second category's page: helmet, armour, cape | 3 |
| `HF_MENU_TABS_ARMORY_COSMETICS` | the Armory's third category's page | 6 |
| `HF_MENU_TABS_LOADOUT` | the mission loadout screen | 1 or 2 |
| `HF_MENU_TABS_SPACE_STATION` | the Democracy Space Station | 3 |
| `HF_MENU_TABS_CUSTOMIZE` | the armory's customize screen of one weapon | 2 |
| `HF_MENU_TABS_INFO_TERMINAL` | the ship's Info Terminal | 1 |
| `HF_MENU_TABS_ARMORY_SKINS` | the Armory's SKINS page (SDK 24) | 0 |

- A bar holds 8 labels, so a bar takes as many mod tabs as it has room for. Mods get them in the order they ask.
- Picking a mod's tab does not run the game's select. The screen keeps what it showed, and the mod changes it.
- The callback runs on the game thread, also from inside the game's own tab change. It may call the game's code.
- The label is the mod's own text, made as `add_text` makes one.
- It returns 0 on another game build, so the mod can show its own UI. When the menus' code is not the reviewed one,
  the tab is not shown and the mod's log says so once the game has loaded.
- A mod's tabs go when the mod is taken out while the game runs.

### The SKINS page (SDK 24)

`HF_MENU_TABS_ARMORY_SKINS` puts a tab on a page of HellForge's own. The first such tab adds a
SKINS label to the Armory's categories, which takes one of that bar's 3 free places. Picking SKINS opens the weapons
page with the mods' SKINS tabs alone on its bar, in the order the mods asked, up to 8:

```c
uint32_t tab = hf->add_menu_tab(mod, HF_MENU_TABS_ARMORY_SKINS, "SUPPORT", OnSupport, NULL);
if (tab == 0) tab = hf->add_menu_tab(mod, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", OnSupport, NULL); /* SDK 23 */
```

- The page is the weapons page underneath: its grid and tab records are PRIMARY, SECONDARY and THROWABLE's, as the
  game built them. The picked tab's callback rebuilds the grid or covers it.
- A select the callback makes (the game's 0x14570B0 with a weapons index, 0 to 2) reaches the game. Any other index does not.
- A rebuild of the Armory list (`rebuild_list`, or a filter that changed; [Item lists](lists.md)) calls the picked
  tab's callback again with `selected` 1. Build the grid again from it, and ask for no rebuild inside it.
- Each time the game sets the weapons labels again (its input after the grid, the way back from CUSTOMIZE), the SKINS
  labels go back, with the tab picked last. Back or Esc closes the page to the overview with WEAPONRY picked.

### An item's size in the 3D preview (SDK 24)

The Armory's 3D preview fits its camera to the item's unit box. A model that draws outside that box, such as a backpack
shown as a weapon, comes out too big. `set_preview_fit` scales and moves one item there:

```c
HfPreviewFit fit = {sizeof fit, 0.5f, {0, 0, -0.1f}}; /* half as big, 10 cm down */
hf->set_preview_fit(mod, itemId, &fit);             /* itemId: a loadout id, such as add_weapon's */
```

- `scale` 0.05 .. 20 against the game's fit; 0, or a NULL fit, gives the game's fit back.
- `offset` is metres in the preview's own axes, z up, -5 .. 5.
- `thumb_scale` sizes the grid thumbnail the same way; 0 uses `scale`. `thumb_offset` moves its model on top of `offset`.
- Thumbnails frame from the side by the unit box, so a model drawn in a small part of its box needs both.
- An item with a fit is measured by its own box; `scale` 1 gives it that alone. For all others the game keeps one fit per
  kind of item.
- Any time; the shown item takes it at once. The item's grid thumbnail takes it too when it is drawn.
- `modloader.log` lists the first 32 boxes of items with a fit in a session ("preview fit: item ... box size ..."), to tune a fit.

## Limits

- 64 screens across all mods per session, and 256 click handlers.
- One mod menu at a time.
- Screens are client only: they are not part of mod sync, and each player sees only their own.
- Images and other files referenced from a mod's XAML are not served yet.
- Only the reviewed game build (25480438): on another, screens are refused and `modloader.log` says why.
