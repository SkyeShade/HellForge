# Projectiles and damage

<!-- diataxis: how-to -->

A weapon fires projectiles, and each projectile deals a damage type. Both are rows in tables the game keeps: a
projectile row holds speed, gravity, lifetime, effects and the damage id it deals; a damage row holds standard and
durable damage, armour penetration and status effects. `add_damage` and `add_projectile` (SDK 3) copy a vanilla row
under an id of its own, so changing yours changes no vanilla weapon.

`examples/mods/talon-liberator` adds all three: a damage type with five times the LAS-58 Talon's damage, a projectile
that deals it with a blue look, and a Liberator that fires it with the LAS-16 Sickle's sound.

```c
HfDamage heavy = {sizeof heavy};
heavy.base = HF_DAMAGE_LAS58_TALON;
heavy.name = "bolt_damage"; /* SDK 6: short names are the mod's ("skyeshade.talon-liberator:bolt_damage") */
heavy.scale = 5.0f;
uint32_t damage = api->add_damage(mod, &heavy);

HfProjectile bolt = {sizeof bolt};
bolt.base = HF_PROJECTILE_LAS58_TALON;
bolt.name = "bolt";
bolt.title = "Training Bolt";
bolt.damage = damage;
bolt.spawn_effect = api->resource_hash("skyeshade/talon_liberator/assault_rifle_talon/bolt_blue");
bolt.flight_effect = api->resource_hash("skyeshade/talon_liberator/assault_rifle_talon/bolt_flight_blue");
uint32_t projectile = api->add_projectile(mod, &bolt);

HfWeapon rifle = {sizeof rifle};
rifle.base = HF_ITEM_AR23_LIBERATOR;
rifle.unit = "skyeshade/talon_liberator/assault_rifle_talon";
rifle.designation = "AR-23T";
rifle.name = "Liberator Talon";
rifle.description = "...";
rifle.projectile = projectile;
rifle.sound_from = HF_ITEM_LAS16_SICKLE; /* its banks are in data/ with the rifle's model */
uint32_t weapon = api->add_weapon(mod, &rifle);
```

- `scale` multiplies the base's standard and durable damage (0 means 1); the rest stays the base's. New damage ids are
  650 and up.
- A projectile's `damage` is any damage id (0 keeps the base's). `visual_from` takes another projectile type's look,
  such as `HF_PROJECTILE_AR23_LIBERATOR`. New projectile types are 351 and up.
- A projectile's optional `title` is a display label for tools (UTF-8, up to 127 bytes). It comes back as
  `HfContent.title`. The `name` remains its unique identity; tools get no title when it is missing, invalid or the session runs out of room for new titles.
- A weapon's `projectile` is any projectile type, vanilla or added.
- Add damage before the projectiles that deal it, and projectiles before the weapons that fire them.

The catalogue names 295 explosions and 342 damage ids as `HF_EXPLOSION_` and `HF_DAMAGE_` constants, so a round's blast
or a weapon's damage is one autocompletion away. They are all in the [SDK reference](../sdk-reference.md).

## Status choices in F8

On a projectile or explosion page, a supported status slot offers native and mod choices in one picker.
Find an installed explosion copy under **Browse > Explosions** by its name or qualified identity.
You can edit its native lingering area there even when a throwable uses it without a projectile.
The same picker is available for the applied impact or expiry explosion where its damage slot is known.

Each supported source has four status slots. In a slot, pick **Empty**, a stock status, or a mod status. Its strength is
directly below the picker. Put different effects in different slots.

Stock and mod picks replace that slot's choice for the selected source without editing a shared damage row. **Restore
default** uses the mod author's default, if set, or the game's stock setting. An unavailable mod choice applies no effect.

**Native lingering area** applies to an explosion's existing game field. The choice appears when
HellForge verifies the configured native field, including a field with no stock status. It uses the
game's field geometry, receiver queries and lifetime. Choose Stock, a mod effect, or Empty independently for each slot.
The stock buildup has a whole-number control. Presets and settings save the exact source and choice.

An edit changes the next field, not one already active. HellForge passes the chosen native statuses to the game's
field constructor without editing shared templates. A named choice replaces its slot's stock status; the other choices
continue to apply on the same native receiver path. Code mods use `HF_STATUS_BIND_NATIVE_AREA`.

During a native field eligibility callback, mods can read the current receiver profile with `status_receiver_profile`.
Check the SDK table size and function pointer. Pass the callback's contact itself, not a copy or a saved pointer.
The result reports groups and descriptors in native order. A category identifies a receiver rule, not a stock status ID.
A zero return means unavailable, not immune.

For a recognized native explosion field with an admitted normal projectile origin, the callback can also select a
native damage pulse. A copied source must be owned by the mod that defines the pulse.
Check `select_native_status_pulse` in the API tail. Pass the same borrowed contact, a copied damage row owned by the
mod, and the zero-based group and descriptor indices from that contact's profile. The row must not apply stock statuses.

A successful selection is provisional until the named effect commits. Pulses run every 0.25 seconds while that
effect is active. The game supplies the admitted recipient, receiver multiplier, damage zone, armour and original
projectile credit. No pulse runs on a recipient owned by another machine.

An authored field can keep native zero credit for a verified ordinary projectile in a solo mission. The original owner
must be the sole local player's Helldiver, even if the projectile names their weapon as its source. The loader does not
invent a peer or substitute a different owner.

Redeployment does not transfer credit for a surviving field. A departed or changed credited player, recycled actor, or
lost recipient stops the pulse. A source that no longer exists may use the game's no-entity marker. A zero-credit pulse
still needs its original owner entity. Field retirement stops new applications, not an already committed effect.

A normal projectile can credit a player through another entity, such as its aircraft. HellForge uses the game's
recorded owner link and native hit credit. The original owner and peer must still match the accepted projectile.
If that link changes during explosion processing, it cannot authorize a new authored field or pulse.

Choose `HF_STATUS_NATIVE_PULSE_FIRST` to keep the first field's credit for that named instance. That field
can refresh it; competing fields cannot extend it. Different names are separate effects. The named status strength is
recorded for UI and callbacks; the copied damage row and receiver multiplier determine damage.

Code mods can add a copied explosion with its own native sphere using `add_native_field_explosion`. Check the SDK table size and
function pointer before calling it during `hellforge_mod_init`. The original explosion and the game's template table are unchanged.
The new copy does not create its donor's field, even if the native field adapter is unavailable.

Set the radius (over zero, up to 128 m) and lifetime (0.25 to 120 seconds) in `HfNativeStatusField`. Its four
stock slots take stock IDs and integer strengths. Leave all four zero for a custom-only field. Empty slots must come after
nonempty slots, as the game's field reader stops at the first zero ID. Use `HF_STATUS_BIND_NATIVE_AREA` for named mod statuses.

Ordinary authored fields follow the game's admitted projectile copy without adding a replay request.
The matching copied explosion and field must be installed on that machine.
Field geometry, existing status rules, and receiver authority still belong to the game.

New authored fields from other explosion sources still require a request attributed to the local mission host.
That local path can deliver named contacts but does not supply a projectile-bound damage pulse. Terrain hazards
outside the native explosion field constructor are not covered by these slots.
Invalid or exhausted native allocation does not fall back to
a stock field. The game owns the new sphere's lifetime and receiver checks. The copy is created at startup, not by live reload.

Beam and arc choices apply to every item using the shown beam or arc type. Spray choices apply to that spray
weapon, not to any projectile it fires.

Code mods can bind `HF_STATUS_BIND_ARC` to an ArcSettings type. The binding applies to accepted first and chained
contacts for that type. The arc's normal targeting and other status slots are unchanged.

## Contents

- [Explosions](#explosions)
- [Beams and arcs](#beams-and-arcs)
- [Sprays](#sprays)
- [Changing your rows further](#changing-your-rows-further)
- [Ammunition](#ammunition)
- [Looks](#looks)
- [Room and co-op](#room-and-co-op)

## Explosions

`add_explosion` (SDK 17) copies a vanilla explosion under a type of its own, with its own damage and radii. A projectile
then goes off with it through `impact_explosion` (a hit) and `expiry_explosion` (the end of its flight).

```c
HfExplosion blast = {sizeof blast};
blast.base = HF_EXPLOSION_R36_ERUPTOR_IMPACT;
blast.name = "big_blast";
blast.damage = damage;       /* 0 keeps the base's */
blast.outer_radius = 12.0f;
uint32_t explosion = api->add_explosion(mod, &blast);

HfProjectile round = {sizeof round};
round.base = HF_PROJECTILE_R36_ERUPTOR;
round.name = "big_round";
round.impact_explosion = explosion;
uint32_t projectile = api->add_projectile(mod, &round);
```

- `HfExplosion` takes `base`, `name`, `damage`, `inner_radius`, `outer_radius`, `shockwave_radius` (metres) and `arc`, the
  arc it chains. Each left at 0 keeps the base's. New explosion types are 423 and up.
- `impact_explosion` and `expiry_explosion` take any explosion type, vanilla or added (0 keeps the base's). Add an
  explosion before the projectiles that use it.
- An explosion's effect and sound stay the base's.
- A vanilla blast's sound comes with the weapon that fires it. HellForge loads the weapon package of a round that
  explodes, so its sound plays when that weapon is not in the loadout. If the package does not load, your mod's log says
  so and the blast is silent.

## Beams and arcs

A beam or arc weapon's record names only a type. Its damage, radius, length, range and chains are in that type's row,
which every weapon of the type shares. So a beam or arc weapon with stats of its own needs a type of its own.

```c
HfBeam ray = {sizeof ray};
ray.base = HF_WEAPON_BEAM_LAS5_SCYTHE;
ray.name = "long_ray";
ray.damage = damage;
ray.length = 80.0f;
uint32_t beam = api->add_beam(mod, &ray);

HfWeapon scythe = {sizeof scythe};
scythe.base = HF_ITEM_LAS5_SCYTHE; /* a base that fires a beam */
scythe.beam = beam;
```

- `add_beam` (SDK 17) takes an `HfBeam`: `base`, `name`, `damage`, `radius` and `length` (metres). New beam types are 31
  and up.
- `add_arc` (SDK 17) takes an `HfArc`: `base`, `name` and `damage`. New arc types are 17 and up.
- `HfWeapon.beam` and `HfWeapon.arc` name the type it fires, vanilla or added. Its base must fire one: a beam weapon's
  or an arc weapon's own record holds the type. `HfExplosion.arc` chains an arc from an explosion.
- `HF_WEAPON_BEAM_` and `HF_ARC_` constants name the vanilla types. Left at 0, each field keeps the base's.
- For a mod-defined status on an accepted beam contact, bind `HF_STATUS_BIND_BEAM` to its beam type.
  Accepted native pulses refresh the mod effect. Weapons using the same stock beam type share the binding.

## Sprays

A spray weapon (the flamethrowers, the Sterilizer) keeps its damage in its own `SprayWeapon` record, not in a shared row.
So a spray of your own needs no new type: give the weapon a damage of its own.

```c
HfDamage hot = {sizeof hot};
hot.base = HF_DAMAGE_FLAM40_FLAMETHROWER;
hot.name = "hot_flame";
hot.scale = 2.0f;

HfWeapon flamer = {sizeof flamer};
flamer.base = HF_ITEM_FLAM40_FLAMETHROWER; /* a base that sprays */
flamer.spray_damage = api->add_damage(mod, &hot);
```

- `HfWeapon.spray_damage` (SDK 20) names the damage its spray deals, vanilla or added; 0 keeps the base's. The weapon
  gets a `SprayWeapon` record of its own with that damage, so the base and other sprays don't change. A copy of the
  Sterilizer's damage (`HF_DAMAGE_TX41_STERILIZER`) on a flamethrower deals the Sterilizer's damage and status.
- Its base must spray. A weapon that doesn't keeps its own damage, and its log says so.
- The flames' look and reach come from the base's particle effect, which stays the base's.
- `SprayWeapon.damage`, `projectile` and `link_radius` are in stats files and `hf_set` like any other field. An enemy
  spray throws `projectile` and deals that projectile's damage; every player spray has 0 there.

For a spray that deals its own damage, bind a named custom status with `HF_STATUS_BIND_SPRAY`. Use the full weapon entity resource as the source, not the damage ID.
A copied weapon can therefore select a different status even when it shares the original spray damage.
A spray that only emits projectiles uses the projectile binding instead.

## Changing your rows further

After `HF_EVENT_PROJECTILES_READY`, `projectile_row(type)` and `damage_row(id)` return your rows to change further.
They return addresses: cast them to `HfProjectileSettings*` and `HfDamageInfo*`, and keep each row's id as it is.
`explosion_row`, `beam_row` and `arc_row` do the same for the new types (152, 112 and 104 bytes), whose first 4 bytes are
the type and must stay.

`hf_set` reaches the rows too. The compendium's Pelican EMS and Gas turrets give their rounds an impact explosion this
way (`src/pelicans.c`), and `hf_set(mod, type, ProjectileSettings, impact_explosion, HF_U32(82))` makes a projectile's
hits burst into the Orbital Gas Strike's cloud. HellForge loads the explosion's packages.

### Staging two impacts

On game build 25480438, an explosion can spawn a copied projectile with
`HfExplosionSettings.shrapnel_projectile` and `shrapnel_count`. Use one child to stage one follow-up.

Set the child's `expiry_explosion` to the follow-up. Leave its `impact_explosion` zero. Set a positive lifetime
and zero lifetime variance, velocity and gravity. Set `HF_PROJECTILE_USE_LIFETIME_AT_REST` in the child's
`flight_flags` and clear `HF_PROJECTILE_INHERIT_SOURCE_MOTION`. Clear `HF_PROJECTILE_PASS_MOTION_TO_SHRAPNEL`
on the firing projectile. Preserve all other flags.

Set `projectile_unit`, `spawn_effect` and `flight_effect` to zero if the child should not draw. Configure copied
rows before assigning the first explosion to the firing projectile. A miss does not start the chain when the firing
projectile has no expiry explosion. The native child inherits the first explosion's source, owner and credit.
This does not make an arbitrary `spawn_explosion` callback shared.

## Ammunition

Attachments can set a weapon's projectile when it is assembled (the Liberator's default ammunition does). A weapon given
`projectile` drops the default ammunition from its own customisation, so it fires what you named.

## Looks

A projectile looks the way its particle effects (`spawn_effect`, `flight_effect`) draw it. The colours are curves inside
the effect, so a recoloured effect comes as data ([data specs](data.md#data-specs)). `examples/mods/talon-liberator`
turns the Talon's bolt blue.

## Room and co-op

There is room for 1,024 new projectile types and 512 new damage types across all mods, and for 512 each of explosions,
beams and arcs. In co-op, every machine fires its own copy of a hand-held weapon's shots from its own data; with the same
mods, that is the same projectile.

A seeking missile also flies on every machine from that machine's own `SeekingMissile` record. Its spread
(`deviation_*`) is drawn from a seed all machines share. With the same values, every machine flies the same path; with
other values, each player sees their own.

Some shots also travel between players by type (synced fire, reloads, projectiles added to the manager), in a network
field of 9 bits: types up to 511, so the first 161 new ones. A larger set widens it to 11 bits, on every machine together,
as all of them run the same mods. If the field is not the one HellForge knows, only the first 161 go in and the log names
the rest; weapons that fire those fire their base's.

A set of more than 89 explosion types widens a co-op network field by one bit. Every player runs the same mods, so all of
them widen it together. If the field is not the one HellForge knows, only the first 89 go in and the log names the rest.

## Where to go next

- [Content](content.md): the weapons that fire these, and the rest of what mods add.
- [SDK reference](../sdk-reference.md): every `HF_PROJECTILE_`, `HF_DAMAGE_`, `HF_EXPLOSION_`, `HF_WEAPON_BEAM_` and `HF_ARC_` constant.
