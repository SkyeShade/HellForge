# Selection headings

<!-- diataxis: how-to -->

This page is for code mod authors who want their stratagems, or vanilla ones, under headings of their own in the
stratagem selection screen. It goes with [Content](content.md), which covers [stratagems](content.md#stratagems)
themselves.

## Headings of your own

Stratagems can sit under headings of their own in the selection screen (SDK 8). A heading changes only where a
stratagem is listed: `category` still sets its HUD and ping colours. `examples/mods/stratagem-categories` registers two
headings and puts three stratagems under them:

```c
HfStratagemCategory category = {sizeof category, .name = "experimental", .title = "Experimental", .sort_order = 10};
uint32_t experimental = hf->add_stratagem_category(mod, &category);
category.name = "fire_support"; category.title = "Fire Support"; category.sort_order = 20;
uint32_t fireSupport = hf->add_stratagem_category(mod, &category);
if (!experimental || !fireSupport) return 1;

/* A blue support weapon and a green defensive sentry share one menu heading without changing their colours.
 * selection_order puts the sentry first although it is added second (equal orders keep call order). */
HfStratagem mg = {sizeof mg, .base = HF_STRATAGEM_MG43_MACHINE_GUN, .name = "experimental_mg",
    .title = "Experimental Machine Gun", .selection_category = experimental, .selection_order = 2};
HfStratagem sentry = {sizeof sentry, .base = HF_STRATAGEM_AG16_GATLING_SENTRY, .name = "experimental_sentry",
    .title = "Experimental Gatling Sentry", .selection_category = experimental, .selection_order = 1};
```

- Register a heading before the stratagems that use it.
- Headings follow the vanilla sections, lowest `sort_order` first (equal ones by name). Inside one heading,
  `selection_order` decides, lowest first; equal ones follow the order of their stratagem types, which follow the
  mods' set-up order (by mod id) and each mod's `add_stratagem` calls. Empty headings are hidden.
- A short name becomes `<mod id>:<name>`, so two mods' `"air_support"` are two headings. Mods share one heading by
  registering the same fully qualified name with an identical definition; a conflicting title or order is refused.
- A heading's `title` is required, UTF-8, under 192 bytes.
- There is room for 28 headings across all mods. `selection_category = 0` keeps the vanilla section.
- Handles are for the session only; never save them.

## Vanilla stratagems under your headings

`place_stratagem` (SDK 23) lists a vanilla stratagem under one of the headings. A mod can sort the whole selection
screen its own way, such as Eagles, Orbitals, Sentries and Support Weapons in place of Offensive, Supply and
Defensive. `set_stratagem_icon` gives a vanilla stratagem an icon of the mod's:

```c
HfStratagemCategory heading = {sizeof heading, .name = "eagles", .title = "Eagles", .sort_order = 10};
uint32_t eagles = hf->add_stratagem_category(mod, &heading);
if (hf->size < offsetof(HfApi, set_stratagem_icon) + sizeof hf->set_stratagem_icon || !eagles) return 1;
hf->place_stratagem(mod, HF_STRATAGEM_EAGLE_STRAFING_RUN, NULL, eagles, 1);
hf->place_stratagem(mod, HF_STRATAGEM_EAGLE_AIRSTRIKE, NULL, eagles, 2);
hf->set_stratagem_icon(mod, HF_STRATAGEM_EAGLE_AIRSTRIKE, "yourname/your_mod/icons/eagle_airstrike");
```

- Both are experimental. Still to be checked in the game: an emptied vanilla heading being hidden, controller
  navigation across the headings, and the icon on the HUD and the beacon.
- Both are for `hellforge_mod_init`, and for the game's own types (1 to 149); a mod's own stratagems take
  `selection_category` and `icon` in `HfStratagem`.
- A vanilla heading with nothing left under it is hidden. Moving every vanilla stratagem out of Offensive, Supply and
  Defensive leaves only your headings, in their `sort_order`.
- Under a heading, `selection_order` decides; equal orders go by type, so vanilla stratagems come before mods' ones.
- Only the listing changes. The HUD, beacon and ping keep the stratagem's colour (its `category`), and saved loadouts
  keep their stratagems.
- One mod per vanilla stratagem: a second mod placing it under another heading, or giving it another icon, is refused
  with a line in its log. The same placement or icon again is fine.
- The icon is a data spec `icon` entry ([Icon](content.md#icon)), red where it takes the category's colour. The HUD shows it too.
  Mod stratagems copying that vanilla one keep the game's icon unless they name their own. An icon named but not built
  crashes the game.
- A stratagem players cannot pick is not listed, wherever it is placed; the mod's log says so.

The same call places another mod's stratagem, by the name its `add_stratagem` gave it and type 0, such as
`hf->place_stratagem(mod, 0, "giblett/amw20_apex/apex", eagles, 3)` (the adding mod's log names each one). It applies only where that mod leaves
`selection_category` at 0, so a mod's own heading always wins. A name no installed mod adds changes nothing.

More on headings: [stratagem-categories.md](../stratagem-categories.md).
