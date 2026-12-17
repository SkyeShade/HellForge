# Patterns

<!-- diataxis: how-to -->

A pattern is a look a player picks for a weapon in the armory, or for the Pelican, the hellpod or a vehicle in the ship's
hangar. `hf->add_pattern` (SDK 18) adds one of your own: a copy of a vanilla pattern under an id of its own, with the
textures you swap in. The player holds it from the start.

## Contents

- [What a pattern is](#what-a-pattern-is)
- [Adding one](#adding-one)
- [Bases](#bases)
- [Textures](#textures)
- [Where it shows](#where-it-shows)
- [Limits](#limits)

## What a pattern is

A vanilla pattern changes a model's materials. For each material it sets up to four textures:

| Texture | What it holds |
|---|---|
| `material_lut` | the material's colour table: a row for each zone, its base colour in column 0 |
| `pattern_lut` | the pattern's colour: a 3 x 1 RGBA16F lookup texture, the colour in its first texel |
| `pattern_masks_array` | where the pattern colour goes: a greyscale mask painted on that model's UV map |
| `decal_sheet` | the decals |

The two kinds use them differently:

- **A weapon paint** sets `material_lut`s only, one for each material of every weapon it covers. Forest Camo names 8
  different ones. A weapon pattern of your own is recoloured copies of those, swapped in.
- **A unit skin** sets a `material_lut`, a `pattern_lut` and a mask for each material: the camouflage comes from the
  material LUTs and the mask, the stripes and trims from the pattern colour. A new colour on the base's shapes needs only
  a `pattern_lut`; a new shape needs a mask of your own for each model, painted on its UV map.

## Adding one

Call `add_pattern` from `hellforge_mod_init`. It returns the pattern's id, or 0 with the reason in your mod's log.

```c
#include "hellforge_mod.h"

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (hf->version < 18) return 1;
    static const float swatch[][3] = {{0.6f, 0.35f, 0.1f}, {0.1f, 0.1f, 0.1f}};
    /* a weapon pattern: two of Forest Camo's material LUTs (your log names all of them) and your recoloured copies */
    HfTextureSwap luts[] = {
        {0x6C93BF50B44EFBEEull, hf->resource_hash("yourname/your_mod/patterns/tiger_6c93")},
        {0x72BA1E791ED0A166ull, hf->resource_hash("yourname/your_mod/patterns/tiger_72ba")},
    };
    HfPattern tiger = {sizeof tiger};
    tiger.base = 0x8F739A74;                         /* Forest Camo, a weapon paint */
    tiger.name = "yourname/your_mod/tiger";          /* its id: the thin hash of this */
    tiger.name_text = "Tiger Stripe";
    tiger.description = "Orange and black.";
    tiger.swaps = luts;                              /* add_pattern copies these */
    tiger.swap_count = 2;
    tiger.colours = swatch;
    tiger.colour_count = 2;
    if (hf->add_pattern(mod, &tiger) == 0) return 1; /* weapons NULL: every weapon offering Forest Camo */
    /* a Pelican skin: Forest Camo's shapes, your stripe colour */
    HfPattern pelican = {sizeof pelican};
    pelican.base = 0xD1D0318D;                       /* the Pelican's Forest Camo */
    pelican.name = "yourname/your_mod/tiger_pelican";
    pelican.name_text = "Tiger Stripe";
    pelican.pattern_lut = hf->resource_hash("yourname/your_mod/patterns/tiger_stripe");
    pelican.colours = swatch;
    pelican.colour_count = 2;
    return hf->add_pattern(mod, &pelican) ? 0 : 1;
}
```

| Field | Value |
|---|---|
| `base` | the vanilla pattern it copies, by id ([bases](#bases)); a default skin changes nothing and is refused |
| `name` | unique, prefixed with your name and mod; the pattern's id is its thin hash |
| `name_text` | its name on the card; NULL keeps the base's. Hangar names are shown in upper case, as the game's are |
| `description` | a weapon pattern's description; NULL keeps the base's |
| `pattern_lut` | a unit skin's pattern colour, put in place of every `pattern_lut` the base sets; 0 keeps the base's (weapon paints have none) |
| `swaps`, `swap_count` | up to 16 textures the base names, each replaced by yours (material LUTs, masks, decals) |
| `colours`, `colour_count` | the swatch on its card, 1 to 8 linear RGB colours; NULL keeps the base's |
| `weapons`, `weapon_count` | a weapon pattern's weapons, up to 16 loadout ids, vanilla or `add_weapon`'s; NULL: every weapon offering the base |

Once the game has its tables, your mod's log lists each texture the base sets, by material override (and for a unit
skin, by collection), so you know what to swap:

```text
add_pattern(yourname/your_mod/tiger): its base sets material_lut 6c93bf50b44efbee (material override at +0xc8)
add_pattern(yourname/your_mod/tiger_pelican): on collection 9 its base sets pattern_masks_array 93b5d3618946cc4d (material override at +0x0)
```

## Bases

The base decides what the pattern is for.

- **A weapon paint** makes a weapon pattern, offered in the armory's pattern slot. The game has 12 paints, each offered
  on every weapon that takes paints:

  | Id | Paint |
  |---|---|
  | `0x80FBE63D` | Default |
  | `0xBD04CA8C` | Helldiver Classic Solid |
  | `0x94685290`, `0x5D125795` | Arctic Solid, Arctic Camo |
  | `0x82C32409`, `0x46A140E2` | Desert Solid, Desert Camo |
  | `0x680145DE`, `0x8F739A74` | Forest Solid, Forest Camo |
  | `0xC5F23640`, `0x96F3BBDE` | Urban Solid, Urban Camo |
  | `0xB89373ED`, `0x5B8B77CB` | Night Solid, Venus Solid |

- **A unit skin** makes a skin of every collection that has the base. A skin's id is shared by a family of models, so
  one call covers the whole family. Forest Camo, for instance:

  | Id | Family |
  |---|---|
  | `0xD1D0318D` | the Pelican |
  | `0xB9F05F72` | the hellpod and its weapon rack |
  | `0xAC94B70C` | the exosuits: Patriot, Emancipator, Lumberer, Breakthrough |
  | `0xAAD7AF74` | the FRVs and the tanks |

  Each model of a family has its own deltas and masks: the log lists the base's textures for each collection, so a
  mask swap names each model's mask.

## Textures

Your textures must be loaded whenever a pattern may be drawn: put them in a session package of your mod's data
([packages of your own](data.md#packages-of-your-own)). The base's own textures load with the base's package, which
HellForge loads for your pattern too.

A colour of your own is a copy of one of the base's LUTs with its colour changed (the `lut` edit,
[textures](textures.md)). Column 0 of a `material_lut` is each zone's base colour; the first texel of a `pattern_lut` is
the pattern colour. A shape of your own is a greyscale PNG painted on the model's UV map, at the base mask's size (most are
256 x 256), in the base mask's category:

```json
{ "format": 1, "patches": [{ "package": "yourname/your_mod/patterns", "load": "session", "resources": [
  { "type": "texture", "copy": "0x6C93BF50B44EFBEE", "name": "yourname/your_mod/patterns/tiger_6c93",
    "lut": { "columns": { "0": [0.6, 0.35, 0.1] } } },
  { "type": "texture", "copy": "0xE1E99847592231E2", "name": "yourname/your_mod/patterns/tiger_stripe",
    "lut": { "columns": { "0": [0.6, 0.35, 0.1] } } },
  { "texture": "patterns/tiger_pelican.png", "name": "yourname/your_mod/patterns/tiger_pelican_mask",
    "format": "bc4", "category": "0x8C3BB092" } ] }] }
```

`tests/in-game/pattern-probe` is a whole mod of each kind, in magenta.

### Camouflage shapes on weapons

A weapon paint's camouflage is drawn from one layer of a shared array texture, `customization_camo_tiler_array`
(`0xF8B2508E99FB9F28`: 256 x 256, RGBA8, 5 layers on game build 25480438), tiled over the weapon's second UV map. The
paint picks the layer in its `material_lut`, on the zone rows that carry camouflage (row 1 on the AR-23):

| Column | Holds |
|---|---|
| 16, 17, 18, 19 | the camouflage's four tones; the layer's red, green and blue each blend the next tone in |
| 21 | red: contrast, green: offset (the tones are `clamp((layer - 0.5) * contrast + offset)`), blue: tiling, **alpha: the layer**; a negative layer is no camouflage |

Urban Camo uses layer 1 (`[216.625, -1, 1.2, 1]`), Arctic Camo layer 3 (`[216.625, -0.99, 5, 3]`). A four-value LUT
cell sets alpha too, so a copy of a camouflaged paint's LUTs can take another layer:

```json
{ "type": "texture", "copy": "0xBEAA6A092DDE05D8", "name": "yourname/your_mod/patterns/tiger_beaa",
  "lut": { "rows": { "1": { "21": [216.625, -1, 1.2, 5], "16": [0.6, 0.35, 0.1], "17": [0.05, 0.05, 0.05] } } } }
```

A shape of your own is a layer added after the game's five with a texture `edit` ([data specs](data.md#edit)), so
layer 5 is your first. Each channel of a layer is a soft mask. The high contrast makes a sharp edge where it crosses
about 0.5, so paint the shapes with blurred edges (a distance field is best). The layer repeats over the weapon, so
make each edge match the opposite one.
The array is in six of the game's archives; list them all:

```json
{ "archives": ["18235e0c9ec0e636", "7abbdd092bcd1bd9", "9aac8a3a538ce3b7", "b18d1859b2cc7be1", "ec0e8f0acb09d2c3", "fd920bc44f454116"],
  "resources": [{ "type": "texture", "edit": "0xF8B2508E99FB9F28", "layers": ["patterns/tiger.png"] }] }
```

Every mod that adds layers replaces the whole array, and the top mod's wins: two mods with shapes of their own need to
be one mod, or one of them loses its layers.

## Where it shows

- **Weapons.** The pattern's card is in the pattern slot of each weapon it is on, a reward of the weapon's first
  mastery level as the game's first paints are. Mods' copies of a weapon offering the base take it too.
- **Secondaries and support weapons.** The game gives them no paints. HellForge gives each one the game's 12 paints,
  held from the start, and a paint package with them as its only rewards. So a secondary takes a weapon pattern as a
  primary does, and so do mods' copies, each with a package of its own. A support weapon takes it too, filed after
  its paints and held with its stratagem. One whose paints the catalogue has no room for takes no pattern either.
- **When they get them.** The paints need a mod that adds a weapon (`add_weapon`). In a session without one, these
  weapons get none and `modloader.log` says so.
- **Without the larger arrays.** When the game keeps its own 4,096 catalogue items, only a weapon that a pattern of
  a game paint names in `weapons` gets the paints. The backend's log says so. Mods' attachments get their room before
  the paints.
- **Opening the screen.** The Armory shows CUSTOMIZE on primaries only, so a mod opens it for a secondary or support
  weapon ([paints on secondaries](../internals-arrays.md#paints-on-secondaries)).
- **Entity copies of support weapons.** A stratagem's weapon made with `add_entity` and `own_all = 1` gets a paint
  package of its own, the game's paints and the patterns, all held from the start. Without `own_all` it shares its
  base's record and takes no paints of its own.
- **The hangar.** Ship Management's Vehicle Customization lists the Pelican, the hellpod and every vehicle, each with
  its patterns.
- **Picks.** A pick saves as the game's patterns do and is kept across sessions. Without the mod, the weapon or vehicle
  draws its default look, and its hangar row shows no swatch until another pattern is picked; with the mod back, the
  pick is back.
- **Co-op.** A mod with patterns is shared, so friends have it too. The Pelican always wears the host's pick.

## Limits

| Limit | Value |
|---|---|
| Weapon patterns and attachments, all mods | 1,024 ([attachments](content.md#attachments-of-your-own)) |
| Unit patterns, all mods | 128 |
| Mods' patterns on one weapon | 48 with the mod loader's longer customize list (game build 25480438), else 16: the game's screen holds 64 entries over five slots |
| Skins in one collection | 24 in all, the game's 16 to 19 among them: the hangar list shows no more |
| Texture swaps, swatch colours | 16, 8 |

A pattern past a limit is left out, and the mod's log (or the backend's) says which and why.
