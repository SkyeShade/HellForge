# Changelog

What changed in each HellForge release, newest first, as a player updating from the release before sees it. Numbers
are GitHub issues and pull requests (#24); short hashes are commits on `dev`. Each pull request adds its lines under
Unreleased, and a release renames that section ([CONTRIBUTING.md](CONTRIBUTING.md#changelog)).

<!-- docs-lint-ok: D5 a release log grows with every release; each section stays short -->

## Unreleased

On `dev`, since 0.5.0-beta.

### Added

- Mods can use `InteractableComponentData` and `InteractableMinigameComponentData` by name for entity parts,
  owned records and prompt or minigame edits.
- **Mod screens draw Chinese, Japanese and Korean text.** These characters came out as `?` before. The overlay now takes
  them from a Windows font (Microsoft YaHei, or JhengHei on Traditional Chinese Windows) the first time a screen draws
  them (#634).
- **Skip incompatible Lua mods.** The default-on Experimental setting skips confirmed Lua runtime mismatches for the
  current launch without changing the Mods page switches. Check Console or the mod's row to see why it was skipped.
  Moving a declared Lua dependency for launch does not prevent unrelated live mod changes (#628, #664).
- **The in-game editor's key can be changed.** It is still F8. On the editor's SETTINGS tab, click "Key that opens and
  closes the editor" and press the key you want, or Escape to keep yours. RESET TO F8 puts F8 back. The game no longer
  gets the key you pick (#592).
- Mod authors can group their settings with existing fields on supported Browse item pages in the
  in-game editor (#617).
- **Edit copied projectile stats in F8 (#618).** The changes stay on the copy, and Local Stats replays them
  even if the copy's numeric ID changes.
- **Item presets in the F8 editor (#610).** Save and reuse applied stat edits for individual items without replacing your
  other items' settings.
- **Everyone in your lobby is paid for the mission.** When the host finishes a mission, each player's own profile gets XP,
  medals, requisition, samples and weapon XP. A player who was cut off as the mission ended is paid once they join again:
  a Steam friend within 30 days, anyone else within an hour (#694).
- **Missions pay as the live game does.** XP and requisition come from what the squad did: objectives, outposts, time left
  and Helldivers extracted, times the difficulty. Medals grow with each mission of an operation. Each civilian or SEAF
  soldier killed costs 25 requisition, which the game shows, and a mission's requisition never goes below 0. A lost mission
  pays for what was done, without medals. Killing a Hive Lord adds 222 XP, times the difficulty, and the
  results screen shows its icon and counts it at that price (#695).
- **Search and Destroy, Eradicate, Repel Invasion and Rescue missions pay by difficulty.** Their main objective pays its
  price for each level, as the game's message in the mission says, and the results screen counts it the same way. The live
  game's results screen counts it once (#695).
- **Mission rewards you can set.** Settings has a new Mission Rewards section. Default Helldivers II Rewards pays what the
  live game pays, and mods can change it. Custom Helldivers II Rewards pays your own XP, requisition and medals, with a
  multiplier for each difficulty ([mission-rewards.md](docs/mission-rewards.md)) (#696, #697).
- **Everyone sees their own rewards on the results screen.** After a mission in your lobby each player's game shows what that
  player earned, not the host's numbers (#698).
- **Super Earth is playable.** Its seven mega cities now offer missions at every difficulty, as in the live war's
  Battle for Super Earth. Super Earth stays Super Earth's: an enemy attacks it. In All planets open the Illuminate
  attack. In Custom planets you can give Super Earth any enemy, with that enemy's subfactions and surges, like any
  other planet. The HellForge war and the live war stay as their servers send them.
- **Mission pickups you can set.** Settings has a new Mission Pickups section for what a pile of Forge Credits, medals or
  requisition pays. Default Pickups pays HellForge's own amounts, and mods can change them with the `pickups` part of
  `hellforge-rewards.json`. Custom Pickups pays your own. How often each amount comes stays as it is
  ([mission-pickups.md](docs/mission-pickups.md)) (#699).
- **High-Value Pickups pay.** Extracting with a Mutated Egg or Confidential Data paid nothing. It now pays every player in
  the squad 4 rare and 2 super samples, and the results screen shows them. Mission Pickups can change the amounts
  (#699).
- **Everyone sees their own pickup amounts.** When anyone in the lobby picks a pile up, each player's game shows the amount
  that player is paid, not the amount of the one who picked it up (#700).
- **Mods can add boosters (SDK 21).** `add_booster` puts a booster of the mod's own in the loadout's booster picker,
  with its own name, description and icon. Its effect is the mod's code (`booster_active` says when the mission has it)
  or its base booster's. All mods share 10 boosters. `examples/mods/booster-example` adds two
  ([boosters](docs/modding/content.md#boosters)).
- **The launcher can show other languages (#603).** Settings > LAUNCHER LANGUAGE picks one, or Auto follows Windows'
  display language. A language needs a word list, in the same format as the in-game editor's; none ships yet
  ([launcher-translations.md](docs/launcher-translations.md)).

- **Mods' warbonds can sell Forge Credits.** An item `{ "forgeCredits": 100, "cost": 25 }` in
  `hellforge-warbonds.json` gives 50, 100 or 300 Forge Credits, bought once, as the game's own warbonds give Super
  Credits. The Warbond Example's Forge Armory sells 100 ([warbonds](docs/modding/warbonds.md#items)).
- **More fields players asked for in the in-game editor (#638).**
  - Every round and projectile page has its Caliber, which with the drag sets how fast the air slows it.
  - Every explosion has Fire left behind: the G/40-K Melta Mine's flame pillar is its Small fire, and None puts it out.
  - The impact grenades, the G/40-K Melta Mine, the TM-1 Lure Mine, the TED-63 Dynamite and the MS-11 Solo Silo's
    missile have their Explosion delay, and the G/SH-39 Shield its Device duration.
  - Every vehicle, the TD-220 Bastion and TD-110 Maelstrom too, has a Damage multiplier and a Damage over time
    multiplier for its whole body and each damage zone: Critical, Normal, Reduced, Symbolic or None.
  - The R-2 Amendment, R-2124 Constitution and SG-97 Sweeper have a Bayonet (when fitted) melee section: its hit
    volume, which sets its reach, and its damage.
- **Three more editor fields from the feature requests (#640).**
  - The Helldiver page has Starting stims and Maximum stims, beside Stims from supply.
  - Every flamethrower has a Spool-up time, how long the trigger is held before the flames come out. That includes
    the TX-41 Sterilizer, the Flame Sentry, the Stoker's underbarrel, the guard dogs, the Lumberer, the FRV and the
    G-142 Pyrotech.
  - The Orbital Airburst Strike and Eagle Cluster Bomb have their Shrapnel count and Shrapnel cone. Every explosion
    that shows a shrapnel count has its Shrapnel cone too.
- **Search, filters, bulk actions and presets on the Mods page.** Search by name or id, and show only mods that are on,
  off or of one kind. Tick several mods, or Ctrl- and Shift-click rows, to enable, disable or remove them at once.
  Presets save which mods are on and their order under a name. Switching to one shows what changes first, and never
  installs or deletes a mod. Export list... writes your mods to a file a friend imports as a preset
  ([presets](docs/mods.md#presets-and-mod-lists)) (#633).

### Changed

- **Linux setup adds HellForge to the app menu, with an icon.** It writes
  `~/.local/share/applications/hellforge.desktop` and `~/.local/share/icons/hicolor/512x512/apps/hellforge.png` (#623).
- **GameGuard's leftover files are removed.** HellForge never runs GameGuard, and the live game uses Easy Anti-Cheat.
  The launcher now deletes GameGuard's files from your game copy (an early version copied them), from a Steam download of the game
  setup kept, and from Steam's own HELLDIVERS 2 when that runs Easy Anti-Cheat. A Steam game of another build keeps
  them. The launcher's log lists what it removed (#593).
- **The bundled Vanilla Plus is now CowboyBingus's Vanilla Plus Megapack.** It is 25 small mods in one, each switched
  on or off on the MODS tab of the escape menu, and it comes on. Vanilla Plus's three fixes are three of them. An update
  moves the old Vanilla Plus, and any Megapack copy you added yourself, to `mods-retired`. Your Megapack settings stay.
  Its mods:
  - Fixes: Better Stratagem Bounce, Hellpod Steering Unlocked, Reinforcement Beacons Fixed, Consistent Vaulting,
    Shallow Water Diving, Flame Damage Fixed, Enemy Collision Synchronized.
  - Weapons and gear: Arc Thrower Revamped, Sentry Aim Retention, Laser Sentry Cooldown, Sticky Grenade Handles,
    Foliage Pass-Through, Controllable Hover Pack, Holster Your Shield, Hellpod Drop Hold.
  - The ship and menus: Ship Station Hotkeys, Mod Options Menu, Mod Bindings Menu, Clickable Scrollbars, Armory
    Preview Cache, Match Your Colors, Better Lobby Management, Stratagem Hero Expanded, Sound Systems Rebalanced.
  - Know Your Constellation, whose forecasts are logged; its panel on the war table needs Bingus Shared Loader and is
    not in the bundled copy.
- **Mods can add 4,096 attachments and weapon patterns between them**, up from 1,024. When your mods add more than 1,024,
  friends need this HellForge to join you; an older one is refused and told to update. With 1,024 or fewer, 0.5's
  players join as before.
- **Games with many mod attachments start faster.** With 1,024 of them, adding them took about 4.6 seconds of the start;
  it now takes about 10 ms. Looking up their names while you play is faster too.
- **A weapon takes only the mod attachments its customize screen has cards for.** That is 127 cards, 64 on one tab, with
  the weapon's own among them. An attachment that no longer fits is left out whole, the same one on every start, and
  Console names it. Before, a weapon past that lost cards without a word.
- **Up to 256 packages.** HellForge holds up to 256 packages a session instead of 64, so mods with many packages are
  no longer refused while the game has room. Friends' packages leave 64 of them for your own (#597).

### Fixed

- **The game no longer dies seconds after some starts.** Windows could place `game.dll` across a 4 GB boundary, which
  its copy protection can't always handle, and the game crashed with 0xC0000005 before the menu. HellForge now keeps
  `game.dll` off these boundaries ([crash guards](docs/crash-guards.md), #437, #676, #683). The crashes in #503 and
  #652 were at the same address, so this is likely their cause too.
- A package that a mod loaded and a mission also used is loaded again when the mod next asks for it. Before, the game
  unloaded the package at the end of the mission and it stayed gone for the session (#684).
- An interrupted Sync Inventory could leave the normal game unable to connect on Windows, even after uninstall.
  A second process now retries cleanup if the capture dies. Uninstall checks the redirect and certificate before
  deleting HellForge. After a power loss, use **Play > Clean up**.
- **Copied attachments use their own models (#646).** A mod's copied optic, muzzle or magazine can display its own model
  when the original attachment's lookup key differs from its model's name. The original attachment is unchanged.
- **Editor changes past 8192 are kept.** A session now takes 32768 stats edits, four times as many. A Local Stats file
  over it was refused whole at the next start, so every editor change seemed reverted. The Mods page now names the
  count and the limit, and the editor warns when a save goes past it (#665).
- **Editor presets keep every saved change.** Enemy family swaps in spawn compositions, the patrol and straggler
  settings and other fields HD2R Editor has no key for were left out of a preset and its change count. They are
  written under HellForge's own keys now, which HD2R Editor skips and HellForge reads back (#663).
- **Mods' explosions and projectiles in the editor's pickers.** A mod's explosions were missing from the explosion picker
  when the game loaded its projectiles after its entities. The editor now looks again once they load. Mods' projectiles
  are in the projectile picker too, under Mods, with their names.
- **Sandboxed sessions keep the loadout and settings when one file can't be written back (#649).** One file in the
  installation that was read-only or held by another program (a sync client, an antivirus scan) stopped the whole copy
  back after a sandboxed session. The next launch then started from an empty profile. Read-only files are
  now replaced, a held file is tried again, and one that still fails no longer stops the rest. `session.log` names it.
- **Windows Sandbox leaves less data after a normal quit (#586, #587).** Finished sessions no longer keep a second
  copy of the verified shader cache. The next launch still reuses the saved copy.
- **No more crash at start with Hell Forge Difficulty and mod attachments (#574).** Level 11's mission countdown and
  mods' weapon attachments both add rows to the game's entity deltas. When the countdown went first, the game could
  crash as it loaded. The countdown now waits for the attachments. A table that can't be read is left alone and
  logged instead of crashing.
- **Magazine and attachment edits work with mods that add attachments or patterns (#582).** With a mod such as
  Scope of Authority on, editor and stats file changes to a weapon's magazine size, starting and spare magazines and
  attachments said "next respawn" but never reached the game. The game reads a copy of those values that HellForge
  makes to add the mods' attachments, and the edits went to the original. The copy now follows them, from your next
  respawn.
- **A stratagem's Input code shows its arrows again (#566).** The in-game editor showed garbled text such as "â??"
  instead of the arrows, so the code could not be edited from what it showed. Type U, R, D and L, or the arrows.
- **The editor no longer says NEXT BOOT for changes the game already took.** An attachment's or default magazine's
  stats and a status multiplier change when you apply them. A weapon takes them when it is next built. Their pages
  still said NEXT BOOT, while the CHANGES list said EDITED. A stratagem's unlimited mission uses now read "next
  mission", not "next launch".
- **The Vanilla Plus Megapack on HellForge 0.5.** Since 0.5 makes room for 4,096 entities, the pack no longer found
  your Helldiver. Vaulting, diving, the hover pack, shield holstering, Match Your Colors, reinforcement beacons and
  the ship hotkeys waited for it in vain. Armory Preview Cache no longer found the item catalogue 0.5 moved. Both are
  read where the game has them now.
- **The Megapack's Hellpod shortcut is F9.** It was F8, which also opens the in-game editor. A key you bound yourself
  stays.

- **No crash entering the ship with Difficulty 11 and mods' attachments.** The game's entity delta table has rows
  after its last named delta that are not deltas. The level 11 countdown's copy kept them, and the attachments followed
  their values past the end of the copy (`c0000005` at `hellforge_modloader.dll+0x88b94`). Both now follow only named
  deltas, on the game thread (#496, #518).
- **Crashes opening or reopening a weapon's customize screen.** A paint the weapon's item block lacks left its card
  from the screen's last build, whose item was freed by then, so the third or so reopening of a support weapon's
  CUSTOMIZE crashed. Each build now starts with an empty card list. A card left with no item or type, as also happens
  right after the Armory unloads packages, is skipped where it is drawn and sorted last, instead of crashing the game
  at `game.dll+0x1493712` (#536, #547).
- **PLAY works again when a sync's catalogue cannot be used.** The launcher stayed at "no game catalogue" until the
  next good sync. Such a game now plays with HellForge's built-in catalogue, as one never synced does. The launcher
  says to run Sync Inventory again.
- **Co-op no longer crashes when a mod copies a part the game sends no network type for.** A `register_entity` or
  `add_entity` copy of such a part (a vertical grip, say) took a short id of its own. On the other machines, every mod
  entity sorted after it then arrived as the one before it. Equipping a mod gun crashed the whole lobby at once, even
  with everyone on the same mods. Such a copy now has no short id, as its base, and no longer crashes when it spawns in
  hand. Its log line says `short id -1` (#548).
- **The Mods page keeps its place when you change a mod.** Switching a mod on or off, opening its details or moving it
  made the list jump back to the top or to the Per Player group. It now stays where you were (#535, #553).
- **The game no longer crashes after the title screen when a mod's start-up is slow.** A weapon that fires a projectile
  a mod added could be built before HellForge had made room for that projectile. This happened when a mod's
  `HF_EVENT_GAME_LOADED` handler took a few seconds. Such a weapon now fires its base's projectile until the room is
  made, and its own from then on (#544).
- **Spawn Composition edits in the editor now stay after a restart.** A group's count, and some tech level and
  player count changes, went back to the game's at every launch, while the enemy family stayed. The saved edits of a composition are
  now checked together, so a count no longer waits for its group's enemy family (#502).
- **The Galactic war map shows Super Earth as Super Earth again, not "WAYWARD".** The war data has two placeholders,
  NEW INSIGHT and WAYWARD, at Super Earth's spot with no sector. The map drew them on top of Super Earth, so its
  tooltip and a click went to WAYWARD. They're now left out of the map, the planet search and Custom planets. All
  planets open no longer gives them a campaign.
- **Every mapped function resolves by name.** The loader kept only the first 512 of the 559 functions mapped for
  game build 25480438, so `function` and `hook_function` answered "not a mapped function" for the rest, `UnitWorldPose`,
  `UnitNode` and `LightSetEnabled` among them. It now has room for 1,024, and a mappings update that outgrows that fails
  the build, for mapped globals too (#597, #604).
- **Adding several mod zips at once no longer closes the launcher.** Add mods... and the Mods page read the mods folder
  at the same time and could delete each other's unpacked copies, so an update went in beside the mod it updates. A
  zip replaced during that reading no longer breaks the page, and an error while adding is a line in the log (#635).
- **The Mods list stays where it was when a mod changes.** Switching, moving, removing or updating a mod draws the list
  again. The rows in view now stay in place, and the switch or button that had the keyboard focus keeps it (#635).
- **Mods' boosters can be picked in the loadout (#651, #659).** Picking a booster a mod added with `add_booster` (the
  booster example's, for one) went back to no booster or the one picked before. The loadout sent any booster past the
  game's 20 as "no booster". It now sends the mod's.

### For mod makers

- **Mods can change mission rewards.** `hellforge-rewards.json` sets any of the values a mission pays by: prices,
  difficulty multipliers, medals, the penalty for killing civilians and SEAF soldiers, and a lost mission's share. No
  code is needed. A player's own values are never changed. `examples/mods/rewards-example` changes a few
  ([mission rewards](docs/modding/rewards.md)) (#696).
- **Room for 4,096 attachments and weapon patterns across all mods.** One weapon takes as many as its customize screen has
  cards for: 127, and 64 on one tab, its base's among them. Spread a large set over several weapons
  ([attachments](docs/modding/content.md#attachments-of-your-own)).
- **Copied projectiles can have display titles (#617).** Set `HfProjectile.title` to label your copy for tools without
  changing its identity or what fires it.
- **Mod-owned editor settings (#617).** Authors can offer typed local settings and named choices on an existing Browse
  item page. The editor can report when a setting takes effect and whether the mod saved it.
- **A manifest can say which mods it requires and where it loads.** `requires` names mods with the versions that
  work, and `loadAfter` and `loadBefore` place the mod next to others. The Mods page and the Console warn when one is
  not met, and Fix order moves the mod on the player's click
  ([required mods and load order](docs/modding/concepts.md#required-mods-and-load-order)) (#632).
- **An added weapon's armory traits can be set.** `hf_record` and `hf_set` on `LoadoutEntry` reach the weapon's own
  loadout entry, so its trait labels (armour penetration, Explosive, Stun...) change for that weapon only. Before, both
  found no record ([what it shares](docs/modding/content.md#what-it-shares)) (#597).
- The crash note in `modloader.log` covers Lua errors too (`crash: Lua error e24c4a02 raised: "..."`), with the
  message, the game addresses on the stack and the modules outside the game. One that no Lua call catches ends the
  game. The game's log then says only `Unhandled exception: 3796650498 (0xe24c4a02)`. This happens at the first planet
  hover when a Lua mod replaced the game's boot script and did not start it, and the note says so (#568, #581, #605).
- **Skinned models bend.** A mod model's skinned glTF mesh keeps up to four weighted joints per vertex, in the
  game's own skinned layout, so belts, straps and cables bend between joints as clips move them
  ([models](docs/modding/models.md#meshes-lods-and-shadows)). Models without weights build as before (#598).
- **BC7 textures.** A data spec texture can be `"format": "bc7"`, the game's own format for a weapon's `base_data`.
  It keeps a normal map about twice as close to the PNG as `bc3`, at a quarter of `rgba8`'s size
  ([textures](docs/modding/textures.md#formats)) (#598).
- **A unit edit renames material slots.** A unit `edit` with `slots` renames a game unit's material slots, so a support
  weapon whose body has a slot of its own, such as the Stalwart, takes the game's paints on `m_weapon`
  ([data](docs/modding/data.md#edit)) (#598).
- **`load_package` loads any weapon, sentry, vehicle, backpack or pickup of the game (#684).** Mods can now load the
  melee secondaries, for example. They can pass the item's entity instead of looking up its package. Packages of armor,
  helmets, capes and vanilla stratagems work too, as do game packages a mod's data patches (#578).
- **`load_package` takes the FRVs' call-in packages.** A mod that copies the M-102 Gunner, M-103 Supply or M-104
  Incinerator FRV can load its base's package, which holds the vehicle's models and animations. Without it the copy
  showed a purple "?" and crashed as it landed. Package ids read by Yui Astin (#555).
- **11 UI element functions by name, to build your own UI.** `hf_fn_` now reaches the game's calls that set up a UI
  element or a text element and add it to a parent. Others set its position, size, pivot, anchor, opacity and layer,
  and lay it out ([SDK reference](docs/sdk-reference.md#functions)). They are for calling, not hooking (#570).
- **Animation events and states by name.** `hf_fn_TriggerAnimationEvent` and `hf_fn_SetAnimationVariable` send an
  entity's animation state machine an event or a variable, as the game's own code does, and both can be hooked.
  `hf_global_AnimationManager` is the manager they use. Three more start one part of the way in or at a speed,
  like the game's reloads. Seven unit calls reach a unit's state machine directly. They check for an event and send
  one now, queued, or with a start and a speed. Others read each layer's state, switch a layer straight to a state,
  or queue a variable ([SDK reference](docs/sdk-reference.md#functions)) (#572).
- **First-person animations.** First person is a unit of its own with its own state machine, and
  `hf_global_AvatarManager`'s `first_person_unit` names it, so the unit calls reach it. `hf_fn_AbilityAnimationEvent`
  sends the Helldiver's reloads and draws to both views, and can be hooked (#572).
- **A premium entry can name alternatives.** `any:<entry>,<entry>` in a manifest's `premium` list is owned when any
  listed entry is, such as `any:item:<token>,item:<token>` for a warbond's two tokens. Each listed entry counts toward
  the 32 entries, and a nested `any:` refuses the mod. The docs also no longer say that an `item:` the game data
  doesn't name is never owned: it is owned once the synced inventory holds it
  ([premium content](docs/modding/concepts.md#premium-content)) (#635).
- **Attachments on weapons with weapon levels.** An attachment a mod adds to a primary was held but missing from its
  Customize screen. It now shows there from weapon level 1 (#636).
- **The loadout screen's stratagem slots by name.** `hf_fn_` now reaches 20 more of the game's functions. They build a
  lobby card's loadout panel, show a loadout on it and write it back, and move its focus and hover. Others put a
  stratagem in a card's slot and send the card's loadout to the lobby, or open the stratagem selection and take its
  input. The rest set up the slot widgets and their outlines, and read menu input and the cursor. Ten can be hooked
  ([SDK reference](docs/sdk-reference.md#functions)) (#630).
- **The in-mission stratagem list by name.** `hf_fn_` now reaches 13 more of the game's functions. They load, copy and
  empty a player's stratagem list, use one of its entries as its beacon activates or ends, and start its cooldown.
  Others tell whether an entry can be used now and whether the Eagles have uses left, and open and update the HUD's
  list. Twelve can be hooked ([SDK reference](docs/sdk-reference.md#functions)) (#631).
- **Stratagem balls, the ship inventory and the input by name.** `hf_global_` now reaches three more of the game's
  objects. `StratagemBallManager` keeps each stratagem ball's stratagem with its row in the player's stratagem list,
  and `ShipInventoryManager` holds lists of stratagem types that the in-mission list checks before it lets one be
  used. `InputState` says whether the player last used a mouse or a gamepad. Two functions set a ball's stratagem and
  tell whether a ball holds a row of a player's list. They are for calling, not hooking
  ([SDK reference](docs/sdk-reference.md#globals)) (#637).
- **SDK 22: effects on entities, entities near a point and the armory's weapon.** `play_effect` hangs particles on
  an entity's node, and with `HF_EFFECT_SHARED` every machine of the lobby plays them too. `find_entities` lists the
  living enemies, allies or neutral entities within a radius, nearest first, with health, faction and side, filtered by
  type or faction if asked. `armory_weapon` gives the weapon selected in the Armory or shown on the customize screen
  ([world calls](docs/modding/world.md)) (#600).
- **Paints on secondaries and support weapons.** Every secondary and support weapon, the game's and mods' copies of
  them (an `add_entity` copy with `own_all`), gets the game's 12 paints and takes mods' weapon patterns, held with the
  weapon or its stratagem ([patterns](docs/modding/patterns.md#where-it-shows)). The Armory still shows CUSTOMIZE on
  primaries only and lists no support weapons, so a mod opens the game's customize screen for them
  ([how it works](docs/internals-arrays.md#paints-on-secondaries)) (#599).
- **`content()` lists weapon patterns.** Mods' `add_pattern` paints come last as `HF_KIND_WEAPON_PATTERN`, with their
  paint item, base, name and swatch, so a mod can offer them in a picker of its own
  ([finding content](docs/modding/content.md)) (#599).
- **SDK 23: texts, menu tabs, stratagems placed and item picks.** `add_text` gives a mod's string a text id and
  `set_text` answers one of the game's own ids ([texts](docs/modding/ui.md#texts-for-the-games-own-widgets)).
  `add_menu_tab` puts a mod's label on the game's own tab bars: the Armory's four, the Loadout, the Space Station, the
  customize screen and the Info Terminal ([tabs](docs/modding/ui.md#tabs-on-the-games-tab-bars)). `place_stratagem`
  lists a vanilla or another mod's stratagem under a mod's selection heading, and `set_stratagem_icon` gives a vanilla
  one a mod's icon ([headings](docs/modding/selection-headings.md#vanilla-stratagems-under-your-headings)). `item_pick` and
  `set_item_pick` read and set a weapon's, pack's or emplacement's customization picks, as the customize screen does
  ([ammunition](docs/modding/content.md#ammunition-of-your-own)) (#601).
- **Buttons over the game's menus.** `take_clicks` (in `HfDraw`) gives a screen that is not modal a box where it takes
  the mouse's clicks, so a mod can put a button over a game menu ([click boxes](docs/modding/overlay.md#click-boxes)) (#601).

### For launcher developers

- **`mods` lists each mod's dependency problems.** `dependencyProblems` gives each unmet `requires`, `loadAfter` or
  `loadBefore` with its kind, the other mods, the page's text and a `fixOrder` for `mod-order`
  ([external launchers](docs/external-launchers.md#mod-dependencies)) (#632).
- `mods-stage` reports launch-only Lua skips in `compatibilitySkips` and dependency warnings in `notices`.
  It moves declared Bingus and HD2Runtime dependencies ahead of their add-ons without changing saved order (#628, #664).
- **result.json says how much of the shader cache a sandboxed session dropped.** `sandboxShaderCacheDiscardedBytes`
  is the size of the verified duplicate of `pipeline_library.cache` removed after a normal exit and a successful
  copy-back; it is absent otherwise ([external launchers](docs/external-launchers.md)) (#587).
- **A mod's `premium` requirement in `mods` can be an `any:` list.** `requirement` may read
  `any:item:<mixId>,item:<mixId>`, owned when one of them is; its `name` reads like "item 1 or item 2"
  ([external launchers](docs/external-launchers.md)) (#635).
- **Presets and mod lists from the CLI.** `mod-presets` lists the presets with what switching to each would change.
  `mod-preset --name <name>` saves, switches to, renames or deletes one. `mod-list` exports the enabled mods or imports
  a list as a preset ([external launchers](docs/external-launchers.md#presets-and-mod-lists)) (#633).
- **Animation events as a game event.** `hf_on_animation` tells a mod each event the game sends an entity's animation
  state machine: the entity, the event's name hash and whether it also goes to the other machines
  ([Logic at run time](docs/modding/runtime.md#game-events)) (#573).

## 0.5.0-beta (2026-11-18)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.5.0-beta). Engine 0.1.58, mod SDK 20.

Room for about 1,000 enemies, with each difficulty's enemy limits in the editor, and missions that run faster with
many enemies and on large maps. Explosions no longer knock you down through cover, and level-11 drops that never
landed are fixed. The editor gains enemy combat and spawning, missile spread, stratagem input codes and many missing
fields. Mods can add enemies, explosions, sprays, attachments, patterns, warbonds, screens in the game's own UI, and
weapons from models, textures, animations and sounds of their own (SDK 17 to 20).

The HellForge war is the new default: one galactic war shared by every HellForge player. Settings adds language
packs, and the launcher says when a newer HellForge is out.

### Added

- **Custom planets: a war where you pick each planet's enemy, subfactions and surges.** The launcher's new Galactic war
  page holds the war choices that were in Settings, and a galaxy map. Custom planets starts as All planets open: click
  a planet on the map to give it to an enemy and pick its subfactions (the Jet Brigade, Predator Strain...). Enemy groups can surge or be left out (a Hulk
  surge, no Bile Titans). A change reaches the game within a minute, and everyone in your lobby plays with your
  planets ([custom planets](docs/planet-modifiers.md)).
- **Enemy limits on Mission Difficulty.** Each difficulty has the counts the game keeps in its code as fields:
  - the patrol gate (100 living enemies) and the roaming gate for spawners, travellers and stragglers (70);
  - the gate on every other spawn (448);
  - the despawning that recycles about one far enemy a second once 100 are alive: on or off, where it starts, how
    far is far.

  They keep the game's values until changed and apply at once; in co-op the host's count
  ([stats mods](docs/modding/stats-mods.md#enemy-limits)). With the room for about 1,000
  enemies (under Fixed), they can go that high.
- **Patrol caps past 128.** Up to 1000 per faction. The game's patrol gate still stops patrols at 100 living
  enemies unless the difficulty's Enemy limits raise it (above).
- **Patrols under a second.** The patrol interval goes down to 0.1 s; the 1 s floor was the editor's.
- **Travellers and stragglers on Mission Difficulty.** Per faction, the seconds between travellers (Shriekers,
  Gunships, War Striders) and how many roam at once. Stragglers top up the map's guards: their interval, batch and the
  cap on guards and stragglers together.
- **Enemy combat in the editor.** Enemy pages get new sections:
  - Movement: each behaviour's move speed, the charge's speed, steering and tracking angle, turn speed.
  - Detection: how far it sees ahead, to the sides and behind.
  - Melee attacks with their damage and AP. Hunters and Pouncers had no Attacks before.
  - Damage Taken: fire, arc, gas and other element multipliers.
  - Status Effects: the buildup each status needs, its damage and duration, and a status it is immune to added, such
    as stun on a Bile Titan.
- **Enemy armour and AP to 1000.** Above 10 no vanilla weapon hurts that part. Enemies are the host's in co-op, so the
  host's values apply to everyone.
- **Enemies' death explosions in the editor.** A Hulk's burst and final blast, a Rocket Devastator's backpack, the
  turrets', tanks', Factory Striders' and spore and bile bugs' death explosions are on their enemy pages. Pick another
  explosion (a mod's too) or none, for that enemy only. Stats mods take them as well, and in co-op the host's choice is
  what everyone sees ([stats mods](docs/modding/stats-mods.md#death-explosions), #525).
- **What summoning enemies summon.** The Impaler's page has Summons: tentacles and the Alpha Commander's Summons:
  warriors: which Terminid family they call up and how many a call (0 to 16). The host's choice decides, as with all
  spawning ([stats mods](docs/modding/stats-mods.md#spawning)).
- **Spawn compositions say what they are.** Each one is named by its role (Patrol, Map guard, Reinforcement,
  Traveller, Straggler, Convoy, Air support, Guard post) and the enemies it draws, "Patrol: Hunter, Scavenger", with
  its faction, family and row under the name. Each group picks the enemy family it draws from, and the first empty
  group adds enemies to the composition.
- **Rosters and compositions by difficulty.** Spawn Rosters and Spawn Compositions have D1 to D11 chips: a roster
  row shows where its weight is above 0, a composition where its tech levels reach. Compositions filter by faction too.
- **Missile spread in the editor.** Every seeking missile's page has a Spread group: whether its missiles veer off
  their launch line, how far and which way, the curve they fly after, and how fast they swing back onto the target.
  The W.A.S.P., the Missile Pistol and the Warrant have it on; the Spear, the Commando and the others can turn it on.
  Mods reach it as `missile.spread.*` and `function_missile.spread.*`.
- **Stratagems that rearm.** Every stratagem but the Eagles has "Rearms after uses" beside its mission uses. Ticked,
  its uses go with no cooldown between them, the cooldown starts once they are spent, and they come back when it ends;
  the HUD shows the uses left counting down and refilling ([stats mods](docs/modding/stats-mods.md#rearms-after-uses)).
- **RESET ALL in the editor's Errors list.** Two clicks stage a reset of every refused field, as each row's RESET does.
- **Stratagem input codes in the editor.** Every stratagem's call-in section has Input code, shown as arrows and typed
  as U, R, D and L, 1 to 10 directions. It applies at once, the HUD's arrows too, and each player's code is their own.
  Stats files take it as letters (`"stratagem.input_code": "UULRD"`) ([stats mods](docs/modding/stats-mods.md#stratagem-input-codes)).
- **Impact payloads on stratagem rounds.** The Eagle 110mm Rocket Pods, the Eagle strikes, the orbital shells, the
  sentries and the emplacements get the Impact payload picker the hand-held weapons have.
- **The editor's presets can be saved over again.** Each preset in PRESETS has SAVE OVER beside IMPORT, as HD2R
  Editor had: a second click within a few seconds writes your saved changes into that preset, keeping its name.
- **Heatsink counts on the Sai's Improved Cooldown heatsink.** Its changes left the heatsink counts to the weapon, so
  it always had the Sai's own. The editor now has Starting heatsinks, Heatsinks from supply and Spare heatsinks on it
  (and Heatsinks from supply on Improved Heatcapacity); set, HellForge adds them to the heatsink's changes, and 0 keeps
  the weapon's.
- **Firing ability in the editor.** Every hand-held weapon has the ability each shot starts: its firing motion, the
  Eruptor's bolt cycle, a shotgun's pump, the Variable's stagger. Pick another weapon's to swap the
  motion, or None to drop it; the Variable and Bullet Storm also show their fire-mode-7 one, the W.A.S.P. and Warrant
  their lock-on one.
- **More weapon rows in the editor.** The Stalwart, FLAM-40, Sterilizer, Epoch, W.A.S.P., Meltagun, Cremator and
  Breaching Hammer have a reload duration. Weapons that load round by round (shotguns, the Bushwhacker, the Autocannon,
  revolvers) have Rounds per reload. Support weapons that fire have Suppressed, the BFGL and the Railgun have their
  rate of fire, and the Laser Cannon, Epoch and Meltagun have their third-person reticle. Mods reach rounds per reload
  as `rounds_per_reload` on `WeaponRounds`.
- **Ricochets in the editor.** Every round's flight section has Ricochets, Ricochet angle and Ricochet minimum speed.
  Ricochets 0 keeps a grenade launcher's or grenade pistol's grenade from bouncing off what it hits (they have 1), and
  works on bullets too. Mods reach them as `ricochets`, `ricochet_angle` and `ricochet_min_speed` on a projectile row.
- **Fuses in the editor.** Every round's flight section has Lifetime, Lifetime variance and Arming distance: a grenade
  that hits before it has flown that far bounces instead of going off. Explosion pages show their bomblets' fuse, and
  shrapnel counts go to 512.
- **More of the editor's missing fields.** The FAF-14 Spear, W.A.S.P., Commando, Warrant, Missile Pistol and the seeker
  grenades have their lock-on range, and their missiles their seeker range. The B/MD C4 Pack has its charges from
  supply, the MD-I4 Incendiary Mines a status pick, and the E/GL-21 Grenadier Battlement its gun's handling and
  ammunition. The MS-11 Solo Silo has its remote's handling and its missile's payloads; the Spear an impact payload.
- **Vehicles' durable damage share in the editor.** Every vehicle page has Durable resistance under Health & Armor and
  in each damage zone, the same rows enemy and other entity pages have.
- **The in-game editor in other languages.** The editor shows its text from a word list in its `translations`
  folder, chosen on its settings page or by Windows' display language. Chinese, Japanese and Korean text uses a
  Windows font that has the characters ([translating the editor](docs/editor-translations.md)). The word-list format
  follows YEYINGSHENZI's Chinese localization of the editor (#425, #426).
- **Shields that stop grenades.** The FX-12 Shield Generator Relay, G/SH-39 Shield and SH-32 Shield Generator Pack have
  a **Stops grenades** setting in the editor, off by default. Grenades, throwing knives and self-destruct drones bounce
  off the bubble from outside, and ones thrown from inside still leave. Helldivers, enemies, vehicles and stratagem
  balls pass as before. The setting applies at once, also to a shield already up (#286, #287, #288).
- **Shields that stop enemies.** The FX-12 Shield Generator Relay has a **Stops enemies** setting in the editor, off by
  default. Enemies stop at the bubble and break it with their own attacks, charges end there with their hit reaction,
  and pounces stop on it. Enemies already inside stay inside, and Helldivers pass.
- **Shields past 10,000 health.** A shield set stronger than that keeps its value: the network type that capped it now
  widens to match.
- **Backpack ammo past 1,023.** The editor now takes backpack ammo up to 1,048,575 on any backpack. The HellForge Editor
  widens `deposit_value` to 20 bits for everyone, so it now counts as a shared mod: friends need the same HellForge version.
- **Each player's deployables and orbitals keep their own stats in co-op.** A relay, sentry or orbital a player calls in
  now carries the stats that player set in the editor, on every machine. Before, a friend's Shield Generator Relay or
  Orbital Laser played with your own values on your screen ([deployables in
  co-op](docs/multiplayer-in-game.md#deployables-in-co-op), #431).
- **The HellForge war**, now the default war (04 GALACTIC WAR > HellForge war): one galactic war shared by every
  HellForge player, with its own major orders and dispatches, from HellForge's war server (`https://war.hf-mod.com`).
  The war updates every minute while you play, and your missions count towards it. Without a connection the last war
  fetched is used, and without that the frozen war. Installations that saved their settings before keep the war they
  had. Settings has a War server field for trying a server of your own ([docs/hellforge-war.md](docs/hellforge-war.md)) (#393).
- **War scripts.** A `war-script.json` in your HellForge folder adds your own major orders, dispatches, reward mail and
  planet modifiers (such as an extra stratagem for everyone on a planet) to the war. Edits show in game within a
  minute ([docs/war-script.md](docs/war-script.md)). Mail rewards can be claimed once by every player. The major order,
  dispatch, mailbox and episode screens also get a proper empty answer now, where they got an error before (#393).
- **Weapons level up.** Your primary gains the mission's XP, won or lost, and mod weapons do too. A friend who joins
  your game doesn't earn weapon XP yet (#297).
- **Many more mod weapons.** Mods can go past the old limit of about 20 weapon copies. HellForge moves the game's item
  catalogue at start-up, so it keeps 40,960 items and 1,024 progression packages (#297).
- **Room for 1,024 projectile types and 512 damage types from mods.** Mods with many weapons can add up to 1,024 new
  projectile types between them. Past the 161st, the co-op field that carries a projectile type widens from 9 to 11 bits
  on every machine, so types above 511 reach other players too (#297, #432).
- **Room for 1,024 new stratagems across all mods (was 48).** The loadout picker's frame is sized for every type, and
  past 106 new stratagems the type travels in co-op in 16 bits instead of 8, so every player needs the same mods, as
  before. The picker still shows 256 cards, about 160 of them new ones
  ([limits](docs/modding/content.md#limits); #342).
- **Mods can add attachments to their weapons (SDK 17).** `add_attachment` copies a vanilla magazine, muzzle, optic or
  other item under an id of its own, optionally with the mod's own model, and offers it on weapons mods added. The
  player holds it from the start. Mods have room for 1,024 attachments and weapon patterns between them, each taking a
  catalogue item on each of its weapons; when the catalogue is full, the backend's log names the ones left out. One that
  keeps its base's model loads the base's package ([attachments](docs/modding/content.md#attachments-of-your-own); #319,
  #444).
- **Mods can add enemies of their own (SDK 17).** `add_enemy` gives an entity a roster row with its own spawn group,
  weights, cost and limits, tied to no vanilla enemy. `add_enemy_squad` adds squads that send those groups as patrols,
  guards, stragglers, outpost garrisons, reinforcements, border flyers, convoys or air support. `add_enemy_swap` adds
  a replacement rule. An enemy names the packages its entity needs, and HellForge loads them. No vanilla enemy is
  replaced, and any entity can be an enemy ([new enemies](docs/modding/enemies.md)).
- **Entities built from parts (SDK 17).** `parts` in `register_entity` and `add_entity` takes each component's record
  from an entity of your choice, with or without a base ([an entity from
  parts](docs/modding/enemies.md#an-entity-from-parts)). A component with no records goes by number, such as `"#52"`
  (#339, #340).
- **New explosion, beam and arc types for mods (SDK 17).** `add_explosion`, `add_beam` and `add_arc` copy a vanilla type
  with its own damage, radii, length or chained arc, up to 512 of each across all mods. A projectile names its blasts in
  `impact_explosion` and `expiry_explosion`, and a weapon its `beam` or `arc`
  ([projectiles and damage](docs/modding/projectiles.md)) (#298).
- **295 explosions and 342 damage ids by name.** The catalogue lists them as `HF_EXPLOSION_` and `HF_DAMAGE_` constants
  for mods (#298).
- **A mod weapon's own explosion, beam and arc in the editor.** Its page shows them with the damage they deal, and mods'
  explosions are offered wherever the editor picks an explosion (#298).
- **Mods can make sprays of their own (SDK 20).** `HfWeapon.spray_damage` gives a flamethrower or Sterilizer copy a
  damage of its own, in a spray record of its own, so it burns harder, or with another status, without changing the
  base. The `SprayWeapon` fields are in stats files and the editor shows a copy's own damage
  ([sprays](docs/modding/projectiles.md#sprays)).
- **Mods can add patterns (SDK 18).** `add_pattern` copies a vanilla pattern under an id of its own, with the mod's
  colour and masks in place of the base's. A copy of a weapon paint is in the armory's pattern slot of every weapon that
  offers the base, or of the weapons the mod names. A copy of a Pelican, hellpod or vehicle skin joins the hangar for its
  whole family. The player holds them from the start ([patterns](docs/modding/patterns.md)).
- **48 mod paints a weapon.** A weapon's customize screen lists up to 127 cards instead of 64, so mods' paints go up to
  48 on one weapon instead of 16. Only on game build 25480438; otherwise the limit stays 16 (#498).
- **Camouflage shapes of your own.** A data spec can add layers to one of the game's array textures after its own
  (a texture `edit` with `layers`). A LUT cell takes `[r, g, b, a]`, so a weapon paint can pick any camouflage layer,
  the game's or a mod's ([patterns](docs/modding/patterns.md#camouflage-shapes-on-weapons), #499).
- **Mods can add warbonds.** A mod's `hellforge-warbonds.json` lists warbonds with up to 15 pages of up to 10 items each,
  priced in medals, requisition, samples or Forge Credits, with later pages opened by what was spent
  ([warbonds](docs/modding/warbonds.md)).
  - Pages can sell game items and the mod's own weapons and stratagems, which stay out of the armory until bought.
  - Up to 99 mod warbonds are listed after the game's, where the game lists 32 warbonds in all. Each has its own name,
    look and art (a plain card without any), and its prices and texts show its currency. Past 32 warbonds the column of
    dots beside the cards shows the group of up to 32 the current one is in.
  - Each has its own Helldiver beside its card: a game warbond's background and pose, and the armor, helmet, cape and
    armory weapon the mod names (its own weapons included).
  - A warbond can cost Forge Credits, paid once with the game's warbond button, and an item can have a currency of its
    own, which the claim button names when the player cannot afford it. Only prices in the warbond's own currency count
    as spent on it.
  - An item the player has already, from the game's warbonds or another mod's, shows claimed and is not sold again.
- **Mods can make screens in the game's own UI (SDK 19).** `ui_open` shows a mod's XAML through the game's NoesisGUI,
  with the game's fonts, text styles, colours and controls. A screen is a menu (the cursor shows, the player is held,
  Back closes it) or an overlay on the ship and in missions. `ui_set` changes any property from code, and `ui_on` calls
  the mod when a button is clicked or the screen closes ([screens in the game's own UI](docs/modding/ui.md)).
- **Mods can draw screens over the game (SDK 17).** `add_screen` adds a screen with its own key, such as a map, and
  `screen_show` opens and closes it. A modal screen takes the mouse and keys from the game while it is open. The mouse
  shows as the game's own pointer, except where the screen draws its own cursor (`hide_pointer`, #399). Screens draw
  shapes, text in the game's fonts, pictures and a blurred copy of the game's frame, on Direct3D 11 and 12, in SDR
  and HDR ([screens over the game](docs/modding/overlay.md)).
- **Mods can listen to and send the game's own network messages (SDK 17).** Every RPC of the game has an id, a struct
  of its arguments, a reader and a sender in `hellforge_rpcs.h` (592 in this build). `rpc_listen` runs a mod's code as
  this machine receives one, before the game's, and may stop it. `rpc_send` sends one after checking it against the
  game's declaration, so a wrong one is refused instead of crashing the game ([networking](docs/modding/networking.md),
  [the RPC reference](docs/rpcs.md); #341).
- **Mods can build weapons from their own models.** A data spec's `model` turns a glTF 2.0 file (a `.glb` from Blender)
  into a unit of the mod's own. Every node becomes a joint, every mesh draws rigid on its node, and node names give LODs
  and shadow casters ([models](docs/modding/models.md)). The `model-carbine` example builds a whole weapon this way.
- **Mods can bring their own textures.** A data spec's `texture` builds a texture from PNG files in the mod folder,
  in RGBA8 or BC1, BC3, BC4 or BC5, with its mips and as an array of layers. A material copy's `textures` puts it in a
  slot by name ([textures](docs/modding/textures.md)).
- **Mods can animate their weapons.** A data spec's `animations` names a JSON file with the joints that move, their clips
  and the state machine that plays them on the game's events. HellForge builds the unit copy's own bones, clips and
  state machine from it ([animations](docs/modding/animations.md)). `HellForge.Cli unit-joints` lists a unit's joints,
  and the `animated-liberator` example kicks its bolt back on each shot and drops its magazine on a reload.
- **Sound banks of a mod's own.** A data spec's `sounds` builds a Wwise bank from WAV files, one event each, routed like
  a game bank's mixer. `hf_wwise_id` gives an event's id for the records that play it ([sounds](docs/modding/data.md#sounds)).
- **Mods can have packages of their own.** A data spec patch with `package` becomes a whole archive under the package's
  id. It loads when the game starts, or with `"load": "request"` only through `load_package` (SDK 17), which now takes
  a mod's own packages ([packages of your own](docs/modding/data.md#packages-of-your-own)).
- **A weapon's handling records have named fields.** Equipment, Wieldable, Attachable and WeaponCustomization, all of
  WeaponReload and Unit's `unit` can be set by name, so a weapon can name only assets of its own
  ([a weapon of your own](docs/modding/content.md#a-weapon-of-your-own)).
- **New vehicles as copies of vanilla ones.** The `vehicle-variants` example adds the EXO-45H Heavy Patriot (a quicker
  turn and a 2000-round machine gun) and the M-102R Rally FRV (quicker steering), each called in by a Pelican drop
  stratagem of its own. A ground vehicle ignores `model_from`, since its seats, wheels, tracks and damage zones name
  its own model's parts (#327).
- **A data spec can fix a game shader.** The new `edit` entry changes bytes in one of the game's shader stages; HellForge
  signs the stage again and refuses the edit on a game build whose shader differs
  ([data specs](docs/modding/data.md#edit), #350). It also changes bytes outside the stages, such as which texture a
  stage reads, each only where the game's own bytes are as the spec expects. An edit can pin the whole GPU part by
  size or SHA-256 (#400).
- **516 more game functions and 93 more game globals by name.** `hf_fn_` and `hf_global_` now reach 526 functions and
  108 globals, in game.dll and helldivers2.exe. Each function's first bytes are checked against the game, and its
  arguments come from the code that calls it ([hooking by name](docs/modding/hooks.md#hooking-by-name)). They cover:
  - damage, health and status effects, and weapons with their heat, charge and reloads
  - eagles, jump packs, vehicles, the director's patrols and reinforcements, and the level generator
  - an entity's life on this machine: its components' spawn passes and the entity being switched on and off
  - in the engine: spawning and moving units, animation variables, debug lines, materials, cameras, level volumes and
    network sessions (#335)
- **25 more engine functions for units, each checked in the game.** `hf_fn_` reaches a unit's local and world pose,
  position, rotation and scale, its meshes, nodes by name and scene graph parents. It also counts a unit's lights,
  cameras, terrains and LOD objects, and tells whether it is alive, its animation setup, level, id and resource name. Each
  one's arguments and return value were checked in a mission. Two have a condition, written in their description: the
  animation modes need an animation blender, and `UnitNode` needs a name `UnitHasNode` found (#375).
- **Mod sync from your own game.** A host's mods' game patch files are written from the joiner's own game wherever it
  has the same bytes, and only the rest downloads. The host lists each archive part with its SHA-256 (`mods.parts`),
  and every file is still checked against the host's. **Index my game** on the Mods page finds renamed game files too.
  A recipe mod whose sources the joiner's game lacks (after a game update) takes just those ranges from the host's
  rebuilt files ([mod sync from your own game](docs/multiplayer-mod-sync.md#mod-sync-from-your-own-game)).
- **The asset kit: share mods without Arrowhead's files.** `assets-check` shows which bytes of a mod's game patch files
  are the game's and from which build. `assets-strip`, and `package-mod` by itself, ship the author's own bytes plus a
  recipe. Each player's HellForge rebuilds the files from that recipe, out of their own game, checked by SHA-256. The
  Mods page and every session rebuild such mods before they load; friends and mod sync compare and send the recipe,
  never the game's bytes ([the asset kit](docs/modding/assets.md)).
- **The asset kit: cut content from older builds.** `--history yes` on `assets-check`, `assets-strip` and `package-mod`
  checks what a mod still ships against every build since release. It reads Steam's depot manifests with the author's
  own sign-in, and fingerprints just the resources it proves. A player whose recipe needs such a build gets **GET THEM
  FROM STEAM** on the Mods page (or `assets-rebuild --steam yes`), which fetches only the chunks those pieces sit in.
- **Prepare for sharing.** The Mods page's ⋮ menu item (formerly Zip to share) takes Arrowhead's bytes out of a mod's
  game patch files before it zips it, as `package-mod` does. A card says what is out, with the zip, the asset report
  and **CHECK OLDER BUILDS** for bytes that matched no build on the PC.
- **The asset kit's Steam sign-in is kept.** GET THEM FROM STEAM, CHECK OLDER BUILDS, `--history yes` and
  `assets-rebuild --steam yes` ask for the Steam app's QR code once. The sign-in is then kept for your user only and
  renewed, and the asset migrator's saved sign-in is used too. **Sign out of Steam**, or `steam-signout`, forgets it.
  Setup's download still keeps nothing ([signing in to Steam](docs/modding/assets.md#signing-in-to-steam)).
- **Data specs: resources from past builds.** `"source": {"build": "2024-03-01"}` (a day, or a data manifest) on a
  `copy` or `include` takes the resource from that build. Each player fetches just those resources from Steam once, with
  the same prompt, and the mod ships only its spec ([data specs](docs/modding/data.md#source-a-past-build)).
- **The Linux installer as a zip with no archive inside.** Sites that refuse an archive inside an archive, such as Nexus
  Mods, can offer it. Extract it once and run `HellForge.Launcher`; it installs the same files as the `.tar.gz`
  ([Linux](docs/linux.md#graphical-installer), #381).
- **Languages in Settings.** A Languages card lists the language packs pinned for the build and adds one to the game
  copy. Steam downloads it from the console command the card shows, or on Windows HellForge does after a sign-in in
  the Steam app. Remove takes a pack out again ([troubleshooting](docs/troubleshooting.md#playing-in-a-language-other-than-english),
  #491).
- **Seven more languages.** German, French, Italian, both Spanish packs, Portuguese (Brazil) and Chinese voices can
  be added to the game copy, as Japanese could. The check before a session looks at the voice only: every text
  language plays without a pack (#491).
- **The launcher says when a newer HellForge is out.** On start it checks HellForge's GitHub releases; when one is
  newer, the sidebar shows "HellForge X is out" above the version, and pressing it opens the release page. Nothing is
  downloaded: you still install the new version by hand. Settings, UPDATES has a switch to turn the check off
  ([roadmap](docs/roadmap.md#launcher-updates), #387).
- **Downpatch files, for the day Steam's download stops working.** Settings, Installation has Make a downpatch file:
  it turns the HELLDIVERS 2 build your Steam has into the build HellForge runs, as one file you send a friend yourself.
  Setup's card has a fourth way, Use a downpatch file, which installs from it with no download. It works only on the
  Steam build it was made from, and every file is checked against Steam's hashes. HellForge doesn't host these; you
  make one and share it yourself. The CLI has `downpatch-create` and `downpatch-apply`
  ([downpatch files](docs/local-downpatch.md), #521).
- **Your installation keeps its own installer.** Setup copies itself into the installation's `installer` folder on
  every install and update, replacing the older copy, with its SHA-256 beside it; the Linux installer keeps its
  package. Settings, Installation has Copy the installer, which puts it on a USB stick or shared folder and checks the
  copy against that hash. With a downpatch file beside it, a friend or a laptop needs nothing from the releases page.
  Installations from before keep one after their next update. The CLI has `installer` and `installer-copy`
  ([installing on another PC](docs/offline-kit.md), #530).
- **Go back to the version before an update.** An update on Windows keeps the version it replaces (the last two;
  Settings sets 1 to 5), each with its HellForge data: profiles, account-sync snapshots, catalogue, launcher settings.
  Pick one from the version in the launcher's corner to play with it. Your mods and the game
  copy stay, and each version has its own mod list: a mod added under another version is off until you turn it on.
  From a version without the list (0.4), the newest Setup offers Switch to buttons
  ([going back](docs/README.md#going-back-to-an-earlier-version), #531).
- **Switching versions is one click, and each version has its own mod list.** Picking a version in the launcher's
  corner switches at once, with no confirmation: nothing is lost. After an update the new version's mod list starts
  empty, and its Mods page offers Import all mods from `<version>`: on and off, order and trust choices. Profiles,
  settings, syncs and the catalogue still carry over. `versions-keep` takes `--fresh-mods no`
  ([going back](docs/README.md#going-back-to-an-earlier-version), #532).
- **One launcher plays every kept version, without a restart.** Pick a version in the launcher's corner and the open
  launcher plays with it: that version's programs and data are swapped in within about a second. PLAY starts its own
  session runner with the command line it takes ([going back](docs/README.md#going-back-to-an-earlier-version)).
  - It plays 0.4.0-beta and 0.3.0-beta. Their sessions have no HellForge war, so a saved one plays the frozen war.
    Inventory sync, account import, Check and repair and making a downpatch file wait for the installed version.
  - The Mods page names the mods the version played with can't load.
  - An update or Setup's Switch to first plays with the installed version again. Where an earlier test build switched
    the whole app, it puts the newest launcher back.
  - Setup's switch leaves its outcome for the launcher, so the note under the dropdown no longer names the previous
    switch. A refusal names programs as a player knows them ("another HellForge window"), and the import note names
    the commit (#534).
- **The version in the launcher's corner is a dropdown** once an update has kept a version: the running one, then the
  kept ones with their commit and date. Picking one switches; while the game runs it is greyed and says why (#533).

### Changed

- **Big enemy counts run faster.** With 950 to 1,100 enemies alive, a mission ran at 34.5 fps instead of 27.0, and the
  slowest frames improved as much. Below about 400 enemies nothing visible changes
  ([performance fixes](docs/performance-enemies.md#motion-grid)).
  - The grids that moving enemies use to steer around each other were full past 256 enemies; they now hold 1,152.
  - The AI's raycast and navmesh queries are shared out in small chunks, and the game thread helps instead of waiting.
  - The navmesh edge queries are waited for only where they are read.
  - Enemies over 100 m from every Helldiver steer every third frame.
- **Corpses at rest leave the physics world.** Up to 32 corpses on each machine kept their ragdoll bodies in the
  physics step until newer deaths pushed them out. Once they settle, they are frozen as the game freezes a sinking
  corpse, so they no longer react to hits ([performance fixes](docs/performance.md#corpse-freeze)).
- **Direct3D 12 gives back the render jobs' table copies.** Each job copies the renderer's whole resource-version
  table, and the game kept every copy in a pool of hundreds. A copy now goes when its job is recorded; on a 16 km
  city map that was up to 930 MB at a peak ([performance fixes](docs/performance.md#render-job-copies)).
- **HellForge reads game memory without a system call.** Its own readers and every mod's `read` copy up to 256 bytes
  in place, which cut the living world's tick on a 16 km map from 1.8 to 0.5 ms. `HELLFORGE_PERF_OFF` turns any
  performance fix off ([performance fixes](docs/performance.md)).
- **Forests cost the renderer less near the world origin.** Forest cells with no trees stay out of every view. On a
  16 km map that removed the render thread's waits over 3 ms; on a normal-size map the gain is about 0.04 ms a frame
  ([performance fixes](docs/performance.md#speedtree-empty-cells)).
- **Destructible lookups no longer walk a long run of the game's map.** Its destruction-record map spreads its keys,
  which cut a miss on a 16 km map from 2,316 probes to 11 ([performance fixes](docs/performance.md#record-hash)).
- **The game thread waits less for enemies' path searches.** The AI's path threads get 0.5 ms a step instead of 2 ms,
  and 2 ms again while requests wait over 500 ms. A 16 km fight's wait fell from about 1.2 to 0.3 ms a frame
  ([performance fixes](docs/performance.md#ai-path-budget)).
- **The Direct3D 12 renderer stops copying empty table space every frame.** A level load left its resource-version
  tables far too large, and every recording job copied them whole. They are now rehashed short: 79 to 116 fps on a
  16 km map ([performance fixes](docs/performance.md#render-version-rehash)).
- **Enemies near vehicles cost less to move.** Each vehicle's box is computed once per motion and steering pass and
  copied for the other enemies, which cut the motion pass on a 16 km map from 6.8 to 0.6 ms
  ([performance fixes](docs/performance.md#vehicle-box)).
- **The game gives back memory it freed during a load.** When a load ends on the ship or a mission, HellForge empties
  the game's allocator caches once more; the game itself does so only as a load starts
  ([performance fixes](docs/performance.md#heap-trim)).
- **A generating level fills less scatter it never draws.** The water and fog cameras are left out of the engine's
  scatter update. On a 16 km map that saved 4,205 MB; a normal-size map should save tens of MB
  ([performance fixes](docs/performance-loading.md#scatter-cameras)).
- **Missions with the Hive Lord generate faster.** Its movement graph links its points through a grid instead of trying
  every pair, with the same result. A 4 km map's pass fell from 1,447 to 24 ms
  ([performance fixes](docs/performance-loading.md#knn-grid)).
- **Map generation sorts its location candidates in half the time.** The game's own sort runs with its comparison
  inlined, so the map comes out byte for byte the same. The gain is small on a normal-size map
  ([performance fixes](docs/performance-loading.md#spread-sort)).
- **Trees keep their view cut after one is destroyed.** The game stopped cutting each view's walk to the cells with
  trees for the rest of the level. On a 16 km map, that walk falls from up to 325,000 cells to about 20,000
  ([performance fixes](docs/performance.md#tree-cell-limits)).
- **Missions load their props sooner.** A mission's stamp packages are requested during its stamp planning, before
  the load step that waits for them. On a 16 km map that wait was about 13 s
  ([performance fixes](docs/performance-loading.md#early-stamp-packages)).
- **Mission generation tests stamps only against their neighbours.** Stamp placement finds the records near each
  candidate on a grid. On a 16 km map a test visits 8.2 records instead of 136.7; a normal-size map is not measured
  ([performance fixes](docs/performance-loading.md#overlap-grid)).
- **Memory that other threads freed goes back into use when a load ends.** Full allocator spans held by one live block
  return to their thread's heap. On a 16 km map one pass gave back 355 MB
  ([performance fixes](docs/performance.md#span-rescue)).
- **The armory holds 256 cards of each type,** vanilla weapons counted. That leaves room for 199 new primaries, 229
  secondaries and 81 throwables, and about 100 copies each of lasers, shotguns, plasma and melee weapons. A weapon past
  that is refused by name in the mod's log, so a vanilla weapon never falls off the list (#297).
- **Every mod weapon has its own level, XP and attachments,** starting at the lowest level, instead of copying its
  base's. Attachments can be bought on a mod weapon's page, and the Weapon levels card lists mod weapons. A removed mod
  leaves your vanilla progress as it was, and adding it back brings its progress back (#297).
- **No fixed limit on mods' entities and weapons.** Mods together could register 64 entity blocks and 512 entities and
  weapons. HellForge now takes as many as the game's own tables hold (its entity map has room for about 2,187 more),
  at boot and in live changes. A strat pack and a compendium together no longer run out (#307).
- **New profiles start live-like.** The new `live-like` template is a starter profile until you run Sync Inventory. The
  sync then brings in everything it can from your live account: level, unlocks, ship modules, medals and samples, the
  ship's name and the tutorial progress. The premium warbonds you own open without a purchase in Forge Credits. It is
  the first profile of a new installation and the launcher's first choice. Existing profiles keep their template, and
  `starter` stays for earning everything again (#282, #262).
- **Sync Inventory only listens.** It keeps what the normal game itself receives after logging in (your progression and
  inventory) and no longer asks Arrowhead's API for them a second time, so a sync adds no requests of its own.
- **The game's catalogues come from your own sync.** HellForge no longer ships the item catalogue, item and progression
  packages, level table or warbond list. Sync Inventory copies them from what the normal game receives when it logs in,
  cut to what the supported build knows. A new installation plays before its first sync, with 0.4's catalogue built
  in. The warbond pages and the requisition store, which the normal game doesn't read at login, still ship (#296).
- **Which items are paid comes from a list compiled into HellForge.** An edited catalogue or profile no longer makes a
  premium warbond, Superstore or Steam DLC item free. The local backend serves the catalogue's paid entries from the
  list, in its order, as the game reads ownership from them. It checks every reply that gives an item last: the
  inventory, purchases (mod warbonds' too), warbond pages, mastery and mission rewards (#386).
- **A premium weapon's mastery levels and attachments need the weapon.** They were sold and earned without it (#386).
- **A synced snapshot is signed by your PC on Windows.** Only administrator code holds the signing key, in Windows'
  key storage (the TPM where there is one). The capture signs only what Arrowhead's API sent. Sync once after updating
  to keep premium content; the seal then holds until your next sync replaces it. A HellForge you build yourself signs
  the same way. Linux keeps 0.4's seal, bound to the machine id: the backend runs under Wine there, and Wine cannot
  check the signer's key ([the snapshot seal](docs/linux-account-sync.md#the-snapshot-seal)) (#404, #446, #500, #542).
- **Mods' registered items can no longer name paid items.** An entry whose id, or a child's id, is the game's or a paid
  item's is refused, and the backend's log names the mod. Copies of premium patterns and attachments are locked like
  weapons, and a copy of another mod's weapon follows its original, up to 8 copies deep (#386).
- **Mods added while you play own new items again, and copies only with their original.** Live changes owned nothing
  after the game's catalogue had moved. A copy of premium content the player lacks now stays locked there too (#386).
- **A difficulty's mission stratagem can't be a paid one.** Every player got it in every mission, owned or not. The
  mod loader now grants none and logs why. How a joiner's game handles a changed host's mission group is not
  traced (#386).
- **A backend swapped on its own is refused.** A session carries its backend's digest and does not start another
  backend. These checks run on the player's PC; a changed session gets past them (#386).
- **Mods load as you download them.** A zip may hold the mod in folders, beside a readme, or in a zip inside it, as
  mod sites ship them. A folder unpacked into the mods folder works the same way, and a folder of several mods loads
  each one. A zip with several mods is refused, and Mod notices names them: one zip is one mod, as friends compare it
  ([using mods](docs/mods.md#where-the-mod-may-sit), #451).
- **Mods take far less disk space.** PLAY no longer puts a second copy of every mod's patches into the game's data
  folder. On Windows they are links to the mod's own files; on Linux the files HellForge keeps itself are linked and
  mod folders still copied ([disk space](docs/mods.md#disk-space)). While the game runs on Windows, a mod's patch files
  cannot be saved over, as game files cannot. A staged patch written over in the game's data folder is found at the
  next session start (#306).
- **Zipped cosmetic packs are kept as folders.** A zip next to its unpacked copy held the pack twice. Add mods puts a
  zipped pack in as a folder, and one already in the mods folder becomes one, with its options and place kept. A
  `.rar`, `.7z` or zipped pack dropped into the mods folder whose files the installed mod already has is removed as a
  second copy (#306).
- **A mod download from a host no longer stops at 10 minutes.** The grant now stays on while the download goes on
  (2 minutes past each request, at most 6 hours), so a large mod over a slow link finishes; one left idle still ends.
  The host keeps the player expected back while they download, so the rejoin after a long download is still let in
  ([mod sync](docs/multiplayer-mod-sync.md#mod-sync-speed)).
- **Public lobbies of a mod's larger squad are listed.** The lobby directory took a squad as 4 players and refused
  listings of more than 8 places, so a public lobby of a mod with eight players never showed. A lobby's squad is now
  its places less the game's 4 spare ones. HellForge versions before this one still leave such lobbies out (#351).
- **The Steam bridge makes lobbies of up to eight.** `CreateLobby` took four members at most. A code mod that raises
  the game's player limit now gets the lobby the game asks for (#347).
- **No idle kick.** Alone on the ship, 15 minutes without touching the controls no longer sends you back to the title
  screen, and the countdown warning before it is gone (#304).
- **A new HellForge logo.** The launcher, its window and desktop icon, the installer and the in-game editor show the
  crown in its frame (#299).
- **Vehicle damage zones have their names.** The editor's vehicle pages showed most zones as "Zone 0", "Zone 1" and
  so on. Every zone on all 11 vehicles now has the game's own name. The Bastion has its hull front, ammo boxes and side
  and track panels; the FRVs have their doors, hatches, lights and tyres. The exosuits' cockpit fronts and the GATER
  rig's wheels are named too. Stats files keep their keys (`zone_3.armor`) (#329).
- **Explosions have readable names.** 310 of the game's 422 explosion types now have a plain name, such as "Hulk and
  turret death blast" or "Rocket Devastator backpack explosion". Many showed a code name, a wrong owner or a number
  before. The names show in the editor's pickers and pages, stats files and the SDK's comments. Each comes from what
  fires that explosion. Old labels still work in stats files, and the SDK's constants keep their names (#524).
- **Hellpod / Call-in opens every stratagem's page in the editor.** Support weapons had it last, under all of the
  weapon's own sections; now it comes first, as on every other stratagem (#473).
- **A sandboxed game that crashes as it starts names the program known to cause it.** Nahimic's audio overlay, which
  comes with MSI, Dell, Lenovo and ASUS audio drivers, crashes a sandboxed game at start, and the launcher only said
  "Press PLAY to try again". It now names Nahimic and says how to turn it off, or to turn the sandbox off. Another crash
  at start suggests one start with the sandbox off, to test whether a program on the PC breaks in the sandbox (#369,
  #383).
- **The game offers only the voices in the game copy.** Steam answered the game for the player's own install, so a voice
  whose pack the copy lacked was offered and crashed the game. HellForge now answers from the copy
  ([Steam Cloud](docs/steam-cloud.md#the-stand-in), #493).

### Fixed

- **Room for about 1,000 enemies.** A world now holds 4,096 entities instead of 2,048. The AI avoidance holds
  2,048 enemies instead of 512, and the ragdolls 2,048. Past about 540 and 650 live enemies, the game used to crash.
  A host with this change refuses an older HellForge's join, as that game would crash with so many entities
  ([performance fixes](docs/performance.md#entity-table)).
- **No more crash at about 400 enemies alive.** The AI's navmesh edge queries ran out of their 256 places and
  overwrote the HUD, which crashed the game at `game.dll+0x1449D76`. They now have room for 4,096 moving enemies, and
  the game ran past 550 alive ([performance fixes](docs/performance.md#edge-batch)).
- **Level 11 no longer hangs in the drop when a mod is slow to start.** Level 11 enlarged the game's map buffers only
  after every mod had set itself up, so a slow mod could let the game make them first. A level-11 map then ran over
  them, the hellpod never landed, and players in one lobby could get different maps. HellForge now enlarges them before
  any mod's set-up. If the game still made them first, level 11 is off for that start and the log says why (#422, #469, #470).
- **Level 11's Launch ICBM shows the whole launch code.** A mixed mission's SSSD hard drives (from uplinks, collected
  data or SE equipment) counted as parts of the code, so after retrieving the codes it often showed one digit and
  question marks. The code now counts only the Launch Codes
  ([Difficulty 11](docs/internals-difficulty.md#second-primary), #480).
- **A crash in missions with edited spawn weights (`game.dll+0x9530F5`).** A roster weight of 0 that left an enemy
  with no weight at a level, such as Scavengers at difficulty 10, made bug holes spawn a null enemy. Such an edit is now
  refused, also when only planets with a given tag lose it. For writes that bypass the check, the spawn and bug-hole
  queues skip a null enemy, and the game's other unchecked picks take a row of weight 0
  ([live editing](docs/internals-live.md#spawning)).
- **Direct3D 11 crashes in the Armory and at mission start.** Browsing armour crashed the game at
  `helldivers2.exe+0x732040`, and a slow PC could crash at `+0x626296` as a mission loaded. A freed texture is now bound
  empty instead of read, and a full job pool is waited out while jobs finish
  ([crash guards](docs/crash-guards.md)).
- **Quitting after a mission no longer crashes at `helldivers2.exe+0x626296`.** As the game quits, its job workers can
  stop while the job pool is full, and the game crashed as it tried to queue one more job. When the game was told to
  quit, HellForge now ends it there with exit code 0, so the session ends as a normal quit ([crash
  guards](docs/crash-guards.md), #332, #458).
- **A language the game copy lacks no longer crashes every start.** Switching the game's voice or text language to one
  whose language pack is not in the copy, such as Japanese, crashed the game, and every start after it. Before each
  session HellForge now sets such a language back to English and says how to add its pack (#343).
- **No more crash at start with Engine log on and a PC name outside A-Z.** The game puts the PC's name in its own
  log's file name and misreads letters such as Japanese or Chinese ones, then crashed at `helldivers2.exe+0x5ce339`
  before it connected. On such a PC the session now starts the game without its log and says why. Should the crash
  come another way, the launcher and the crash report name the setting and say to turn it off (#423, #424, #263).
- **A copy with records of its own no longer crashes the game when it spawns.** The game reads past a record into the
  next one, and HellForge's copy of a component table ended right after the newest record. Calling in a vehicle copy
  whose Health record was the last one crashed at its beacon (#327).
- **Mod stratagems no longer read past the loadout's level choices.** Six places in the game read a per-type choice
  that has only 150 entries for every stratagem, mod ones included, and two more could write there; they now see no
  choice for a mod stratagem. When the game loaded its stratagem settings again, the count of stratagems went back to
  the vanilla 149 while mod stratagems stayed, and it now stays at the full list (#342).
- **40,960 catalogue items again.** The larger entity table made the game state's arrays stay in place, so the game
  kept 4,096 catalogue items and the backend refused mod paints past them. Both now grow the same block together (#497).
- **Explosions no longer knock you down through cover.** Behind a rock or a wall, a blast's damage already stopped,
  but its knockback still threw the Helldiver: the game checks the line of sight only for the damage. The knockback
  now waits for the same check and comes only when the damage does. Close blasts the game does not check keep
  knocking you down, as before ([why](docs/gameplay-fixes.md#explosion-knockback-and-cover)).
- **Mod support weapons from a broken hellpod can be picked up.** When a pod broke with a mod's launcher still on its
  rack (the Stratagem Compendium's Expendables, Beelzebub's Strat Pack and other packs' pods), the launcher fell
  without a pickup and could never be taken. The game picks a dropped item's pickup by its armory list, and these
  launchers were in none. They are now in their base weapon's list, so they drop as it does.
- **A Pelican drop loads its cargo's package.** A stratagem without a package of its own took the payload's last
  entity's first, so a vehicle drop loaded the Pelican's package instead of the vehicle's (#327).
- **Silent explosions on copied rounds.** A round that explodes, copied from a weapon not in the loadout, blew up without
  a sound, because the sound comes with that weapon's package. HellForge now loads the package (#298).
- **The Eagle 110mm Rocket Pods' attack duration goes above 1.6 seconds.** The editor capped it there, under the pods'
  own 2 seconds. The pods fire one rocket per target they find, spread over this time, so more time adds no rockets.
- **A field's default always fits its range in the editor.** The SH-51 Directional Shield's shield radius took 0.1 to
  100, so its default 0 could not be typed back after an edit. 0 is the barrier's own shape; a radius above 0 makes
  it a sphere of that radius, and 0.1 left the shield with no hitbox. Every field's range now includes its default,
  the radius takes 0, and its note says what a radius does (#529).
- **Spore Burst Strain planets show it on the war table.** "All planets open" dealt the Spore Burst Strain like the other
  subfactions, but without its war-table flag, so no planet showed it and only the others seemed to be there. Its flag
  (effect 1386) is served and dealt with it now.
- **Ship navigation after a larger map.** The ship's obstacles were filed while the navigation grid still had a
  larger map's 256 m tiles, so the ship's navmesh could miss them or cut them in the wrong place. A grid change now
  files every obstacle again under the new grid (#378).
- **Windows: a session cut short no longer sends you back to first-time setup.** After a restart, a crash or a game
  that would not close, HellForge's stand-ins for three game DLLs stayed in `gamein`. The launcher took that copy for
  an unfinished setup, which then downloaded the build from Steam again. The originals now go back when the launcher
  opens, as on Linux. A copy still not complete opens Check and repair with the file named, and a copy that verifies
  needs nothing from Steam (#374).
- **Windows, sandbox on: alt-tab no longer shows "OpenMem failed. Err=5".** The box came from a tablet driver's
  `Wintab32.dll`, which the game loads and which, in the sandbox, is refused its own shared memory. A sandboxed game is
  now kept from the tablet driver, as on a PC without one: the game has no use for it, and a pen still moves the mouse (#376).
- **A sandboxed game with DLSS on closes at the first ALT-F4.** NVIDIA's telemetry DLL `NvTelemetryAPI64.dll`
  cannot connect inside a low-integrity session and kept retrying during play, so ALT-F4 hung the game. HellForge
  now keeps that DLL out of the sandboxed game: the game exits cleanly and saves its shaders, and DLSS still works
  (#477, #478).
- **Playing with no internet connection on Windows.** With Wi-Fi off or the cable out, Play stopped at the network
  block with "not stopping the game's connections to the internet (error 10065)", asked for administrator consent and
  failed again. It still did on a PC that keeps a network route while offline. Offline, the block is now proved by
  the PC having no route out, or by its refusing a UDP datagram to the internet. While the game runs it is checked
  again every 10 seconds, and HellForge stops the game if it does not hold (#300, #317).
- **Windows: HellForge started from Steam as a non-Steam game finds Steam.** Steam gives such a shortcut an app id of
  its own, and the Steam check and the game inherited it, so they asked Steam about the shortcut instead of
  HELLDIVERS 2. The launcher and the CLI now drop the shortcut's ids as they start (#434, #455).
- **Setup says which link in the game's Steam folder stops it.** A mod manager that links mods into HELLDIVERS 2's
  folder in Steam stopped setup at "Linked/reparse paths are not supported". Setup now names the file and says to
  remove those mods or verify the game's files in Steam (#373).
- **Setup finds the Steam app's download in any Steam library.** With HELLDIVERS 2 in another library than Steam
  itself (`E:\SteamLibrary` with Steam on C:), Steam can put the download in that library's `steamapps/content`, and
  setup only watched Steam's own folder. It now looks in every library, names the game's library on the card, and checks
  the free space on the drive Steam really downloads to ([Steam download](docs/steam-download.md), #476).
- **The launcher says why a session stopped before it started.** "The session runner exited before starting" now shows
  the runner's own reason, which was only in `logs/session-runner.log`. PLAY in an installation that was never synced
  says to run Sync Inventory first, before a session is started ([troubleshooting](docs/troubleshooting.md)) (#360).
- **Save logs to Desktop works after a start that failed.** With no session yet it said "No session logs yet", though
  the reason was in `logs/session-runner.log`. The zip now has a `start` folder with that log and the Linux wrapper's
  logs, with or without a session ([session logs](docs/troubleshooting.md)) (#361).
- **The Mods page no longer freezes the launcher when it opens.** With many mods, each click on 03 MODS froze the
  window for about half a second while the page read the mods folder and drew every row again. It now reads in the
  background, shows the page as it was at once, and redraws only what changed, a few rows at a time.
- **A kept Steam sign-in works more than once.** The Mods page keeps the Steam app sign-in so the next fetch needs no
  phone. Logging on with it told Steam not to remember it, so Steam revoked it and every fetch asked for the QR code (#492).
- **No more `.partial` files piling up in `mods/.unpacked`.** When another program held a zipped mods' cache file
  while the mods were listed, each listing left a `.zip-hashes.json.<id>.partial` behind: a launcher listing them every
  5 seconds left 11,405. Such a write now removes its partial, and the next start removes ones left before (#331).
- **Code mods stuck on "did not compile" after the mod tools were damaged.** An antivirus that removed files from
  HellForge's Zig made every source mod fail in Zig's own libraries ("sub-compilation of libzigc failed"). That failure
  was kept as the mod's, so restoring Zig or running Check and repair changed nothing. HellForge now notices a damaged
  Zig, unpacks it again from its download and builds the mod. Only a mod's own errors are kept, and Build now always
  compiles again (#301).
- **Profiles from an older launcher with capitals in their folder name show again.** Such a folder (`profiles\Avaleine`)
  was hidden from the list, and on Windows it blocked making a profile of that name. It is now renamed to its lowercase
  name, and the selected profile follows it (#260, #323).
- **Syncing a profile again keeps its Forge Credits.** A sync from the live account that kept everything else set the
  profile's Forge Credits to 0. The account's Super Credits are still never taken (#380).
- **Items the live game gave you alone are yours in HellForge too.** An item of a premium warbond held without the
  warbond itself, such as the Killzone weapons some players got for free, was locked with the rest of its warbond.
  Once synced it is served on every profile; only that item, never the rest of the warbond
  ([premium content](docs/troubleshooting.md#premium-content-is-locked), #368, #461).
- **A synced starter profile says why its warbonds are locked.** Some profiles buy the premium warbonds you own with
  Forge Credits: starter, and the first profile of older installations. There the card beside PLAY said "Profile
  synced" while those warbonds stayed locked, and players took it for a sync that failed. It now says they open once
  bought with Forge Credits, and that a new live-like profile has them open at once (#262, #282, #467).
- **A sync that reads nothing says why.** It said "pass the title screen" after ten minutes for every stall. The
  launcher reads the capture's log while the game runs and says within seconds where the login stopped. The game
  never reached the sync (a VPN or DNS tool), or the sync could not reach the servers (a firewall, a proxy). Or
  something showed its own certificate (an antivirus's HTTPS scanning), the game refused the sync's certificate, or the
  servers refused the login ([troubleshooting](docs/troubleshooting.md)). The Linux launcher's port check no longer
  shows in the log as a failed TLS handshake (#464).
- **Sync Inventory says at once when Windows ignores its hosts line.** A VPN, DNS changer or ad blocker that answers
  name lookups itself sent the game straight to its servers. The sync saw nothing for ten minutes, and the launcher
  asked to pass the title screen. The capture now checks that the API's name leads to it before the game
  opens; when it does not, it stops and says what to turn off ([troubleshooting](docs/troubleshooting.md), #463).
- **Sync Inventory with a Windows system proxy on.** With a proxy set in Windows' Internet Settings (a proxy app on
  `127.0.0.1:7897`, say), the game never got past its first request: the capture sent the proxy's CONNECT to
  Arrowhead's API, which answered 400. The capture now always goes straight to the API (#346, #453).
- **A capture that crashes as it starts says why.** It wrote nothing when it crashed before it was listening; its
  `proxy.log` now has the error (#436, #453).
- **Forge Credits no longer show in Super Credits' colours on some starts.** The mod loader could start before the game
  had finished unpacking itself, and its start-up passes then found the game's code still packed. The credits kept the
  Super Credits cyan, and the larger item catalogue for big weapon packs could be refused for the session. HellForge now
  waits until the game is unpacked to the top, and holds the game's set-up until the catalogue has moved (#377, #382).
- **Decal shaders stay on screen far away.** A mod's `decal` shader vanished once the player was about 90 m from it,
  however large its box was: the game judges draw distance by the box's unscaled 1 m size. The decal host's unit now
  counts as 128 m across, so a decal shows as far as the player can see it ([shaders](docs/modding/shaders.md)).
- **A mod's own weapon mesh in the right place on every LOD and its shadow.** A data spec's `mesh` put the shadow 20 cm
  off the gun on an Adjudicator copy (4.5 cm on a Liberator), and hung a Liberator copy's LOD2 on its fire selector. Each
  render and shadow mesh now holds the geometry where the first render mesh does, on the weapon's main bone. With the new
  `"unitSpace": true` the OBJ keeps its own coordinates, the frame the weapon's attachment points are in
  ([data specs](docs/modding/data.md)).
- **SteamOS: Sync Inventory no longer stops at "Wine could not confirm the capture CA".** With Proton Experimental,
  Wine's `reg export` failed after the certificate was in place, and the sync stopped before the game opened. The
  prefix's `system.reg`, which the game loads, is now the proof; a failed export is logged
  ([the certificate check](docs/linux-account-sync.md), #465).
- **Linux: premium content unlocks again.** Test builds since the snapshot signer unlocked none on Linux and the Steam
  Deck: every session said "The snapshot signer's public key cannot be read (Unknown error (0x80090029))". The
  backend runs under Wine, whose crypto cannot import that key. Linux snapshots now use 0.4's seal again, bound to the
  machine id ([the snapshot seal](docs/linux-account-sync.md#the-snapshot-seal), #500, #542).
  - It needs no systemd service, SELinux labels or key in `/var/lib/hellforge`.
  - A snapshot a test build signed says "Sync once more": sync once. That sync installs the updated helper, which
    removes what the signer left.
  - A seal check that fails on the PC's side says so instead of asking for another sync.
  - A Linux session's log names the Proton Sync Inventory uses beside its own.
- **Steam Deck: Sync Inventory with steamapps on the microSD card.** A `steamapps` folder linked to the card's library
  crashed the launcher with "Linked/reparse paths are not supported". HellForge now follows that link and still
  refuses a link at the game folder or inside it. A Steam library HellForge cannot read stops the sync with a message
  ([HellForge on Linux](docs/linux.md)).
- **Sync Inventory on SteamOS no longer stops at "sudo: a password is required".** SteamOS's own sudoers files were read
  after HellForge's rule and asked for a password. The rule is now `/etc/sudoers.d/zz-hellforge-capture`, read last. A
  sync checks sudo first and offers the helper install again, which moves an earlier rule ([the root-owned
  helper](docs/linux-account-sync.md#the-root-owned-helper)) (#356).
- **Sync Inventory's helper installs on SteamOS.** The install stopped at "Read-only file system", because `/usr/local`
  is on SteamOS's read-only image. The helper now goes to `/opt/hellforge` there, and to the next folder that only root
  can change wherever `/usr/local` cannot be used. On SteamOS the installer also lists its sudoers rule for system
  updates to keep ([the sync helper on SteamOS](docs/linux-steamos.md#the-sync-helper-on-steamos)) (#357).
- **Linux: a prefix inside Steam's `steamapps` no longer leaves a launcher that crashes at start.** The installer
  refuses such a prefix folder, a Proton version's own folder included, before it prepares anything. A launcher already
  unpacked there opens a window that says so and what to do ([installing on another
  drive](docs/linux.md#installing-on-another-drive)) (#358).
- **Linux setup gets the supported build with a QR code or SteamCMD, as on Windows.** It offered only the Steam app,
  whose download goes onto the drive that holds Steam: too small on a Steam Deck with HellForge on a microSD card. The
  QR code and SteamCMD download straight into the installation; SteamCMD opens in a terminal window. The Steam app's
  card now says when its drive is too full ([on Linux](docs/steam-download.md#on-linux)) (#365).
- **Linux setup names the folder Steam really downloads into.** The "Use the Steam app" card named
  `<Steam>/steamapps/content`, but the Linux Steam client often downloads under `<Steam>/ubuntu12_32`, as on a Steam
  Deck. The card now names both, and the folder it found once Steam has written to it ([Steam's
  download](docs/linux.md#steams-download-of-the-supported-build)) (#359).

### For mod makers

- **Stats mods can edit content that code mods added, by name.** In `hellforge-stats.json`, a mod's projectile, damage
  type or explosion goes by `"<mod id>:<name>"`, as a target and as a reference's value
  (`"damage": "you.mod:plasma_burn"`). Explosions also go by type, 1 to 422. A name no loaded mod added is refused, with
  the reason in the mod's log ([mods' content by name](docs/modding/stats-mods.md#mods-content-by-name), #471).
- **`hf_global_EngineApi`'s fields say what they are.** `table` is now `application` and `scene_graph` is now `unit`:
  the engine's C API keeps one table per domain, and these two are the Application and Unit functions. A mod that
  read either field by its old name needs the new one; the offsets are unchanged (#335).
- **`modloader.log` follows edits that wait for their tables.** The "deferred edits" line names the tables the waiting
  edits wait for, and a later line says when they apply. The count waiting at first differs between PCs, as the tables
  load at different times. Before, nothing said that they applied later (#352).
- **A mod can ask for more room on level-11 maps (SDK 17).** `generation_capacity` enlarges the map generator's lists
  of locations, minimap shapes, mission stamps and objective places for the largest request among the installed mods.
  The mod need not be the one that added the level. Without a request nothing changes
  ([room in the map generator](docs/modding/hooks.md#room-in-the-map-generator)) (#364).
- **More lists a mod can enlarge on level-11 maps.** `generation_capacity` also takes the important locations
  (objectives, outposts, points of interest and their satellites) and the linked locations, up to 1024 each. They stay
  as the game has them unless a mod asks, and mods built before these fields keep working (#366).
- **Room for a larger route graph.** `generation_capacity` takes the route graph's nodes (up to 2304), edges (up to
  3456) and road points (up to 65520). The game adds nodes and edges without a check, so a map with more route cells
  than the game's needs them. Unasked, the graph stays as the game has it (#366).
- **Where the map generator's arrays are.** `generation_capacity` also fills in each array's offset in the generator's
  block and the elements it holds (`regions`, by `HF_GEN_...` name), so a mod reads them instead of keeping offsets (#366).
- **Your own pixel shaders in data mods.** A data spec's `shader` resource puts a compiled shader in one of three hosts,
  `decal`, `transparent` or `refract`, and HellForge builds the materials and a unit for it. A shader that does not fit
  its host is refused with the reason, shader headers name what each host can read, and a mod with a shader counts as
  unchecked for mod sync ([shaders](docs/modding/shaders.md)) (#265).
- **HellForge follows per-player lists a code mod moved.** A mod that moves the player, customization, avatar or score
  manager's lists and rewrites the game's instructions for them keeps HellForge's events, actions, armor passives and
  perks. HellForge reads each offset from those instructions ([hooks](docs/modding/hooks.md#fields-a-mod-moved)) (#348).
- **HellForge follows entity records a code mod moved.** A mod that makes room for more entities moves the entity
  manager's records and rewrites the game's instructions for them. HellForge's player, heal, stats and weapon events
  and its actions then read the records where those instructions address them
  ([hooks](docs/modding/hooks.md#fields-a-mod-moved)) (#362).
- **Mods cannot hand out paid items.** The loader refuses a mod's hook or write on the game's ownership checks and
  paid purchases, and takes back any paid item the session's backend says the player does not own. `HasCatalogueItem`
  is call only ([premium content](docs/modding/concepts.md#premium-content)) (#403).
- **A mod's `write` over code HellForge checks turns that feature off.** Such a write used to pass as one of
  HellForge's own rewrites. The offsets and capacities of the moved lists above are the exception (#348).

### For launcher developers

- **Custom planets from the CLI.** `play` and `settings` take `--war custom`, and `planets` prints the installation's
  planet modifiers and changes a planet's enemy, subfactions and enemy groups (`--planet`, `--faction`, `--subfactions`,
  `--enemies`, `--reset`, `--reset-all`); `--catalogue yes` lists the keys
  ([external launchers](docs/external-launchers.md#planet-modifiers)).
- **A new installation plays before its first Sync Inventory.** HellForge no longer ships the game's catalogues
  (under Changed). Until a sync, which runs in HellForge.exe, sessions use the built-in catalogue (0.4's, in
  `app\catalogue-default`) ([step by step](docs/external-launchers.md#a-launcher-of-your-own-step-by-step), #296).
- **`play` says why a session stopped before it started.** "The session runner exited before starting" now ends with the
  runner's own reason from `logs\session-runner.log`. `play` first puts back the SDK stand-ins a session cut short left
  in the game copy, as HellForge.exe does when it opens. A copy still not complete names the first file that is wrong or
  missing ([sessions](docs/external-launchers.md#sessions), #360, #374).
- **`mods` lists mods in folders around them.** Such a mod's `folder` is its own folder inside the one in the mods
  folder. `mod-remove` deletes the outermost folder that holds only that mod, and `removed` names it
  ([external launchers](docs/external-launchers.md), #451).
- **Several mods in one CLI call.** `mod-remove --ids a,b,c` and `mod-switch --ids a,b,c --on yes|no` change a list
  of mods, and `mod-add` takes `--file` more than once. The mods folder is read once for the whole list instead of once
  per mod, so a launcher sending 30 mods no longer waits for 30 reads. Every id is checked first: one unknown or refused
  id changes nothing. The answer counts `done` and `failed` and lists each mod. `mod-order` no longer reads the folder
  twice ([external launchers](docs/external-launchers.md), #389).
- **`mods` shows what the Mods page shows.** Each mod now has `unsupported`, `premium` (the premium items it was built
  on), `url` and `icon`. A source mod also has its `build`: built, failed to compile (with the compiler's message) or
  due at the next session. The tags add `native`, `premium` and `unsupported`
  ([source mod builds](docs/external-launchers.md#source-mod-builds), #390).
- **`logs --export` works with no session yet.** It zips the logs of a start that failed, in a `start` folder with
  `session-runner.log` (and the Linux wrapper's logs), and prints `"run": null`
  ([logs](docs/external-launchers.md#logs), #361).
- **Commands for mod authors.** `assets-check`, `assets-strip`, `assets-rebuild`, `steam-signout` and `unit-joints` are
  new, and `package-mod` takes Arrowhead's bytes out first and prints `assets` ([mod tools](docs/modding/tools.md)). The
  `problems` of `mods` also name a mod's patch file that was written over through its staged link (#306).
- **The HellForge war from the CLI.** `play`, `settings` and `fetch-war` take `--war hellforge` (the default for new
  installations) and `--war-server <url>`; `settings` prints `warServer`, and `HELLFORGE_WAR_SERVER` overrides it.
  `fetch-war` fetches the HellForge war unless the saved war is the live one, and prints `war` and `server`
  ([docs/external-launchers.md](docs/external-launchers.md)) (#393).
- **The CLI reaches the war options and mod sync.** `settings` takes `--deal-subfactions`, `--deal-seaf` and
  `--war-seed`, and the Sharing card's switches `--share-mods`, `--list-public`, `--show-edited-stats` and
  `--host-stats`. The new `mod-sync` lists the trusted, blocked and downloaded mods, and untrusts, blocks, unblocks or
  deletes the downloads. Both check every option before they change anything, so a refused call has changed
  nothing ([profiles and settings](docs/external-launchers.md#profiles-and-settings),
  [mod sync lists](docs/external-launchers.md#mod-sync-lists), #391).
- **The CLI reaches weapon levels and the MOD SYNC prompt.** `weapon-levels` reads and sets a profile's weapon mastery
  levels between sessions, as the profile page does. `mod-sync-offer` shows the running session's MOD SYNC offer, with
  each mod's TRUST warning and the answers that apply to it, and sends the player's answer, as the Play page's card
  does. It is cheap to poll, shows only the running session's offer, and leaves the answer to the game when the game
  shows the prompt itself
  ([weapon levels](docs/external-launchers.md#weapon-levels), [the MOD SYNC prompt](docs/external-launchers.md#the-mod-sync-prompt), #392).
- **Downpatch files from the CLI.** `downpatch-create` makes a downpatch file from the Steam build, and
  `downpatch-apply` installs from one ([docs/external-launchers.md](docs/external-launchers.md), #521).
- **The kept installer from the CLI.** `installer` prints the installer an installation keeps (`kept`, `kind`, `file`,
  `version`, `bytes`, `sha256`, `notKept`), and `installer-copy --out <folder>` copies it with the same checks as
  Settings ([external launchers](docs/external-launchers.md), #530).
- **`versions-switch` picks the version sessions play with.** The installed launcher stays; the version's programs go
  into `app\` but `app\launcher\`, and the installed version's wait in `app-versions\.installed\`. While one is played
  with, `app\cli\` is that version's CLI. `versions` prints `playing` and `supported`, each kept version's `playing`, and
  `problem` for playing with it. `versions-keep` puts the installed version back first, and fails if it can't
  ([external launchers](docs/external-launchers.md#kept-versions), #534).
- **Kept versions from the CLI.** `versions` lists the versions an update kept. `versions-switch --to <name>` swaps
  one in from a copy in `temp` once the CLI and `--wait-pid` processes end, and writes `logs/version-switch.json`.
  `versions --keep <1-5>` sets how many updates keep, `versions-keep` is the keep step for a launcher that installs
  updates itself, and `HellForge-Setup.exe --switch <installation> <name>` switches without the CLI
  ([external launchers](docs/external-launchers.md#kept-versions), #531). `versions-keep --fresh-mods no` carries the mod
  list over instead of starting it empty (#532).

### For contributors

- **Nightlies have a Linux installer:** `HellForge-Nightly-Linux-Installer.tar.gz`, once this workflow is on `main`
  (#309).
- `tests/HellForge.LocalBackend.Tests` needs the game's catalogues: `HELLFORGE_TEST_CATALOGUE` names a folder with
  `progression-data.json` and `item-catalog.json` (an installation's `catalogue` folder after a sync). Without one the
  suite is skipped with a warning. CI takes them from a private test-data repository
  ([CONTRIBUTING.md](CONTRIBUTING.md#building-and-testing)) (#296).
- A "Docs lint" CI job keeps docs and code comments readable. It checks page types, paragraph, sentence and page
  sizes, Markdown structure, links and filler words, plus code comment blocks of over 10 lines. Existing text is in a
  baseline, and a pull request sees what it adds ([CONTRIBUTING.md](CONTRIBUTING.md#writing-docs-and-comments))
  (#277).

## 0.4.0-beta (2026-11-05)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.4.0-beta). Engine 0.1.47, mod SDK 16.

### Added

- **Experimental: change mods without restarting** (Settings > Experimental, off by default). Stats mods, data mods
  and code mods that declare `"live": true` switch while the game runs, on the Mods page and when you join a friend
  with other mods (APPLY AND JOIN). Whatever cannot change live waits for a restart, as before. Mod SDK 16:
  `hellforge_mod_unload`, `load_phase`, `unhook` and `HF_EVENT_MODS_CHANGED` ([live mods](docs/modding/live.md)) (#65).
- **Experimental native Linux launcher and setup.** The launcher runs natively while the game stays under Proton in
  HellForge's offline network namespace. Setup confirms Steam ownership before copying the game and fetching the
  mod tools; Settings can remove the HellForge installation and its desktop shortcut without deleting the
  Proton prefix (#90).
- The Mods page shows what a code mod says it is doing ("In game: ..." during a session, "Last session: ..." after it),
  for mods that tell it (SDK 16) (#84).

### Changed

- **Linux: co-op over Steam relays is on by default.** Without it a Linux session finds lobbies but every join times
  out. It now starts on for everyone (an earlier "off" that was only the old default is not kept), and turning it off
  in Settings > Multiplayer is still your choice. While it is off, or could not open (no `pasta` or `python3`: the
  session now starts without co-op instead of refusing), the lobby browser says so on each lobby and asks before a
  join; yes turns it on in the running game, through the launcher, and keeps it on for later sessions. Your own Public
  lobby is not listed while nobody could join it.
- **Public lobbies open up: you decide which mods you trust.** With your game sandboxed, a stranger's lobby running mods
  that run code or carry unchecked data is no longer out of reach: MOD SYNC asks you to TRUST each one, after a warning
  of what the sandbox doesn't stop. A mod you trust is stamped with its content hash and downloads without asking from
  any lobby after that, so Quick Play can take you straight in. Your trusted list lives with your mods, so updating
  HellForge leaves it alone, and the Mods page takes a trust back. Without the sandbox, a stranger's such mods are still
  yours to install. HellForge's verified list is now just its own mods, built into each release; nothing is fetched
  for it any more. Hosting, the mods you share reach anyone who joins and trusts them, so turn sharing off before
  hosting with something you haven't released.
- **A trust given in a sandboxed game holds only in the sandbox, a Steam friend's mod too.** Any mod in the game can
  answer the MOD SYNC prompt as you would, so a TRUST from inside a sandboxed game no longer lets a mod run unsandboxed
  later; the warning and the Mods page say so. Trust it again outside the sandbox (unsandboxed, or on the launcher's
  prompt) to play it there. Trusting a mod again never narrows a trust you already gave it.
- **Quick Play and SOS go to a lobby you can join first.** The game's own search leaves out a stranger's lobby whose
  mods wait for your trust while other lobbies need none, so Quick Play doesn't stop at a TRUST prompt; when it is the
  only one, it is still found. The lobby browser lists them all, as before.
- **A new look for the lobby browser.** The terminal's lobby browser is now laid out like the game's own Social
  menu, in HellForge red: lobby cards two by two in pages, each with a coloured edge for what joining it takes, the
  filters on the left, QUICK PLAY on the right and the game's hint strip along the bottom. Clicking a card (or Enter)
  opens the lobby's pop-up with its squad, what joining changes and JOIN; Space is Quick Play (#245).
- **The lobby browser shows what you can join first.** Lobbies you can join are at the top, and lobbies no setting can
  let you into are hidden while there are others; Show can't join (or H) shows them. Each row says in a word or two what
  keeps you out ("Needs sandbox", "Host must update", "Needs mods") instead of a sentence cut short. A lobby's details
  list every mod in the way that fits, and say how many more there are instead of cutting names off. When no lobby
  can be joined, the browser says so, names the mods most of them need, and suggests hosting a Public lobby.
- The lobby browser API lists the mods that keep the most
  lobbies out (`needed`) and gives lobbies you can join first.
- After a crash the Play page says "The game crashed." with the game's exit code and what it means, instead of
  "Session ended.", and offers Save logs to Desktop beside Save crash report (#84).
- Sessions that ended in a crash keep their logs past the newest ten, the five newest of them, so a crash report can
  still be made a few sessions later (#84).
- A crash leaves a small dump in the session's logs (the game's threads and the memory they point to, not all of
  it), also without the Crash dump setting, which now only makes it a full memory dump. Save logs to Desktop includes
  it (#84).

### For mod makers

- SDK 16: `set_status`, a mod's line for the player, which the Mods page shows on its row (and `mod-status.tsv` in the
  session's logs); and `HF_EVENT_SESSION_END`, the session's end, when the launcher stops it (the session runner waits
  up to 2 seconds for the mods) or the game quits normally (#84).
- `modloader.log` gives each code mod's version and its DLL's SHA-256, and, for a DLL that does not load, Windows'
  error ("error 126: The specified module could not be found.") (#84).
- `modloader.log`, each mod's log, `steam-cloud.log`, `session.log` and `backend/multiplayer.log` start with the local
  date and time they were opened and the offset from UTC: their lines give only a time of day (#84).
- The crash note in `modloader.log` also covers heap corruption, stack overflows and integer divide by zero, and notes
  the first four faults of each kind instead of the first four in all (#84).

<!-- markdownlint-disable-next-line MD024 -->
### Added

- **Medals and spending what you earn.** A won mission now pays medals (2 at Trivial up to 10 at Super Helldive), and
  the operation's card on the war table shows what its missions pay. Medals unlock warbond pages and items, requisition
  buys stratagems and store items, samples buy ship module upgrades, and requisition buys weapon attachments. Each
  purchase is saved to your profile. Before, claiming a warbond item failed with an error and medals could only come
  from the map. Premium warbonds still need to be owned in the normal game (#232).
- Mod weapons get a page in the in-game editor, in their base weapon's section. Setting `own_all = 1` on the weapon
  (`HfWeapon`) gives it its own copy of every record its base has, so the page shows everything the editor can change
  while the game runs. Without it, the page shows only what the weapon owns, and a weapon that owns nothing gets no
  page. Editing a mod weapon's page never changes the weapon it copies. (#177)
- With the sandbox on, the session log now names what the sandbox refused the game, by the overlay or module that
  asked (Steam's, NVIDIA's, Discord's, RivaTuner's overlays and others), and `result.json` lists each object. This is
  what tells which overlays can be given what they need.
- The ship's information terminal, across from the Armory, now opens a lobby browser instead of an error about
  Arrowhead's news service. It lists every HellForge lobby on any planet and difficulty, with what joining each takes
  (ready, a download, your trust, or why you can't), filters for joinable, friends' and difficulty, and joins with the
  lobby's invitation. Using the terminal, the camera glides up to its screen and the browser fills it. Ctrl+L in the
  in-game editor opens it too. QUICK PLAY joins the best lobby you can join, a friend's first. Lobbies a setting
  hides (strangers' with Play with strangers off, or ones with host-enforced stat changes) are listed with the setting
  that lets them in, which you can turn on from the browser for that session.
- The Play page says when your premium content (warbonds, Superstore items, DLC gear you bought) isn't in the profile
  because it was never synced, or its sync was for another Steam account, and syncs it from there. A synced profile
  gets an "Update profile sync" button beside PLAY for after you buy or unlock something new (#206).
- Premium warbonds you don't own look locked in Acquisitions: their art is darkened, with a padlock in the middle and
  lines in from the corners, and their pages show nothing bought (an unlock-all profile showed every item there as
  bought). Ownership follows your profile's sync, the same as what the game lets you use, so a warbond unlocks there
  once you buy it in the live game and sync again. HellForge draws this from your own game copy when a session starts
  (#206).
- Super Credits become Forge Credits, HellForge's own currency: the pickup on the map shows the Forge Credit card and
  the currency icon is the Forge Credit's. HellForge draws them from your own game copy when a session starts (#224).
- Forge Credits are earned: a pile picked up on a mission pays everyone in the squad the same amount, as Super Credits
  do in the live game, and the Super Credits on warbond pages pay Forge Credits. Your balance shows where Super Credits
  did. On every profile but unlock-all, a premium warbond you own in the live game now opens once you buy it with Forge
  Credits (its Super Credits price); a warbond you don't own still can't be bought. Unlock-all profiles open your owned
  warbonds as before (#225).
- Medals and requisition slips picked up on a mission now pay out the same way, with the card on the right, for everyone
  in the squad. Every player keeps their share, not only the one who picked it up, and a pile pays once, also after a
  restart. Premium warbonds your profile's sync shows you don't own show WARBOND LOCKED instead of a buy button
  (#224, #225).

- Difficulty 11's SEAF Artillery side objective now has only Explosive, High-Yield Explosive and Mini Nuke shells,
  and a quarter of them are nukes. Napalm, Smoke and Static Field shells don't spawn there
  (`HF_DIFFICULTY_HEAVY_ARTILLERY`, on in the Hell Forge difficulty).

- **Nightly builds** for testers: each night that the `dev` branch changed, an untested build of it is published on
  GitHub as the Nightly pre-release (`HellForge-Nightly-Setup.exe`). Its version, as the launcher shows it, reads
  `-nightly.<date>` (`0.4.0-nightly.20261102`), so it is never taken for a release. Releases stay the builds to play
  on ([CONTRIBUTING.md](CONTRIBUTING.md#nightly-builds)) (#211).

<!-- markdownlint-disable-next-line MD024 -->
### Changed

- The in-game editor says when a stratagem change takes effect, as the game reads it: cooldown and call-in time from
  the next call, the Orbital Laser's tracking speed, search radius and re-search interval at once (also on a laser
  already firing), its duration from the next call-in, and uses from the next mission. It said "next mission" for all of
  them (#234).
- A lobby that refuses you for another HellForge version now says whose HellForge is older: the host needs to update,
  or you do.
- Difficulty 11 pays 50% more XP and medals than Super Helldive: 2250 XP (was 1800) and 15 medals per won mission (#232).
- The Mods page's second group is called CLIENT ONLY instead of COSMETIC: besides cosmetic packs it holds Lua mods,
  which aren't cosmetic. Nothing about these mods changed; friends still don't need the same ones (#180).
- **Setup gets the supported game build from Steam itself.** When Steam has another HELLDIVERS 2 build, setup offers
  three ways to get the build HellForge runs for your own account. Scan a QR code with the Steam app on your phone
  (the default): setup downloads the build from Steam's servers and copies whatever your Steam install already has.
  With no phone, sign in with SteamCMD: setup gets Valve's own SteamCMD and opens it with everything filled in, and you
  type your password into SteamCMD's window, never into HellForge. Or use the Steam app on your PC, which downloads
  it through its console. Every file is checked against Steam's hashes, and nothing of a sign-in is kept: SteamCMD's
  remembered sign-in is removed after it runs, and SteamCMD itself once the build is in place. Setup also finds the
  Steam app's download in the Linux client's `steamrt64` folder. HellForge no longer downloads build patches from
  files.hf-mod.com, so it hosts no game files. When Steam won't allow the download (a game borrowed through Family
  Sharing), when SteamCMD can't be set up, or on Linux, setup shows the Steam console commands (#205).
- **Modded co-op is much easier to get into.** Only mods that change what every player's game needs must still match:
  - Stats-only mods, and mods whose patches change only textures, materials, sounds, fonts or text, are now each
    player's own ("PER PLAYER" on the Mods page). Joining a host who runs different ones works, and a short note
    names them. A mod's author can set this with the manifest's new `"coop"` field.
  - HellForge's bundled mods count by their co-op level, not their files, so most HellForge updates no longer split
    players.
  - **Play with strangers is now on by default while your game is sandboxed**, and off otherwise. A choice you make in
    Settings > MULTIPLAYER still wins, and "Use default" goes back to it. A setting an older HellForge saved is kept
    (they saved off unless you turned it on): "Use default" switches to the new default. The first time the default
    applies, the launcher shows the stranger warning once.
  - **Players on HellForge 0.3 still play with you.** Their lobbies show on the Galactic Map and in the lobby browser,
    yours show in theirs, and joins work both ways, MOD SYNC included. A lobby with Hell Forge's difficulty or Vanilla
    Plus on is not listed for 0.3 players, though 0.3 friends who run the same mod still join it. Versions before 0.3
    can't join you, and you can't join them.
  - A mod's author can give it a `"coopLevel"` in its manifest: players whose copies have the same level play together,
    whatever version of the mod each has, so a fix release no longer splits them.
  - With more than 50 HellForge lobbies listed (the most Steam returns in one search), lobbies you can join right away,
    with your mods or after a download, are searched for and shown first.
- A code or raw-data mod that mod sync downloaded now plays only while HellForge's verified list names it or you trust
  it: one taken off the list, or one you untrusted, waits for your trust again.
- Mods on HellForge's verified list download from any host, not just Steam friends.
- `.rar` and `.7z` mods work everywhere: HellForge unpacks them itself, where it used Windows' `tar`, which could only
  on Windows 11. A `.rar` or `.7z` dropped straight into the mods folder is unpacked into a folder too, instead of being
  ignored.
- Sessions start a few seconds sooner: the in-game editor's catalogue is built once instead of on every check (#147,
  #149).
- The in-game editor's catalogue is split into a file per category. As one file it had reached 48 MB of the 64 MB the
  editor reads, and it grows with every category the editor gains. If a catalogue file can't be read, the editor now
  names the file and says why (missing, too large, or from another HellForge), instead of always saying it's missing. (#176)
- Mods together can add 512 weapons and entities, up from 192. Past 2,048 network types, HellForge widens the game's
  network type index from 11 to 12 bits for that session, and only then, so smaller mod sets play exactly as before.
  Weapons still run out sooner (the game keeps 4,096 catalogue items), and an entity whose base uses a small game table
  can still be refused; each refusal is in the mod's log.
- The game tables weapons and stratagems use grow when mods would fill them: HellForge builds a full table again with
  twice the slots its rows need and rewrites the game's code that reads it, so large weapon packs are no longer refused
  for want of rows (the loadout index alone stopped at 193 more weapons; 300 copies of a weapon grow 13 tables). Other
  tables still refuse what does not fit.

### Fixed

- **Linux: controllers work in a sandboxed game.** The sandbox's device folder held no input device at all, so no
  controller of any kind reached the game, only keyboard and mouse. It now holds the game controllers connected when the
  session starts (wired or Bluetooth), and still no keyboard, mouse or virtual input device: those stay out, so code in
  the game can't read what you type elsewhere. A controller connected while the game runs needs the next session
  (#254).
- **Linux: after MOD SYNC's Restart, a sandboxed game starts again.** The game closed and the launcher never started it
  with the host's mods: the sandbox stopped the game before the session noted why it stopped, so the launcher did not
  know to restart it. The session now notes it either way. The game ending because HellForge stopped it (STOP, or a mod
  sync) is no longer reported as a crash.
- **Linux: joining a host whose mods include a source mod no longer loops.** After MOD SYNC downloaded the host's mods
  and restarted the session, a source mod among them was never compiled (Linux builds source mods before the session,
  and only the player's own were built), so the session left it off, the host refused the join again, and MOD SYNC
  asked for another restart. The build before the session now builds the host's mods too.
- If your game was launched straight into a lobby, weapons other players' mods added could stay dead on your screen for the
  whole session. They now work however you joined.
- With the sandbox on, the game could freeze for 30 seconds as it started, and sometimes crash (0xC0000005 in dbgcore.dll), on
  a PC with a tablet driver: its Wintab32.dll faults as it loads, and the session's crash dump waited for it (#235).
- On Linux, Sync Inventory said "Sign in to Steam first" whenever its Steam check failed for any reason, and left no
  log. It now gives the check's own reason, keeps the last refusal in `logs/sync-refused.txt`, and won't start while a
  HellForge session that the launcher didn't start itself is still running (#112).
- On Linux, a session's sandbox check could test a different Steam Linux Runtime layering from the one the session
  runs, and then said "the self-test ran in host mode" even when only the runtime differed. The check now tests the
  session's own choice, names both runtimes when they differ, and keeps the self-test's full output in
  `logs/sandbox-self-test.txt` (the launcher's own output goes to `logs/sandbox-readiness.txt`) (#112).
- On Linux, a game that crashes as its window opens because Proton's Wine lacks a text-input function the game needs
  (seen with a Wine 10 Proton) now says so after the crash, and that Proton 11 or Proton Experimental fixes it (#112).
- Linux: on a new Proton prefix the sandbox self-test failed during setup and was never run again, so sessions ran
  unsandboxed with "the self-test did not report its runtime mode". It now runs after the prefix is made
  case-sensitive, a failure says its real reason, and Check and repair tests it again (#112).
- On Linux, with HellForge Difficulty on, the game crashed when a mission was selected, at the hellpod, or when the
  ship started moving to another system (#21, #166). A diagnostic of HellForge's own, which watches each new map with
  the processor's debug registers, did not recognise its own traps under Proton and handed them to the game, which
  ended. The diagnostic is now off unless it is turned on (`HELLFORGE_DIFFICULTY_FIELDWATCH=1`), which also ends the
  short freezes at Esc and mission select. When on, it recognises its own traps under Proton, turns itself off once it
  has what it needs, and stays off on a PC where the self-test it runs first fails (#124, #127, #197).
- Sync Inventory's "The capture could not start: see proxy.log" now says why and what to do: a security program
  blocking or stopping the capture (named, with the exact file to add to its exclusions), another program on port 443
  (named), the certificate refused, no internet, or the administrator prompt declined; a hosts file problem (below)
  also names the security program to allow. A capture slow to start is reported after a minute. An
  earlier sync's capture still running is stopped by the next sync, so restarting the PC is no longer needed for it
  (#160).
- In a sandboxed session the in-game editor dropped the EDITED mark from your saved changes once you closed and opened
  it again, as if they were gone. They were kept, and they now show as saved (#234).
- The lobby browser and Quick Play no longer offer a full squad of 4 as joinable ("4 / 8"): the game's lobby has 8
  places, a squad 4. A full squad's listing now has no free slot.
- Armory icons that go blank (the FAQ's known issue): with `--toaster_mode` in Settings > Launch options they never
  appear, because it turns the game's texture streaming off and the game draws its Armory icons only once their
  textures have loaded. The launcher now says so under the box and when the session starts. For every other case,
  `modloader.log` now names the icons the game stopped drawing, so a Save logs zip shows what they wait for.
- A mission whose report listed heavy loot got a reply the game refuses, so that mission's rewards screen could come
  up empty. Heavy loot is still added to your profile (#232).
- A mission is paid once. If the game sent the end of a mission again (its reply lost), it paid the XP, requisition,
  medals and samples a second time. Thanks to diemitze, whose PR #27 found it (#232).
- Acquisitions lists the warbonds newest first, as the live game does. It listed them oldest first, with Helldivers
  Mobilize at the top (#206).
- On Windows 10 21H1 and older or unpatched Windows 10 PCs, HellForge Setup closed without a word, leaving ".NET
  Runtime" and "Application Error" entries (0x80131506) in the event log. On a newer processor HellForge's programs need
  Windows updates from October 2024 or later. Setup now starts on such a PC and says which Windows it has and what to
  update to, and can open Windows Update (#14).
- HD2R Editor (HD2Runtime's own in-game editor) doesn't work on HellForge, but HellForge loaded it anyway, on the same
  F8 key as its own editor, with nothing to say why. The Mods page now marks it UNSUPPORTED and keeps it switched off,
  so it can't take F8 or slow the game down, and says to use HellForge's own editor (F8 in game) instead. HD2Runtime
  and the Lua mods made for it still run.
- Big frame drops with a Difficulty 11 mod on: HellForge left a developer's diagnostic for the war table's map
  previews running, which interrupted the game each time it read the map's size. It is off now, so Difficulty 11
  mods don't need to be switched off any more.
- A mod stratagem's page in the in-game editor could edit the vanilla stratagem's entity or projectile: it showed the
  fields of records the mod's entity still shared with its base, and of a vanilla projectile the entity fired. The page
  now shows only what the mod owns. (#177)
- A mod entity with `own_all = 1` (`HfEntity`) refused live edits (`set_live`, the in-game editor's saved values) of
  any record it hadn't also named in `own_components`, saying it had no record of its own when it had one. (#177)
- New profiles (Starter) had difficulty 1 locked: no level-1 missions showed on the war table, and the difficulty
  bar jumped to the highest level when you left a planet. Every profile now has it unlocked (#230).
- New profiles (Starter) had an empty Ship Module page ("under construction"). Every profile now has the six ship
  module tracks (#233).
- On some PCs every session stopped at Launching with "The game could not be prepared for the local backend", while
  the normal game started fine: the game got past the point where HellForge edits it before HellForge froze it. HellForge
  now checks for that point more often and freezes the whole game in one step, rather than one thread at a time after
  listing them.
- With the sandbox on, the game could stop at STEAM NOT DETECTED while HellForge said the session was running. The
  game reaches Steam through HellForge's Steam broker, which was started after the game and could be late, for example
  while an antivirus checked it, or could fail to reach Steam. The game now starts only once the broker has Steam
  (the launcher shows "Waiting for Steam..." meanwhile, and Stop ends the wait). If
  the broker can't reach Steam, PLAY stops and says why (Steam not running or signed in, or running as administrator),
  and the session log says if the broker stops during play.
- The network census in every session wiped the game's error code after each call it watches (connections, name
  lookups, programs started): a failed connection read back as no error.
- A game that crashed while starting showed "The game could not be connected to the local backend.", as if HellForge's
  backend were the problem (#203, #212). It now says the game closed while starting, with its exit code and, when
  Windows recorded the crash, the file the game crashed in. When that file belongs to another program that puts itself
  into games (an overlay, a recorder, RGB or security software), the message names it as the one to close. The crash
  report carries Windows' record too, also for crashes later in a session.
- When Windows 11's Smart App Control blocked HellForge, the launcher showed only Windows' "An Application Control
  policy has blocked this file". It now says which file Windows blocked, that it is because HellForge's files aren't
  signed yet, and what you can do, including that Windows may not let you turn Smart App Control back on once it is
  off. Setup and the launcher warn before you install or play while Smart App Control is on, a mod whose DLL Windows
  blocked says so in its log, and the session log says whether Smart App Control was on.
- With the sandbox on (Settings > Sandbox), a Steam Controller and other controllers that work only through Steam
  Input did nothing in the game, and nothing said why (#94, #204): Steam Input can't reach a sandboxed game yet. While
  the game runs, the launcher now names the controller Steam Input is handling and says it won't work, and that Steam
  may send its desktop keys instead (A presses Enter, which opens the chat). Xbox controllers work. Settings > Sandbox
  says so too.
- The game sometimes closed its window but kept running, and had to be ended in Task Manager. If the game is still
  running 30 seconds after its window closes, HellForge now ends it and finishes the session as STOP does, so your
  settings and saves are still kept. Ending the session runner from Task Manager no longer leaves HellForge's backend or
  Steam helper behind, and Save logs to Desktop lists which of the session's programs were still running.
- "The game needs a Microsoft runtime this PC does not have" (the game's MSVCR110.dll, from the Visual C++ 2012
  Redistributable): setup and PLAY now download Microsoft's installer and install it themselves, after Windows asks for
  permission. You only get the download link when that fails, with the reason. This also covers installations set up
  with 0.2, a runtime Windows lists as installed whose DLL is gone (it's repaired), a 32-bit copy of the DLL put in
  System32 by hand, and the newer runtime's VCRUNTIME140_1.dll, which an older 2015-2019 install doesn't have.
- Every start sat on a black screen for minutes if you ended your sessions with STOP or by closing the launcher: the
  game saves its shader cache only when it closes by itself, and STOP ended it without asking. STOP now asks the game
  to close and waits up to 30 seconds for it before ending it (#194).
- The first start of a new installation built the shader cache from nothing even when the normal game already had
  one. A new installation now starts from the normal game's shader cache. While the game builds one, the launcher says
  "Building the shader cache (first start only, this can take a few minutes)..." instead of "Running" (#194).
- Premium warbond stratagems could be used without owning their warbond, for example from an unlock-all profile. A
  stratagem's loadout entry was served on its own, without the warbond's token, and the game took it as the stratagem.
  It now follows the stratagem, and the same goes for a premium weapon's attachments.
- Sync Inventory failed with "progression.location.warId must be an integer from 0 to 4294967295" when the ship
  wasn't at a planet in the normal game. The import now takes the ship's name, and the profile keeps its own location.
- On a standard (non-administrator) Windows account, Sync Inventory never opened the game, or said "The capture
  finished without an inventory" after a capture that worked, until the launcher was run as administrator. The capture
  runs as the administrator who answers the prompt and kept its folder to that account; it now shares it with yours.
  A sync that ends without an inventory now also says whether the game never started, closed before logging in, or
  ran without reaching the title screen, and says so while the sync still waits.
- Sync Inventory failed at once when Windows' hosts file was read-only, missing, or held open for a moment by another
  program such as an antivirus scan (#160). The sync now writes a read-only hosts file and sets it read-only again
  straight after, so it stays read-only even if the sync crashes; creates a missing one and deletes it afterwards; and
  waits a few seconds for a file another program holds. When the change still can't be made, the sync says why: which
  program holds the file, or that security software (Microsoft Defender's SettingsModifier:Win32/HostsFileHijack)
  blocked or undid it. Clean up says the same instead of asking you to edit the hosts file.
- During Sync Inventory the normal game showed "Could not connect to Easy Anti Cheat network" after the login and
  closed itself, and you had to close it when it stayed open. HellForge now closes the game itself as soon as your
  inventory is in, says so, and removes the sync's hosts line and certificate right away. If it can't close the game,
  the launcher tells you to close it; your sync is already saved.
- A modpack with many new weapons lost every mod stratagem, and could lose difficulty 11 or leave a weapon with only
  some of its attachments: the game keeps only 4,096 items, and each weapon brings all of its base's attachments (57 for
  a Liberator copy). Difficulty 11 and stratagems now go in first, then each weapon whole, and what does not fit is left
  out with a line in the log.
- With more than about 150 mod weapons, the rest and every mod stratagem never reached your inventory: the list of
  them HellForge hands its backend was cut off at a fixed size. A quote in a mod weapon's name also broke that list.
- Past 64 mod weapons and entities with models of their own, the rest were not set up for destruction.
- A large weapon pack used up the room for mod text, so mod stratagems showed their base's names.
- A copy of an entity with a decoration, encounter or ship prop visibility component could be written past its table,
  into the game's records: HellForge had those tables' sizes wrong.
- On difficulty 11's larger maps every base, outpost and objective sat in a ring near the edge around an empty middle.
  The game puts all its location clusters on one circle at 60-80 % of the map's radius, and the locations stay as
  many and as far apart as on a level-10 map. Every other cluster now goes on an inner circle at level 10's distance,
  so the middle has bases again. Every player still generates the same map from the same seed.
- City buildings on difficulty 11's larger maps may now stand up to the border, not only inside the level's playable
  radius, as the enemies there already spawn (`HELLFORGE_D11_TOWN_BORDER=0` keeps the old radius, for comparing).
- Small towns on difficulty 11's larger maps came out as scattered flat pieces at different heights instead of one
  flat town. Two causes, both from a larger map's cells being further apart. The game picks a map's town cells from a
  noise pattern measured in metres, so each town broke into single cells; on larger maps the pattern is now read at
  level 10's spacing, so a town keeps level 10's cells, each larger. And the ring of cells the game puts around each
  town cell still used level 10's size, so two other cells sat between every pair of town cells and each was
  flattened on its own; the ring now uses the larger cells' size, so a town's cells touch and form one flat area
  (`HELLFORGE_D11_TOWN_NOISE=0` and `HELLFORGE_D11_TOWN_RING=0` keep the old behaviour, for comparing).
- On the war table, a difficulty 11 map's low ground sank into the table at the drop zone view and showed black until
  zoomed in: the hologram lifts the terrain by its scale, a formula made for level 10's scales only. It now reads the
  scale a level-10 map would have, so every map sits above the table as at level 10.
- Small towns on difficulty 11's larger maps lost most of their outer walls: a wall piece is placed only where a town
  edge lies within 25 m, sized for level 10's smaller cells. On larger maps the reach grows with the cells
  (`HELLFORGE_D11_TOWN_WALLS=0` keeps 25 m); the session log counts the wall pieces tried and refused.
- Mega cities on difficulty 11's larger maps had streets with bare road and lone junction pieces, especially toward the
  edge. The game dresses a street (the pieces that finish its ends, and its props) only up to 30 m past the playable
  radius, where level 10 stops building; on difficulty 11 buildings stand all the way to the border, so their streets
  are now dressed that far too (`HELLFORGE_D11_TOWN_BORDER=0` keeps the old radius). Streets are also 1.5x longer
  there but kept level 10's number of props per street; they now get 1.5x as many (`HELLFORGE_D11_STREET_PROPS=0`
  keeps level 10's).
- Mega cities on difficulty 11 needed more destructible records than the world's map of them holds (about 33,300 of
  32,768), and the ones registered last were left without one. On larger maps the map now has 65,536; the session log
  shows how many a mission used.
- On difficulty 11's larger maps the ICBM silo's lower platform, where you raise the manual locks, could sit under the
  map's water, and other sunken objectives could too. The game shapes each patch of ground by its distance from the
  nearest road, reaching its lowest point 64 m out. Larger maps keep level 10's number of patches spread wider, so
  far more ground reached the bottom, including under objectives. That 64 m now grows with the patches
  (`HELLFORGE_D11_TERRAIN_RAMP=0` keeps 64 m, for comparing), which also takes away the flat terraces between roads.
  The ground within an objective's footprint also never goes below 0 m, above every planet's water
  (`HELLFORGE_D11_DRY_OBJECTIVES=0` turns that off); the session log counts the heights raised.
- A difficulty 11 mission could crash while loading when its map had more than 512 mines: the game copies every mine
  into a list of 512 without checking, and the 513th overwrote the list's count. Mines past the 512th are now left out
  (no mine there), and the session log counts them, as it already did for the enemy director's 128 spawners.
- The SEAF Artillery side objective's shells fell short of far targets on difficulty 11's larger maps: they reach
  about 710 m, enough for a level-10 map but not for one twice as wide. In difficulty 11 missions the shells now fly
  faster with less drag, so their whole arc grows with the map (about 1,420 m on a 2x map), and the gun aims for it as
  it already did. Other levels keep the game's shells.
- A difficulty 11 city map could still crash when the game's 32,768 destruction records were full: a second,
  separate registration wrote through a null slot. It now leaves that destructible without a record, as the first fix
  does, and the session log counts them.
- With the sandbox on (Settings > Sandbox), a player who joined a squad could reach only the host's game, never the
  other players who joined: the sandbox let the game's Steam connection through to the host alone. In a squad of three
  or four, each player's game now reaches every other player in the lobby too. This is a likely cause of the known
  issue where a third player joining a lobby of two pushed the second player out (#202). Every sandboxed player in the
  squad needs this version: on 0.3.0-beta, the sandbox still lets that player's game reach only the host.

<!-- markdownlint-disable-next-line MD024 -->
### For mod makers

- SDK 16: game functions by name. `HF_HOOK(mod, SpawnEntity, detour, &original)` hooks a game function HellForge has
  mapped (`mappings/functions.json`, generated into `hellforge_functions.h`), and `hf_fn_<Name>(mod)` gives one to
  call. The compiler checks the detour against the function's signature, IDEs complete the names, and HellForge keeps
  the addresses and checks, so a game update doesn't mean rebuilding the mod. A hook can be asked for from
  `hellforge_mod_init`; HellForge puts it in once the game's code is ready. The first ten names: the damage consumer,
  kill dispatch, beacon activation, entity spawner and explosion request to hook or call, and five functions behind
  the SDK's actions to call ([docs/modding/hooks.md](docs/modding/hooks.md#hooking-by-name)). `hook`, `hook_ex` and
  `find_pattern` work as before (#179).
- Game globals by name: `hf_global_ExplosionQueue(mod)` gives one of the game's objects (its managers and queues,
  what the functions above take) as a struct with its named fields, so `queue->count` instead of an offset. 15 to
  start (the players, the local user, the game mode, entities, health, motion, explosion, projectile and combat queues,
  scores, wielders, inventories, destructibles), each checked against an instruction of the game's code that loads it
  ([docs/modding/hooks.md](docs/modding/hooks.md#game-globals), #179).
- Typed events: `hf_on_spawn(mod, listener, user, priority)` and one call per event, whose listener takes the event's
  own struct (`const HfSpawnEvent*`), so there is nothing to cast and a listener for the wrong event doesn't compile.
  Only `hf_on_damage_pre`'s struct is writable. The load events are under the same prefix (`hf_on_game_loaded` and the
  rest), and so is the game thread: `hf_on_game_thread`, which answers 0 when it runs, as every `hf_on_` call does.
  They come with SDK 16's header and run on any HellForge from SDK 7 on; `subscribe` and `on` work as before
  ([docs/modding/runtime.md](docs/modding/runtime.md#game-events), #179).
- A renamed game function or global keeps its old name as an alias, so mods written or built with it keep working (#179).
- `HfSyncMod.flags` (the field that was `reserved`): `HF_SYNC_FLAG_STRANGER` marks a mod whose host is not the player's
  Steam friend, so an editor can warn harder before `HF_SYNC_TRUST`; `HF_SYNC_FLAG_SANDBOX_ONLY` marks every mod of an
  offer to a sandboxed game, where a trust answered with `sync_answer` counts only in sandboxed sessions.
- SDK 16: the lobby browser. `browse_state`, `browse_lobby` and `browse_ask` give a mod the list of every HellForge
  lobby with what joining each takes, and join one; `HfBrowseState.terminal` counts the times the ship's information
  terminal opened the browser, and `HfBrowseState.camera` where the terminal's camera is (`HF_BROWSE_SHOWN` and
  `HF_BROWSE_HIDDEN` keep it on the screen while a browser shows). `HF_BROWSE_QUICK` joins the best lobby, and
  `HfBrowseLobby.fix` names the setting that would let a lobby in (`HF_BROWSE_ALLOW_STRANGERS`,
  `HF_BROWSE_SHOW_EDITED_STATS`, which hold for the session and are never saved; show the player the launcher's warning
  before turning strangers on). A mod that draws a browser of its own asks `HF_BROWSE_CLAIM`, and HellForge's in-game
  editor then shows none (`HfBrowseState.owner`). How to build one: [docs/lobby-browser.md](docs/lobby-browser.md).

### For launcher developers

- `HellForge.Cli steam-download --out <folder>` downloads the supported build from Steam's servers for the account
  that signs in with a QR code (on standard error), as setup does; `--file` fetches one file of the build and
  `--dry-run yes` prints the plan only. `--sign-in steamcmd` lets Valve's SteamCMD download it instead (into
  `--steamcmd`, default `<out>-steamcmd`), which asks for the password itself (#205).
- A session's `result.json` can have `stuckQuitting` (the game closed its window and was ended 30 s later), `gameHung`
  (its window stopped responding for 15 s) and `gameAtStop` (STOP on a game without a window or with a hung one): each
  the game's threads by start address and state, and the Windows Error Reporting or crash reporter processes holding it.
  `jobActiveAtStop` counts what was still in the game's job when the session ended it. The logs zip has
  `<run>/processes-now.txt`.
- A session's `result.json` has `shaderCache` (`atStart` and `atEnd`: files, bytes and the newest write; `written`;
  `seededFromGame` when a new installation took the normal game's), `firstBackendRequestSeconds` (from the game's start
  to its first backend request) and, after a stop asked for, `gameClose` (`outcome`, `windows`, `closedByItself`,
  `seconds`). A stop asked for (`HellForge.Cli stop`, the stop signal) now gives the game up to 30 seconds to close by
  itself, unless it has no window or a hung one; `stop --now yes` (signal text `stop-now`) ends it at once.
- `HellForge.Cli mods-stage --sync` loads a synced code or raw-data mod only while it is verified or trusted;
  `--sandbox yes|no` says whether the session is sandboxed, which a trust marked `"stranger": true` needs.
- The backend's `mod-sync.json` offer has `"stranger"`, and a trusted entry in `hellforge-mods.json` can have
  `"stranger": true`.
- `HellForge.Cli mods` and each session's `mods-stage` unpack a `.rar` or `.7z` dropped into the mods folder into a
  folder first. One they can't add is listed in `problems` and stays where it is. `mod-add` no longer needs Windows'
  `tar` for them.
- A session's `result.json` has `prepare` and `connect`, how the two launch edits ended (`outcome`, the wait, and when
  `game.dll` appeared), and `windowsCrash`: Windows' record of a game crash (`module`, `offset`, `code`, `modulePath`,
  `owner`), or `none` (#203, #212).
- A sandboxed session's `result.json` has `steamInput` once the Steam broker has asked Steam: `controllers` (names),
  `types` (Steam's `ESteamInputType`) and `note` (what to tell the player, or null). `HellForge.Cli play` writes a
  `steam-input` event with the note when it changes; `SteamInputNote.Of` reads it.

## 0.3.0-beta (2026-10-26)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.3.0-beta). Engine 0.1.41, mod SDK 15.

### Added

- **Public lobbies on the Galactic Map.** Other HellForge players' Public lobbies show on the map, and you can join one
  from its squad marker. They are listed on Steam's lobby service, and only HellForge players see them. "List my
  Public lobbies on the Galactic Map" on the Mods page keeps yours off it (#3, #17, #24).
- **Play with strangers** (Settings > MULTIPLAYER), off by default. Off, only your Steam friends can join you, you can
  only join friends, and your Public lobby is not listed (#24).
- **Lobby privacy decides who joins:** Public lets in any HellForge player (with Play with strangers on), Friends only
  your Steam friends, and Invite only the people you invite. In-game invites and kicking work (#17).
- **Mod sync.** A join refused because your mods differ from the host's now shows a MOD SYNC prompt with each of the
  host's mods. DOWNLOAD AND RESTART fetches what it can, restarts with the host's mods, and the host invites you back.
  Your own Mods page is not changed. Mods HellForge can check itself download from any host. Mods that run code or
  carry unchecked data download when they are on HellForge's verified list, or from a Steam friend once you TRUST them
  past a warning. A stranger's you install yourself, and GET IT opens the mod's web page (#17, 15e54f1, 30bae0e).
- Mod sync downloads at several MB/s: 38 MB takes about 10 seconds instead of about 3 minutes (5fb79fe).
- A MOD SYNC card on the Mods page: share your gameplay mods with players who join, the mods you blocked, and the mods
  you downloaded (#17, #31).
- **Editor changes in co-op.** Every player keeps their own in-game editor changes, and joiners can edit too. Each
  machine loads what the others' changes need, so a friend's swapped vehicle weapon or hellpod payload shows instead of
  a purple question mark. "Everyone plays with my editor changes" on the Mods page (off by default) makes everyone play
  with the host's (0df8add).
- **Projectile swaps for every hand-held weapon's round:** ammunition options, charge and heat levels, magazine
  patterns and rounds feeds. In co-op a player's swapped or edited rounds fly and hit as theirs on every screen, armour
  penetration and damage included (#37, 6171237, 60dfddc, 63b66cc).
- **The game runs sandboxed** (Settings > Sandbox, on by default on Windows): at low integrity, with Steam reached
  through a broker. An installation with the old Windows Firewall rules gets the newer network block on its first
  sandboxed session, after one Windows prompt (#24, #31, #48).
- **In-game editor:** the HD2R Editor's Enemies pages (Terminids, Automatons, Illuminate, Structures, Other Entities:
  health, armor, damage zones, attacks and more for about 1,170 entities), its Spawning pages (difficulty, spawn
  rosters and compositions, each enemy's weight at level 11) and Demolition Templates, the Helldiver's main health and
  the Solo Silo's health (06a44ec, 73baf5b, c40cc6c, af1ad77).
- Editor: faction emblems on enemies, structures and other entities, difficulty icons ("D10 · Super Helldive"), and
  HD2R-style roster rows (#31, #32).
- Editor: the GL-15 Evictor, M90A, P-11, P-4, P-69, R-6 and SG-97 get their Projectile row, and so do the One-Two's and
  Arbitrator's underbarrels (2732b17).
- Editor: giving a weapon a second or third rate of fire binds a free input to Rate of fire, so the added rates can be
  picked in game. The Left and Right weapon function rows are gone (#37, #39).
- **All planets open: subfactions.** Planets get the war's subfactions (Predator Strain, Jet Brigade, the Illuminate's
  and the rest), with their flags on the war table. They are dealt planet by planet from a seed you type or roll in the
  launcher's GALACTIC WAR card: half of each enemy's planets get none, and SEAF allies fight on about one planet in
  eight. Each deal has a switch. Cyberstan and Oshaune keep their own (ea63b33, 1440557, #35, #38, #46).
- All planets open: Cyberstan's Megafactory missions, difficulties 4 to 11 (9adf5b1, #46).
- All planets open: missions on Meridia, Ivis, Moradesh, Calypso, Penta and Angel's Venture (#46).
- Setup and every session check for the Visual C++ 2012 and 2015-2022 x64 runtimes, and name Microsoft's download for
  the one missing (8b4985e).
- Editor: with HDR on in the game, the in-game editor draws in HDR too (HDR10 and scRGB), at the brightness Windows
  gives SDR content, instead of looking washed out (#53).
- Language packs: Japanese can be added to the game copy, so the game runs in Japanese instead of crashing when Steam
  is set to it. For now through the command line, `HellForge.Cli language-add --name japanese` (#73).
- **Sync Inventory** (Profile > Account sync) brings your own HELLDIVERS 2 account's inventory and progression into a
  profile, after one Windows prompt. A review then shows each category (level and XP, medals, requisition and samples,
  warbond and armory items, ship modules, weapon levels, ship name, tutorial) side by side, and nothing changes until
  Apply. Warbond unlocks come as on your account, every item of the warbonds you own, or none; which warbonds you own
  always follows the sync. Your choices are kept per profile. The game stays connected until you close it, and a sync
  that cannot read your progression fails and keeps the last complete snapshot (#45). Experimental: during a sync the
  normal game shows "Could not connect to Easy Anti Cheat network" after the login and closes itself; the sync is
  complete by then.
- Profile backups: every import or restore first saves the profile, the newest 10 are kept, and Profile lists them with
  Restore backup (#45).
- Crash reports: after a session ends in a crash, the Play page offers Save crash report, a zip for a GitHub issue with
  the versions, Windows, GPU, settings and mods, the crash note and the logs, scrubbed of Steam ids, names and paths
  (a crash dump only if you say yes). Every `session.log` now starts with those facts (#70).

### Changed

- Multiplayer needs Local PlayFab (#17).
- Local Stats (your in-game editor changes) is no longer listed on the Mods page and is always on. Friends never had to
  match it (#36).
- During a session the mods folder and HellForge's app folder are read-only, and the game cannot start other programs.
  A file that appears in a mod during play is listed at the end and that mod switched off (#24).
- The network block lets the game reach only HellForge's local backend, on one port. An older block is placed again on
  the next session, with one Windows prompt (#24, #31).
- A host's "X couldn't join" is a short note in the top right corner. The player who couldn't join still gets the full
  panel with the mod list (#34).
- The in-game editor shows the values on screen first, before it works out which mod holds each one (#34).
- Save logs to Desktop from a sandboxed session leaves out the game's AppData copy, saves and shader cache (#40).
- The launcher says HellForge runs the game locally with co-op over Steam, not "offline", and its tagline is "Local
  HELLDIVERS 2" (e224491, #31).
- Play asks Steam whether you own the game only when no check passed in the last 7 days on the same installation,
  Steam account and game build, so HELLDIVERS 2 no longer flashes as running in Steam at every launch. Setup and Check
  and repair always ask (#43, #69).
- Premium content (premium warbonds, Superstore items bought with Super Credits, and the Steam DLCs' gear) is in a
  profile only when your last Sync Inventory, for the Steam account signed in now, shows you own it. The unlock-all
  template no longer includes it (#45).
- Super Credits can't be earned, found on a map, imported or edited into a profile (#45).
- A new installation's first profile starts from the starter template instead of unlock-all (#45).
- Mods that recreate premium content follow your Sync Inventory: their weapons and stratagems are locked, and a
  cosmetic one isn't loaded, unless you own the original. The Mods page tags them PREMIUM or PREMIUM: LOCKED and says
  what is missing (#45).

### Fixed

- The F8 editor didn't show with RivaTuner, MSI Afterburner or another overlay running (#5, #44; c15be21, 32c1047).
- `IO_SharingViolation_File` on `steam_appid.txt` after a crash or hard reset blocked every later session (#6; c15be21).
- ReShade couldn't save presets or find its shaders and textures, and DLSS, XeSS or FSR libraries of another version
  stopped the game. Sessions now hold only the game's own files (#13; c15be21).
- A file in a mod's folder open in another program (an Excel sheet) blanked the Mods page and crashed the launcher
  (#18; c15be21).
- Linux: mods that build from source failed with "Access denied. (ziglang.org:443)". `hellforge-linux.sh` now fetches
  Zig before the network namespace starts (#20; c15be21).
- Resets in Local Stats were lost when another program held the file (32c1047).
- A "Network Error" after a start-up dialog stayed open for more than 3 minutes (#34).
- Difficulty 11: big city maps crashed the game as the mission launched (#51).
- The Steam ownership check failed in an installation folder with `[` or `]` in its name (#50).
- "Network block was not installed: Linked target path." didn't say which path. It names the link now (#50).
- Setup on a full drive blamed Steam's files instead of asking for space (e9e1d63).
- Rejoining could fail when the host answered before the join started (821aa23).
- The game crashed as it quit with a mod's added weapon, such as the R-40 Sightliner (#64).
- Mods together could add only 64 weapons and entities: in a large modpack the last ones were left out, such as a
  stratagem missing from the stratagem select. Now 192, the most the game's network allows (#79).
- "Required loopback/egress controls failed." stopped every session on some installations outside drive C: (or moved to
  another folder), where the network block had stopped holding after a restart. The session now places the block again
  by itself, with one Windows prompt, and a failed check says which part failed (#75).

### For mod makers

- SDK 14: `sync_state`, `sync_mod` and `sync_answer`, the MOD SYNC prompt's calls (#17).
- SDK 15: `stats_source`, whether the lobby plays with the host's stats or each player's own (0df8add).
- `HF_NOTICE_BRIEF` shows a notice as a short corner note (#34).
- A mod's manifest can give its web page as `"url"`, which MOD SYNC shows as GET IT (15e54f1).
- `HellForge.Cli mod-hash --mod <folder or zip>` prints a mod's content hash, as mod sync and the verified list use it
  (9f09153).
- Premium content: a weapon or stratagem a mod makes as a copy of a premium one is locked for players who don't own the
  original, and a manifest's `"premium"` list (`warbond:<id>`, `dlc:<name>`, `item:<mixId>`) declares other content a mod
  recreates or builds on ([docs/modding/concepts.md](docs/modding/concepts.md#premium-content), #45).

### For launcher developers

See [docs/external-launchers.md](docs/external-launchers.md).

- `play` and `settings` take `--sandbox yes|no`. It defaults to yes where the sandbox can run (Windows, with an engine
  built with the Steam bridge); elsewhere `play` runs unsandboxed even when `settings` prints `"sandbox": true` (#31,
  #48).
- `settings --strangers yes|no` turns Play with strangers on or off. It is saved in `mods\hellforge-mods.json`, and
  `play` has no option for it (#24, #31).
- `settings` prints `sandbox`, `steamBridge` and `playWithStrangers` (#31).
- `mods\hellforge-mods.json` gains `blocked`, `share`, `showEditedStats` and `listPublic` (#17, #24).
- `mods` still lists Local Stats (tag `local-stats`), and `mod-switch --id zz.local.stats --on no` is refused (#36).
- `launcher-settings.json` gains `subfactionSeed`, `dealSubfactions` and `dealSeaf`, which `play --war open` uses
  (1440557, #38).
- `play --full-ownership-check yes` asks Steam for this session even when a recent check holds. `result.json` gains
  `ownershipCheck` (`full` or `recent`) and, for a reused check, `ownershipConfirmedUtc` (#69).
- `languages` lists the language packs pinned for the supported build, and `language-add --name <language>` copies one
  from Steam's download into the game copy. `status` prints `languages`, the packs in the copy (#73).
- `logs --crash-report <file.zip> [--dump yes|no]` makes the crash report of a session that crashed, and `result.json`
  gains `report`, the opening facts of `session.log` (#70).

### For contributors

- CI runs `scripts/Test.ps1` on every pull request into `dev` or `main`, and `main` changes only by a release from
  `dev` (#29).
- A structure lint in CI, `py -3 scripts/lint/lint.py check` (#30).
- `HELLFORGE_MULTI_INSTANCE=1` runs two HellForge installations on one PC as two players, for co-op tests
  ([docs/multi-instance.md](docs/multi-instance.md), #24).
- The structure lint's known violations are fixed everywhere, so its baseline is empty: the mod loader, editor, Core
  and CLI, backend, session runner, launcher, generator, Steam bridge and stand-ins, with no change in behaviour (#54,
  #55, #56, #57, #58, #60).
- CI builds and tests the native code (`Build-Engine.ps1 -NoSteamApi`, `Build-Editor.ps1 -Test -SkipOverlayTest`), and
  an "Engine version" job warns when a pull request changes the engine and fails a release that ships it without an
  `EngineVersion` bump (#66, #68).
- Tests no longer use fixed ports, pipe names or sleeps, so two runs at once don't collide (#59, #71).
- This changelog, and a Changelog checkbox in the pull request template (#67).

## 0.2.0-beta (2026-10-22)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.2.0-beta)

### Added

- HellForge is open source under the GPL-3.0, with the engine's source in this repository. Mods made for HellForge may
  use any licence; the mod SDK, template and example mods are MIT-0.
- Setup works with the current Steam build: it downloads a patch (about 1.7 GB) that turns your own Steam copy into the
  build HellForge runs, and checks every file against Steam's hashes. If the patch fails or there is none yet, it falls
  back to Steam's own download of the supported build.
- Linux (experimental): setup runs under Proton. `hellforge-linux.sh` checks the programs it needs, finds Steam and the
  Proton prefix, and moves Steam's download of the game into the prefix ([docs/linux.md](docs/linux.md), #11).

### Changed

- Logs and the launcher's messages say `%USERPROFILE%` and `PC` instead of your Windows user folder and computer name.
- Save logs to Desktop scrubs every text file it packs, mods' and the game's logs included, and no longer packs Steam's
  `steam_api64.dll`.
- The launcher calls HellForge's block a network block, and no longer ends every session with "Firewall rules removed:
  unconfirmed".
- The Steam ownership check needs Steam to confirm the game. A check that failed to run used to pass. It runs on Linux
  too.

### Fixed

- New profiles didn't own the Orbital Precision Strike and the MG-43 Machine Gun, so buying them failed. Existing
  profiles get them too.
- Weapon levels on the profile page reset within a second of typing.
- The Discord button opened the old server.
- An installation folder with non-English characters in its name got no network block on some Windows languages.
- Linux: Steam's downloads under `ubuntu12_32`, `ubuntu12_64` or `steamrt64` weren't found.

### For mod makers

- Mod SDK 13: several mods (and HellForge) can hook the same game function, in order (`hook_ex`, `code_matches`,
  `read_code`).
- A mod guide, from a first mod to hooks ([docs/modding](docs/modding/README.md)).

### For launcher developers

- `HellForge.Cli` covers what a launcher needs with HellForge.exe closed: sessions, mods and cosmetic packs, profiles,
  settings and session logs ([docs/external-launchers.md](docs/external-launchers.md)).

## 0.1.13-beta (2026-10-21)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.13-beta)

### Added

- Mod-added content syncs between players: custom stratagems, barrages, support weapons, Pelicans and missiles get
  their state on every machine like the game's own.
- A refused join says why in game: a different HellForge version, or which mods differ.
- A friend whose game crashed mid-mission can join it again.
- Linux (experimental): HellForge runs under Proton, with the game kept off the internet by a network namespace. Setup
  still runs on Windows ([docs/linux.md](docs/linux.md), #1).
- `coop-diagnostics.log` in each session's logs records what this machine saw of mod-added content. Save logs to
  Desktop also packs the game's console log, and a crash note names the module the crash came from.

### Changed

- Silo missiles launch once, from the machine that owns the silo, and everyone sees the flight and the blast.
- Session start no longer rewrites unchanged mods or re-reads mod zips.
- The Mods page names HD2Runtime's mod template as a template instead of "no hellforge-mod.json".

### Fixed

- Mods that write files into their own folder made friends' modlists differ.
- A crash when a missile hit with its remote lying on the ground.
- Difficulty 11 was missing on some PCs (when Windows placed the game high in memory).
- The Integrated Extinguishers booster was missing from unlock-all profiles.

### For mod makers

- SDK 12: `notice`, a message the in-game editor shows the player.

## 0.1.8-beta (2026-10-21)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.8-beta)

### Added

- Lua mods through HD2Runtime: install Bingus Shared Loader and HD2Runtime 0.50.0 like any other mod, then the Lua mods
  made for them. HellForge makes every change, so the F8 editor shows what each Lua mod changed. HD2Runtime's custom
  stratagems and enemy controls don't run on HellForge. Lua mods are client-only.
- The Mods page warns when a Lua mod needs Bingus Shared Loader or HD2Runtime and it is missing, or HD2Runtime is too
  old.
- A MODS page in the F8 editor: HellForge mods and Lua mods, each with the values it changed. Values a mod set are
  marked blue (HellForge mods) or purple (Lua mods), and Reset goes back to the mod's value.
- Galactic War "All planets open": the frozen war with every planet open for a liberation, one faction per sector.

### Changed

- Setup finds the patch more reliably: it reads every Steam library, accepts a game with a Steam update queued or
  paused, and says so when Steam is busy with the game or the game is running.

### For mod makers

- SDK 11: events for heals, mission stats, weapon switches, explosions, bug holes and damage before it applies, and
  actions (heal, limbs, statuses, velocity, the Supply Pack, explosions, projectiles, the Pelican, kill credit, the
  mission timer, shot rules). SDK 10: `mods` lists the session's mods.

## 0.1.7-beta (2026-10-20)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.7-beta)

### Added

- Setup works with the current Steam version (build 25988413): it downloads a patch pack (about 1.7 GB) and patches
  your own Steam files into HellForge's game copy, instead of a 24 GB depot download. Your Steam installation is only
  read. Other game versions still use Steam's console download.

### Changed

- The game copy leaves out 19 depot files HellForge never uses (135 files instead of 154).

### Fixed

- Editor: weapons that fire an entity (the Breacher's charge, the Maelstrom's rockets) edited rows the weapon doesn't
  use. They now edit that entity's explosive, explosion and damage rows.

## 0.1.6-beta (2026-10-19)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.6-beta)

### Added

- Editor: many more fields, close to the HD2R Editor's set: underbarrel weapons, the K-9's rate of fire, plasma
  charge, sway and recoil for exosuit arms, emplacements and vehicle guns, explosion damage on damage zones, the
  armory's armor penetration, the Epoch's and Railgun's overcharge explosion and the Urchin's pulse.
- Editor: hellpod payloads, what a call-in's pod drops and how many.
- In co-op a joiner's editor shows the host's changes, read-only. The joiner's own changes come back after.
- Import settings from HELLDIVERS 2 (Profile page): your options and, if you like, your key bindings. Undo import takes
  it back.
- Vanilla Plus is bundled, on by default: beacons stick where they land, hellpods steer over any ground,
  reinforcements land at their beacon.

### Changed

- Attachment changes reach the running game (respawn or re-equip to see them).
- Presets carry pod slots, arm swaps and armory labels.
- The editor is easier to read: fire modes and rates sit together, choice popups' scrollbars show, and notes explain
  special values.
- Updating replaces older copies of the bundled mods. Old copies move to `mods-retired`, with their settings.

### Fixed

- F8 did nothing for some players with an overlay (Discord, RivaTuner, Overwolf, NVIDIA).
- Difficulty 11 could pick an Eradicate mission as its second mission.

### For mod makers

- SDK 9: `set_stat` and `copy_row`.

## 0.1.5-beta (2026-10-19)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.5-beta)

### Changed

- Windows Firewall is no longer needed. The network block lives in the Windows Filtering Platform and holds whether the
  firewall is on or off, so security suites and VPN kill switches no longer break it.
- Setup places the block and proves the game copy can't reach the internet before it finishes.
- Uninstall HellForge (Settings > Installation) removes the block, its shortcuts and the folder.
- Existing installations keep their firewall rules until Settings > Installation > Check and repair.

## 0.1.4-beta (2026-10-19)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.4-beta)

### Changed

- Editor: weapon reticles are picked by style, named with the weapons that have it, instead of Yes/No.

### Fixed

- Difficulty 11: opening the map crashed the game on missions with many objectives and a route.
- Editor: typing a number into a list of choices crashed the game.

## 0.1.3-beta (2026-10-18)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.3-beta)

### Changed

- Friends on different HellForge versions are told so and can't join each other.
- The launcher keeps the newest 10 sessions' logs.

### Fixed

- Co-op: a host could crash when a friend launched the Shredder Silo.
- Co-op: custom Pelican stratagems sat on the ground for the other players.
- Co-op: friends who ordered the same mods differently could get each other's stratagems, weapons and Pelicans.

## 0.1.2-beta (2026-10-18)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.2-beta)

### Added

- Steam Family Sharing: setup and sessions accept a game shared through Steam Family Sharing.
- The in-game editor works with DirectX 11 (`--use-d3d11`).

### Fixed

- Co-op: a friend's Shredder Silo missile and blast didn't show on the other screens.
- Co-op: a player whose game crashed couldn't join the lobby again until the host restarted.
- The Mods page counted Local Stats among the gameplay mods friends need.

## 0.1.1-beta (2026-10-18)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.1-beta)

### Added

- Launch options (Settings > Launch options), as in Steam: `--use-d3d11` starts the game with DirectX 11.
- Add mods... takes `.7z` as well as `.zip` and `.rar`.

### Fixed

- Co-op: a game crashed when a friend's Shredder Silo missile landed.
- Co-op: joiners kept their own values for mod stratagems instead of the host's.
- Co-op: friends with the same gameplay mods in a different order were refused.
- Cosmetic packs with a "VANILLA" or "Default" choice were refused.
- The in-game editor's category list didn't scroll when it didn't fit.

## 0.1.0-beta (2026-10-18)

[Release](https://github.com/SkyeShade/HellForge/releases/tag/v0.1.0-beta)

The first public beta: a local copy of HELLDIVERS 2 that runs against a local backend on your PC, co-op with Steam
friends, the in-game editor (F8), the Hell Forge difficulty (level 11), a Mods page, and a C mod SDK with docs and
examples.
