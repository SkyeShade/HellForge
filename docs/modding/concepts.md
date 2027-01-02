# How mods run

<!-- diataxis: explanation -->

This page is for mod authors who have made a first mod and are planning the next one. It covers the kinds of mods, the
manifest, when your code runs and on which thread, the three ways to change game data, how content is named, co-op,
load order, compatibility and limits.

## Kinds of mods

A mod is a folder in `<installation>/mods` (or a zip of one) with a `hellforge-mod.json`. What the folder holds decides
the mod's kind, and one mod can be several kinds at once (code with a data spec, say).

| Kind | What it holds | Guide |
|---|---|---|
| Code mod | C or C++ sources under `src/`, built by HellForge against the mod SDK (`hellforge_mod.h`) | this page, [content](content.md), [run time](runtime.md), [hooks](hooks.md) |
| Prebuilt code mod | a DLL instead of sources (closed source, or built with other tools) | [tools](tools.md#prebuilt-mods) |
| Stats mod | `hellforge-stats.json`: number changes by field name, no code | [stats mods](stats-mods.md) |
| Rewards mod | `hellforge-rewards.json`: what a finished mission pays, no code | [mission rewards](rewards.md) |
| Data mod | game patch files in `data/`, or a data spec (`hellforge-data.json`) HellForge builds from each player's own game | [data mods](data.md) |
| Native edits | the manifest's `native` section: a network field type widened, a component record's u32 set | [data mods](data.md#native-edits-in-the-manifest) |
| Cosmetic pack | the community's format (`manifest.json` and folders of patches), no `hellforge-mod.json` | [data mods](data.md#cosmetic-packs) |
| Lua mod | an HD2Runtime or Bingus Shared Loader mod; client only | [lua-bridge.md](../lua-bridge.md) |

## The manifest

```json
{
  "format": 1,
  "id": "yourname.liberator-tweaks",
  "name": "Liberator Tweaks",
  "version": "1.0.0",
  "description": "What it changes, in a sentence or two.",
  "icon": "images/icon.png",
  "url": "https://github.com/yourname/liberator-tweaks",
  "gameplay": true,
  "code": { "dll": "liberator_tweaks.dll", "sdk": 16 }
}
```

| Key | Meaning |
|---|---|
| `format` | always 1 |
| `id` | `owner.mod-name`: 1-64 lowercase letters, digits, `.`, `_`, `-`, starting with a letter or digit. It names the mod everywhere (its log, its content's identities, the modlist friends compare) and must be unique: two mods with one id load neither |
| `name`, `description` | what players see on the Mods page |
| `version` | raise it for every release; friends compare it |
| `icon` | optional: a PNG or JPEG in the mod folder; square looks best |
| `url` | optional: where players get the mod, an `https://` address of at most 200 characters (no `http://`, user name, port or spaces). The Mods page links it, and the in-game MOD SYNC prompt shows it as GET IT to a joiner who has to install the mod themselves. Any other address is left out; a bundled mod's is never shown |
| `gameplay` | default `true`: friends must run the same gameplay mods. Set `false` for cosmetic mods, which are not compared. A mod with stats or `componentWrites` is always gameplay; one holding only Lua patches is always cosmetic |
| `coop` | optional, `"shared"` or `"per-player"`. Shared mods must match on every machine; per-player mods stay on the player's PC and leave the modlist code. Without the field HellForge infers it: mods of stats or mission rewards alone, texture/sound/text-only patch mods, and Local Stats are per-player, everything else shared. `"shared"` always wins; `"per-player"` is refused when the mod has network field types or a data spec, since those change the wire or numbered resources |
| `coopLevel` | a non-negative whole number that replaces the mod's file hashes in the modlist code (`id\|coop\|<level>`; a bundled mod's `id\|bundled\|<level>`): players whose copies have the same level play together, whatever version each has. Bump it when a change alters what other machines see or need (added content, network messages, host-side logic, other stats or data the host's game uses), not for a fix that stays on one machine. A joiner without the mod still downloads the host's exact copy. A mod without it is compared by its files |
| `code.dll` | the DLL's file name; HellForge builds it from `src/` |
| `code.sdk` | the SDK version the mod needs (see [compatibility](#compatibility)) |
| `code.prebuilt`, `code.game` | for a mod that ships its DLL ([tools](tools.md#prebuilt-mods)) |
| `native` | declarative engine edits ([data mods](data.md#native-edits-in-the-manifest)) |
| `premium` | optional: Arrowhead's premium content the mod recreates or builds on, such as `["dlc:super-citizen-edition"]`. Players who do not own it get none of the mod's weapons and stratagems ([premium content](#premium-content)) |
| `requires`, `loadAfter`, `loadBefore` | optional: other mods this one cannot work without, and where it must load next to them ([required mods and load order](#required-mods-and-load-order)) |

A mod must change something: code, data, a data spec, stats or native edits. A manifest with none of them is refused.

### Required mods and load order

State only what your mod cannot work without. HellForge warns the player when a need is not met, and never blocks a
session for it:

```json
{
  "requires": {
    "owner.base-mod": { "minVersion": "1.2.0" },
    "owner.shared-lib": { "version": "2.0.0" },
    "owner.old-api": { "maxVersion": "0.9.9" },
    "owner.assets": {}
  },
  "loadAfter": ["owner.base-mod"],
  "loadBefore": ["owner.final-patch"]
}
```

| Key | Meaning |
|---|---|
| `requires` | an object: each key is a mod id, each value the versions that work. `{}` is any version, `version` one exact version, and `minVersion` and `maxVersion` bounds, both included. Give `version` alone, or one or both bounds |
| `loadAfter` | mod ids this mod must load after: it sits above them on the Mods page, so its changes win |
| `loadBefore` | mod ids this mod must load before: it sits below them |

- Each list names at most 32 mods, never the mod itself, and no id in both `loadAfter` and `loadBefore`.
- A field of the wrong shape, an unknown key in a requirement or a version HellForge cannot read refuses the mod, so a
  typo cannot hide a need.
- Versions are numbers separated by dots, with an optional `v`, `-beta.1` pre-release and `+build` tail, ordered as in
  [semantic versioning](https://semver.org): `1.2` equals `1.2.0`, and `1.0.0-beta` comes before `1.0.0`. An
  installed mod whose version is not of that form meets only `{}`.
- `requires` says nothing about order, and `loadAfter` and `loadBefore` say nothing about presence: a missing or
  switched-off mod in them is ignored. Add the mod to both when you need both.
- The Mods page marks the mod with NEEDS MODS or LOAD ORDER and says what is wrong. For a broken order it offers Fix
  order, which moves your mod. Two mods that each need to load after the other are both reported, with no fix.
- A mod in another group of the page (gameplay, per player, client only) cannot move past the group's edge, so an
  order across groups is reported without a fix.
- The fields are not part of the modlist code and change nothing in mod sync.

## When your code runs

```text
session start   HellForge builds the source mods, stages data mods into the game copy
game starts     the loader calls each code mod's hellforge_mod_init, in the order of mod ids    loader thread
                HF_EVENT_GAME_LOADED first: game.dll's code is ready (find functions, hook)     loader's watch thread
                then, in no promised order:
                  HF_EVENT_NETWORK_READY      network field types exist
                  HF_EVENT_PROJECTILES_READY  projectile and damage rows (yours too) exist
                  HF_EVENT_ENTITIES_READY     entity data loaded (again after a reload)
game running    game events (subscribe), on_game_thread callbacks, every update                 game thread
                hook detours: whenever the game calls the function                             the caller's thread
session end     HF_EVENT_SESSION_END (SDK 16): a stop from the launcher, or a normal quit       watch or quitting thread
```

`hellforge_mod_init(const HfApi* hf, HfMod* mod)` runs once, while the game is still starting. Register everything
there: content (`add_*`, `register_entity`), edits of existing content (`edit_entity`, `hf_set`) and event listeners
(`subscribe`, `on`). Keep the `hf` pointer; it is valid for the whole session. Mods are set up in the order of their
ids, the same on every machine, so what they add is numbered alike. Their edits then apply in load order.

Return 0 from `hellforge_mod_init` to stay loaded. Any other value marks the mod as not loaded, and `modloader.log`
says so. The DLL still stays in the game, though, and whatever it queued before returning still applies, so decide
whether to decline before you register anything.

Load events (`hf->on(mod, HF_EVENT_..., callback, user)`) come once each, in the order mods registered for them. A
callback registered after its event has happened is called at once. `HF_EVENT_ENTITIES_READY` comes again when the game
reloads its entity data. Game events and the game thread are covered in [run time](runtime.md).

Content is data, so it needs no timing. The loader applies definition blocks and `hf_set` whenever the game loads its
data, before `HF_EVENT_ENTITIES_READY` reaches any mod, and again after a reload. You never time an edit with an event;
events are for logic.

## Threads

Your code runs on three kinds of threads:

- The loader's threads. `hellforge_mod_init` runs on the loader's thread while the game starts, and the load events on
  its watch thread, which runs beside the game. Once `HF_EVENT_GAME_LOADED` has come, game-thread callbacks can run at
  the same time as a later load event (`HF_EVENT_ENTITIES_READY` after a reload, say).
- The game thread, which runs game events and `on_game_thread` callbacks. The game's own engine calls (sounds, spawns,
  package requests) come from it, so HellForge's actions are safe to call there. Called from any other thread, an action
  waits for the next game update and answers `HF_ACT_QUEUED`. Keep these callbacks short: they run every frame.
- Whatever thread the game uses. A hook's detour runs on the thread that called the function, often a worker thread.
  See [hooks](hooks.md#threads).

State shared between them needs the usual care: atomics, or a lock that is never held while calling into the game.

## Three ways to change the game's data

| | How | When it applies | Use for |
|---|---|---|---|
| Deferred edits | definition blocks (`HfEntityDef`, `HfEditDef`), `hf_set`, `hf_copy`, `hf_tag`, `hf_mount`, stats mods | whenever the game loads its data | content: almost everything |
| Live edits | `set_live` / `hf_live`, `set_stat`, `copy_row` | at once, for the session (`now`, on `respawn`, next `mission`) | changes during play: an editor, a mode switch |
| Direct writes | a mod's own rows (`projectile_row`, `damage_row`, `stratagem_row`, `difficulty_row`), its own entities' records (`hf_record`), `write` | when written | what the first two do not cover |

Deferred and live edits are checked against the game build's layout, refused with your source line when something does
not match, and reported when two mods change the same field. Direct writes are not checked, so getting them right is up
to you. A vanilla entity's record is the game's read-only data, and writing through `hf_record`'s pointer crashes the
game: use `hf_set` or `edit_entity` instead.

## Names and identities

- Content a mod adds is named, and its ids come from the name, so every player's game agrees on them without talking.
  `"pelican_gatling"` added by `yourname.pelican-support` is `yourname.pelican-support:pelican_gatling`. A full name
  with `/` or `:` (`"yourname/pelican_support/pelican_gatling"`) stays as it is, and a weapon's `unit` is a resource
  name, never changed. Prefix full names with your name and mod.
- Vanilla content has constants in `hellforge_content.h` (`HF_ENTITY_...`, `HF_ITEM_...`, `HF_STRATAGEM_...`), and the
  reference lists them all. `hf->find(kind, name)` resolves a name at run time (from a config file, or another mod's
  content).
- Fields have names: `HF_FIELD(Component, field)`, and `HF_FIELD_AT(Component, field, index)` for one element of an
  array. A misspelt name does not compile.
- Values carry their type: `HF_F32`, `HF_U32`, `HF_I32`, `HF_U8`, `HF_U16`, `HF_U64`. A value of the wrong type or out
  of range is refused.
- Content is numbered in the order of mod ids, not load order, so friends with the same mods in another order still
  agree.

## Co-op

- The modlist code. Before a friend joins, HellForge compares both players' **shared** gameplay mods: ids, versions and
  files (a source mod's sources, not a DLL). Any difference refuses the join, and both games say which mods differ; the
  joiner may then sync to the host's mods ([mods.md](../mods.md#playing-with-other-mods)). Cosmetic mods, packs, Lua
  mods, and per-player gameplay mods (stats-only, texture/sound/text-only patches, or manifest `"coop":
  "per-player"`) are not compared. Nor is the order: friends who order the same mods differently can play
  together, but where two mods conflict, a different one may win on each machine.
- Every machine runs its own mods. Each player's game runs the mods' code and data. A hit is applied by the machine
  that owns the target, and its damage events are raised there; a stratagem's activation is applied on its thrower's
  machine.
- The host decides some things. Actions marked "host" in the reference (statuses, explosions, projectiles, the mission
  timer, Pelicans) only work on the host. `hf->session(mod, &out)` gives the role: `HF_SESSION_SOLO`, `_HOST` or
  `_JOINER`. In co-op every player keeps their own Local Stats (the in-game editor's saved changes) unless the host
  shares theirs; `hf->stats_source(mod)` (SDK 15) says which.
- What travels between machines. New content travels as ids (stratagem types, projectile types), so a mod's content
  must exist on every machine, which the modlist code makes sure of. A network field type a mod widens is widened on
  every machine for the same reason.
- The mod channel (SDK 16). The same code mod on every machine can send messages (`send`; `HF_ON_MESSAGE`) and share
  a table the host owns (`share_set`, `share_get`, `share_row`; `HF_ON_SHARE`). Messages are at most
  `HF_MESSAGE_MAX` (1024) bytes and 64 a second per mod, in order per sender; nothing is sent in solo.
- Shared rows. Rows are per mod: keys are the mod's own, values at most `HF_SHARE_VALUE_MAX` (64) bytes, at most
  `HF_SHARE_ROWS` (512) rows. Only the host sets rows; every machine reads them, and a late joiner gets the whole table
  when it joins. `is_authority(entity)` says whether this machine simulates an entity, and
  `entity_of_network(network)` gives the entity a network id names on this machine now.
- Example: champions. The host's mod crowns some enemies and shares each crown by network id; every machine listens
  and dresses the entity it holds under that id. What the clients need travels in the value, never a decision they
  would compute differently:

  ```c
  typedef struct { uint64_t resource; uint8_t look, kind; uint16_t serial; } Champion;

  /* host: crown an enemy (its network id is the row's key) */
  Champion crown = {resource, look, kind, serial};
  hf->share_set(mod, network, &crown, sizeof crown);
  /* ... and when it dies or retires */
  hf->share_set(mod, network, NULL, 0);

  /* every machine: a row arrives, changes or goes */
  static void Shared(HfMod* mod, const HfEventInfo* event, void* user)
  {
      const HfShareEvent* row = (const HfShareEvent*)event;
      if (row->bytes == 0) return; /* gone: undress the entity bound to it */
      uint32_t entity = HF_API(mod)->entity_of_network(mod, (uint32_t)row->key);
      /* bind when the entity's resource matches; HF_ON_SPAWN says when it appears */
  }

  hf->subscribe(mod, HF_ON_SHARE, Shared, NULL, 0);
  ```

## Premium content

Arrowhead's premium content (premium warbonds, Superstore items bought with Super Credits, and the Steam DLCs' gear)
is a player's only when they bought it in the normal game. A player brings it into HellForge with Profile > Account
sync, which reads their own account and seals it to their PC and Steam account. A mod that ports premium content, or
builds on it, must follow that sync: it may not give premium content to players who have not bought it.

HellForge does most of this for you.

- **The session's backend locks copies of premium content.** A weapon, stratagem, pattern or attachment your mod
  makes as a copy of premium content is in a player's armory only when that player owns the original. Such a copy can
  be of a premium warbond's weapon, a Superstore weapon or the Super Citizen Edition's MP-98 Knight. The copy still
  exists on every machine, so friends with and without it play together; a player without it cannot equip it.
- **A copy of another mod's weapon follows that weapon's original,** up to 8 copies deep; a longer chain is locked. A
  mod added while the game runs follows the same rules.
- **Your items' ids must be new.** HellForge makes them from your names. An item whose id, or a child's id, is the
  game's own or a paid item's is refused, and the backend's log names your mod.
- **Declare what your mod recreates or builds on** in the manifest's `premium` list, when it is not a plain copy.
  Examples are a free weapon made to play like a premium one, a premium armour's look on a free armour, or a larger
  variant of a DLC weapon. Each entry is one of:

  | Entry | Owned when the player holds |
  |---|---|
  | `warbond:<id>` | any of that warbond's tokens (Helldivers Mobilize, `warbond:1929468580`, is everyone's) |
  | `dlc:super-citizen-edition`, `dlc:tr-117-alpha-commander`, `dlc:tr-40-gold-eagle` | any item that Steam DLC grants |
  | `item:<mixId>` | that item |
  | `any:<entry>,<entry>` | any one of the listed entries, such as `any:item:<token>,item:<token>` for a warbond's two tokens |

  A warbond's id is its key under `seasonPassDetails` in HellForge's progression data (`app/progression-data.json` in an
  installation, `data/progression-data.json` in the repository). A premium warbond sold on Steam, such as Steeled
  Veterans, is a `warbond:` entry. An `item:` entry also gates content newer than HellForge's game data: it is owned
  once the player's synced inventory holds that item. A `warbond:` entry needs a warbond the game data names, so
  `warbond:` with a typo is never owned.

  An `any:` entry lists two or more different entries and can't hold another `any:`. The list holds at most 32
  entries, and each entry an `any:` lists counts as one. A malformed entry, an unknown DLC or a nested `any:` refuses
  the mod.

  ```json
  {
    "format": 1,
    "id": "yourname.knight-carbine",
    "name": "Knight Carbine",
    "version": "1.0.0",
    "premium": ["dlc:super-citizen-edition"],
    "code": { "dll": "knight_carbine.dll", "sdk": 16 }
  }
  ```

- **What a player who does not own all of the list gets:** a gameplay mod still loads, so friends keep running the
  same mods. None of the weapons and stratagems it adds are in their armory. A cosmetic mod (`"gameplay": false`) is not
  loaded for them. The Mods page tags the mod PREMIUM, or PREMIUM: LOCKED for the selected profile, and its details say
  what is missing. A player who has not synced owns nothing premium.
- **Your code's own effects are yours to gate.** HellForge locks items, not logic: a code mod that recreates a premium
  booster's or armour passive's effect must not apply it for players without the content. Until the SDK has an
  ownership call, give such effects only to the items HellForge locks, or leave them out.
- **Code mods may not hook or write the ownership checks and paid purchases.** These are the game's checks of what a
  player holds, its login loadout check, and its Super Credit, Superstore and premium warbond purchases. The loader
  refuses such a `hook`, `write` or `write_u32_if`, and its log names the mod and the function.
- **A paid item the backend refuses is taken back.** The loader asks the session's backend which paid items the player
  may not hold. When the game holds one, through a mod's add or a changed reply, the loader removes it once a newer
  answer still refuses it. An item just bought survives, because the newer answer allows it.

Cosmetic packs in the community's format have no `hellforge-mod.json` and cannot declare premium content: ship a
premium look as a data mod with a manifest instead.

These checks run on the player's own PC. HellForge decides what is paid from an id list compiled into it, not from
the installation's catalogue. Its backend serves the catalogue's paid entries from that list and checks every reply
that gives an item, a mod warbond's purchases included. A session also refuses a backend that is
not the one it was built with. None of this stops a player who changes HellForge itself: a replaced session, or one
whose compiled pin was edited, starts any backend.

A code mod that patches the game without the SDK's calls also passes the loader's refusal. With no backend to answer,
the loader takes nothing back.

A difficulty's mission stratagem is never a paid one in the loader. How a joiner's game handles a mission group sent
by a changed host is not traced yet, so that path is open.

## Load order and conflicts

The Mods page lists mods top to bottom. The bottom mod loads first and the top one wins: its data patches get the
higher numbers, and its stats apply later. The in-game editor's Local Stats sits on top. Which change stays depends on
its kind:

- Stats files (stats mods, and Local Stats at boot) apply first, in load order: the later mod's value stays.
- Code mods' deferred edits apply after every stats file, in load order, so a code mod's edit stays over a stats mod's
  whatever their places.
- Live edits of one field stack: the editors' over Lua mods' over code mods' ([lua-bridge.md](../lua-bridge.md)).
- Network field types: two mods widening the same type do not both load. The later one by id is left out.
- Tags compose (each edit adds or removes one). Hooks chain ([hooks](hooks.md#several-mods-one-function)).

When two mods' SDK edits change the same field, both mods' logs and `modloader.log` report it with the other mod's
source line, and both mods stay enabled. A stats file's conflict is reported in the later mod's log and on the Mods
page.

## Compatibility

- SDK versions. The manifest's `code.sdk` is the SDK the mod needs. A HellForge with an older SDK refuses the mod
  ("needs HellForge mod SDK 17; this HellForge provides SDK 16"), and newer ones load it. Functions are only ever added
  at the end of `HfApi`, so a mod built for SDK 6 runs on SDK 13. In code, check what you use:

  ```c
  if (hf->version < 6) return 1;   /* hf_record, edit_entity, HF_API */
  /* a call added later: is it in this loader's table? */
  if (hf->size < offsetof(HfApi, add_stratagem_category) + sizeof hf->add_stratagem_category) return 1;
  ```

- Structs grow too. Zero-initialise them and set `size` (`HfWeapon gold = {sizeof gold};`), and fields added later read
  as unset.
- The game build. HellForge runs one game build (25480438), so the field layouts and addresses in the SDK hold. The
  generated headers carry the layout, and a field from another layout is refused. Every HellForge that changes the SDK
  rebuilds source mods, so a mod keeps working as long as the names it uses exist.

## Limits

These limits are for all mods together:

| What | Room |
|---|---|
| New entities and weapons | no number of HellForge's own: the game's entity map, about 2,187 rows free ([content](content.md#other-rules)) |
| New projectile types | 1,024 (types 351 and up) |
| New damage types | 512 (ids 650 and up) |
| New explosion, beam and arc types | 512 of each |
| New stratagems | 48 (types 150 and up) |
| New attachments | 4,096, weapon patterns among them |
| Cards on one weapon's customize screen | 127, and 64 on one tab, its base's among them ([content](content.md#attachments-of-your-own)) |
| New behaviours | 8 |
| New abilities | 8 |
| Selection headings | 28 |
| Difficulty 11 | one mod |
| Packages held | 64, with the ones HellForge loads for references and abilities |
| Hooks | 16 per function and 1,024 functions, HellForge's own included |
| Event listeners, `on_game_thread` callbacks | 128, 16 |

A definition block can own or change 8 components and have 8 mounts, with no limit on blocks. An `add_*` call that
would pass a limit returns 0 (`hook` returns non-zero), and the mod's log says why.

## Safety

A code mod runs inside the game with the player's permissions, and the loader does not catch its crashes: a crash in
your code ends the game, and `modloader.log` names where it happened ([debugging](debugging.md#crashes)). Players should
only enable code mods from people they trust. Everything runs in HellForge's own local copy; the normal game is
never touched.

Next: [Stats mods](stats-mods.md), number changes without code.
