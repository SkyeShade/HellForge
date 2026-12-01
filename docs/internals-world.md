# How the world calls work

<!-- diataxis: explanation -->

This page is for people working on HellForge itself. It explains what the SDK 21 calls read and call in the engine.
The mod's side is in [modding/world.md](modding/world.md), and the rest of the mod machinery in
[internals.md](internals.md).

## What each call uses

The SDK 21 calls (`world_calls.c`) call the engine's own C API, the table at game.dll+0x3326308, as the game's Lua
bindings do. Each slot and the first bytes of its function are checked before the first call.

| Call | Reads or calls |
| --- | --- |
| `play_effect` | the World table (+0x8): create particles (+0x278), link them to a unit (+0x338); the Unit table (+0x18): node, pose, alive |
| `stop_effect` | the World table: stop spawning (+0x2A8) or destroy (+0x298). An id that already ended is ignored |
| `find_entities` | the health manager's records (game.dll+0x3326688) and the faction manager's masks (game.dll+0x3326CB8) |
| `armory_weapon` | the menu object (game.dll+0x347CE38): its state at +0; the customize screen at +0x158, its weapon at +0x10; the Armory at +0x60 |
| `add_menu_tab` | a menu screen's tab bar (the Armory's at +0x570): its labels (+0xDFE8, count +0xE068) and selected index (+0xE06C) |

- Effects play in the gameplay world, the Game's +0x10E8. A particles resource must pass the Application table's
  can-get check (+0x388) first, as an unloaded one crashes the engine.
- An effect is created at the node's world pose and linked with the "destroy" orphan policy. The unit's death then
  ends it.
- The Armory's selected id is read as its CUSTOMIZE finds it (0x1458192, 0x18D2270). The item list at the
  screen's +0x7FDE8 holds the selected category and index, each category's count and the ids in one array.
- The link call does not check its unit, so the unit's alive check comes first.
- A shared effect travels on the mod channel under the id `@hellforge.effects`, which no mod id can take. It names
  the entity by network id; the receiver finds it with `entity_of_network` and plays the effect on the game thread.

## The game's tab bars

`add_menu_tab` (SDK 22, `menu_tabs.c`) shares a screen's tab bar with the game. Every bar is the same widget, inside
the screen that the menu object (game.dll+0x347CE38) keeps for its state:

| Bar | Menu state | Screen (menu object +) | Bar (screen +) | Vanilla lists (game.dll+) |
| --- | --- | --- | --- | --- |
| Armory | 2 | 0x60 | 0x570 | 0x32E2688 (5), 0x33108B0 (3), 0x33111F0 (3), 0x32D4E28 (6) |
| Loadout | 11 | 0xB0 | 0xF950 | 0x32E26E8 (2, or its first 1) |
| Space Station | 32 | 0x150 | 0x10F8 | 0x21E9D00 (3) |
| Customize | 33 | 0x158 | 0x660 + 0x4D0 | 0x21E6738 (2) |
| Info Terminal | 34 | 0x68 | 0x4D8 | 0x328C9EC (1) |

- A bar takes up to 8 text ids through its label setter (0x17AAC50) and its selection through 0x17ABFC0.
- The list on show is found by its labels: the bar's first ids match one of the game's lists. The mods' ids follow.
- The Armory sets a vanilla list alone when a page opens or closes (0x1457350) and after the weapon grid (0x1457A10).
  HellForge hooks both and puts the mods' labels back before the frame is drawn, keeping the selected index. The
  other screens set their list when they open; HellForge's tick adds the mods' labels to the bar on show.
- A click or Q/E goes through the bar's update and then the screen's select with the bar's index. The Armory's select
  (0x14570B0) would read a tab record beyond its own, and the Loadout's (0x1470D90) would open a page by that index.
  HellForge hooks both and returns before them on a mod's index. The other screens' selects ignore an index past
  their own labels, so nothing of theirs is hooked.
- The callbacks follow the bar's selected index: on a mod's label it is selected, off it or with the screen closed it
  is not.
- The SKINS page (SDK 23) is the weapons page under HellForge's own labels. Picking SKINS on the categories selects the
  weapons category (screen +0x30) and opens its page (0x1457350, +0x34 set). Each time the game sets the weapons
  labels again, the SKINS tabs replace them and the title (0x17AB370) says SKINS.
- The bar's layout (0x17AC4B0) places the labels in its shown width (+0xE084, 1000 on the Armory, set again each
  frame by the bar's visual). HellForge's hook widens it up to 1500 units for labels wider than that (+0xE080), so a
  sixth category label (SKINS) shows without scrolling.
- The label setter and the bar's update are left unhooked. The Vanilla Plus Megapack places its own detours there,
  pinned to their first bytes, for its MODS tabs.

## Where to go next

- [internals.md](internals.md): the rest of how HellForge implements mods.
- [multiplayer.md](multiplayer.md): how co-op works, including the mod channel.
- [sdk-reference.md](sdk-reference.md): every SDK call, component, table and constant.
