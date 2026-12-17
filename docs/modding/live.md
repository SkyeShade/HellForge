# Mods that change while the game runs

<!-- diataxis: how-to -->

HellForge can change a running session's mods without a restart. It does so when a player switches a mod on or off on
the Mods page during a session, and when mod sync gives a joining player the host's mods (**APPLY AND JOIN**,
[docs/mods.md](../mods.md#changing-mods-while-you-play)). This page is for mod authors: what HellForge does with your
mod then, and what a code mod must do to take part.

This is experimental. Players opt in (Settings > Experimental > Change mods without restarting, off by default), and
what follows may change between HellForge releases. Test your own mod in game before you declare `"live": true`, and
expect a restart in some cases: [Content added live](#content-added-live) says which.

A change is one transaction. The session's backend plans the whole difference, the in-game loader checks all of it, and
then makes it, or refuses all of it and leaves the game as it was. A refused change waits for the next session, so a
mod that does not take part still works: it just needs a restart to change.

## Which mods change live

| What the mod has | Live? | How |
|---|---|---|
| stats (`hellforge-stats.json`, `componentWrites`) | yes | the stats layer: each line keeps its place in load order |
| `"own": true` stat lines | yes | the entity gets its record of its own (new spawns take it); refused when HellForge already holds a field of that record |
| network field types | yes | widened (or narrowed back) at once |
| game patches and data specs | yes | one package for the change; replaced resources are overridden by name |
| code with `"live": true` (SDK 16) | yes | set up and taken out while the game runs, as below |
| code without `"live"` | no | next session |
| Lua mods, cosmetic packs | no | next session (they are not part of mod sync either) |
| a `premium` list the player's synced account does not own all of | no | next session, which loads it with its weapons and stratagems locked ([premium content](concepts.md#premium-content)); a mod already running keeps the lock it started with |

Everything happens only while no friend is in the game, on the ship or the title screen (stats alone also in a mission).

## A code mod that opts in

Declare it in the manifest, with SDK 16:

```json
"code": { "dll": "my_mod.dll", "sdk": 16, "live": true }
```

Then your mod may be set up after the game has started, and taken out before it ends:

- **`hellforge_mod_init` may run while the game runs.** `api->load_phase(mod)` says which: `HF_LOAD_BOOT`, or
  `HF_LOAD_LIVE`. Register content, events and hooks exactly as at boot. `on()` calls you back after your init returns,
  not inside it. Every load event that already fired (`HF_EVENT_GAME_LOADED`, `ENTITIES_READY`, `NETWORK_READY`,
  `PROJECTILES_READY`) is delivered to you in the order the game fired it, once the whole change is checked.
- **`HF_EVENT_MODS_CHANGED`** reaches every mod after a change. Read `mods()` and `content()` again if you show them.
- **Taking out.** HellForge removes everything you made through the API: game-thread callbacks, event listeners, queued
  actions, shot rules, hooks (`unhook` takes one out yourself), `api->write` changes, stats and field edits. It puts
  `api->write` changes back newest first, and leaves alone bytes someone changed since. What you started outside the
  API, stop it in the optional export:

  ```c
  HF_MOD_EXPORT int hellforge_mod_unload(const HfApi* api, HfMod* mod, uint32_t reason); /* HF_UNLOAD_REMOVE or _REPLACE */
  ```

  Return 0 once your threads and timers are stopped. Without the export, HellForge takes the mod out only when none of
  its own threads still runs. Your DLL is never unloaded (a thread may still be returning into it), so a new version is
  a new file (HellForge loads each build from its own path).
- **Writes outside `api->write`** (a raw `memcpy` into game code) cannot be put back: a mod that made one is never taken
  out live.
- **Use `api->write`'s result** in a game-thread callback or a hook's detour. HellForge knows whose write it is from
  where the call returns; a call the compiler turns into a tail call (a function that ends with it) returns elsewhere.
  From your init, an event callback or a helper of your own, HellForge still finds you. From a game-thread callback or
  a detour it cannot, and that write is not put back when the mod is taken out.

## Content added live

What a live mod registers is numbered as a fresh start of the session's mods would number it:

- Code mods are set up in the order of their ids.
- Each one's stratagems, projectiles, damage types, behaviours and abilities are numbered in its call order.
- Weapons and entities are numbered by their resource ids.

Friends with the same mods therefore number them alike, as co-op needs.

A number that a mod taken out this session held goes to whatever a fresh start numbers there. Another mod's stratagem,
projectile, damage type, behaviour or ability takes it over, so a player whose content mods differ from a host's takes
the host's live. A stratagem's number passes only while the game holds none of the old stratagem's packages, which on
the ship it does not; the loadout screen must be closed. A weapon's or entity's number stays the removed mod's until the
next session.

The change is refused (a restart) when the number is not free:

- another mod that stays holds it
- a weapon or entity taken out held it
- a mod that stays edits that row by its number (`set_field`, `set_live`)
- a mod back this session would get a number other than its own old one

A new version of your mod that registers the same names again keeps its old numbers; entries under other names take
them over as another mod's would.

When a mod projectile, damage type or explosion changes number, F8 matches saved choices by mod and registered
name. It closes stale pickers and drops pending choices that no longer refer to the same entry. Pick them again
before applying. On a copied projectile, fill status slots from the first slot onward. Clear later slots first
if resetting a slot or changing the damage source would leave a gap.

New items are owned at once (the catalogue's copies of the base's items, as the backend makes them at login). A copy
is owned only when the player holds what it copies, so a copy of premium content they lack stays locked. What a mod
taken out registered stays in the game's memory, so nothing that still holds it breaks. But it leaves `content()`,
`find()`, the items you own and the loadout. A removed stratagem leaves every loadout, since a host that lacks it would
crash on receiving it.

A level 11 difficulty without larger maps or extra objectives is added live; the game offers it once no menu is open.
Larger maps (Hell Forge) need the buffers the game makes once as it starts, so they need a new session, and so does
taking a difficulty out.

## Data

The change's game data (your `data/` patches and your data spec's output) is written as one package, which the game
loads by id. A resource the game has not loaded keeps its name. One it has loaded (the game's own, or another mod's)
gets a name of its own in the package, and the game's lookups of the old name are pointed at it.

Objects already in the world
keep what they loaded until they are made again: a respawn, or the next mission. Taking a data mod out points the names
back at the bytes of the mods that stay, or the game's own.

## Testing it

Switch your mod on and off on the Mods page while a solo session is on the ship. The console says what changed; the
session's `backend/live-mods.log` and `modloader.log` say what the loader did, and why it refused a change.

## Publish an editable settings group

Use `HfProviderDef` during `hellforge_mod_init` to publish local mod settings for the editor. Look up
`HF_PROVIDER_API_EXPORT` in the running mod loader. Check that it returns the `HfApi` table passed to the mod,
and that the size covers each method used. A different development build may have appended other methods.

The loader copies the group and its fields. Keep their keys stable; a generation identifies only this registration.
To place these fields on an existing entity page, set `target_kind` to `HF_KIND_ENTITY` and `target` to its exact
resource ID. An optional `target_section` names a section by key. This does not create a new page.

- Mark Boolean, signed integer, unsigned integer and finite decimal fields with `HF_PROVIDER_EDITABLE` to accept
  edits. `HF_PROVIDER_BOUNDED` checks the supplied bounds. Steps are display hints. Key and content-reference fields
  are read-only in this interface.
- For an editable enum, supply an `HfProviderEnumDef` under `HfProviderDef.enums` for the field. Declare 1–32 options
  with distinct labels and exact unsigned IDs. An enum group may have up to 16 option lists. The loader copies them;
  `provider_enum_choice` reads a list for one exact generation and revision. Check that `HfApi.size` covers that
  callback; earlier provider loaders do not have it. The chosen ID may be zero.
- Set `HF_PROVIDER_AUTO` to use the mod's default policy. An explicit zero uses `HF_PROVIDER_PRESENT` instead.
  Leave the flags at zero when a default, configuration or observed value is unavailable.
  F8 shows the observed value when available. A configuration without readback is labelled as configured, not current.
  Set `HF_PROVIDER_ALLOW_AUTO` if the callback handles the default policy. Reset then sends `HF_PROVIDER_AUTO`.
  Otherwise, Reset sends the declared default as a typed value when it is valid for editing.
- Delete on an item field discards its draft or stages a reset. Reset to Defaults also stages resets for known mod
  overrides. Apply writes staged resets; clearing the input does not reset it.
- In `HfProviderApply`, validate every edit together before changing anything. Publish the entire configuration as
  one change and return 1, or leave it unchanged and return 0. The callback runs on the game thread; keep it short.
  Do not keep pointers to the batch after returning.
- Report when the consumer takes the change separately from whether it saved. Use unknown when either is unknown.
  After a consumer reads the new configuration, call `provider_report` with its generation and committed revision.
  The editor can then show the observed values. Reports from an older revision are refused.

There is one pending edit batch per group and room for 128 registered groups across the session. Ticket receipts are
kept for recent requests; once a finished ticket leaves the queue, polling it returns 0. No engine record is written
or saved by the provider API itself. It does not change a weapon's firing mode or replicate settings to other players.
