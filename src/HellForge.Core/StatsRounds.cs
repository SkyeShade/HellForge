using System.Text.Json;

namespace HellForge.Core;

public sealed partial record StatsSchema
{
    // A round's ricochets (ProjectileSettings +0xB0 / +0xB4 / +0xB8), after its other flight fields, wherever the schema
    // shows its flight: the grenade launchers' rounds have 1, which is their bounce. SpawnProjectile (game.dll 0x13A9830)
    // copies the three into the slot's record (+0x9C, +0xA0, +0xA4); the update (0x13AC1F0) bounces a round only while
    // the first is not 0, it hits at least as flat as the angle (degrees off straight on: 0 any hit, 360 never) or is
    // still unarmed, and it is faster than the speed. Its fuse comes with them: the lifetime (+0x34) and its variance
    // (+0x38), which SpawnProjectile turns into the round's own lifetime, and the arming distance (+0xA0, slot +0x3B044):
    // a round with an impact payload that hits before it has flown that far bounces instead of going off. Its caliber
    // (+0x18) leads them: SpawnProjectile turns it, with the drag, into the round's air-drag area (slot +0x3068).
    static readonly (string Leaf, string Name, int Offset, string Storage, string? Unit, string Note)[] RicochetFields =
    [
        ("caliber", "Caliber", 24, "f32", "millimeters", "The round's width. With the drag it sets how fast the air slows the round: a wider round slows sooner. The AR-23 Liberator has 5.5, the APW-1 12.5."),
        ("ricochets", "Ricochets", 176, "u32", "count", "Whether its rounds bounce off what they hit: 0 never (a grenade launcher's grenade then goes off or stops at the first hit). The grenade launchers have 1."),
        ("ricochet_angle", "Ricochet angle", 180, "f32", "degrees", "How flat a hit must be to bounce, in degrees off straight on: 0 bounces at any angle, 360 never (an unarmed grenade bounces anyway)."),
        ("ricochet_min_speed", "Ricochet minimum speed", 184, "f32", "meters_per_second", "Slower rounds stop instead of bouncing."),
        ("lifetime", "Lifetime", 52, "f32", "seconds", "Seconds before the round expires and sets off its expiry payload, if it has one. 0: no limit (the grenade launchers' grenades fly until they hit)."),
        ("lifetime_variance", "Lifetime variance", 56, "f32", "ratio", "How much the lifetime varies at random, as a share of it: 0.5 lives from half to one and a half times the lifetime."),
        ("arming_distance", "Arming distance", 160, "f32", "meters", "How far a round with an impact payload flies before it arms: one that hits sooner bounces instead of going off. The GL-21 has 7 m, the GP-31 and GL-52 4 m."),
    ];
    static void Ricochets(StatsSchema schema)
    {
        foreach (var target in schema.Targets.Values.SelectMany(t => t.Values))
            foreach (var round in target.Fields.Where(f => f.Value.Kind == "ProjectileSettings" && FlightOffsets.Contains(f.Value.Offset))
                .GroupBy(f => (Prefix: f.Key[..(f.Key.LastIndexOf('.') + 1)], f.Value.Record)).ToList())
                AddRicochets(target, round.Key.Prefix, round.MaxBy(f => f.Value.Order).Value);
    }

    // A round's ricochet and fuse fields under its key prefix, after its last flight field, on that field's row, where it
    // shows none of them yet.
    static void AddRicochets(StatsTarget target, string prefix, StatsField flight)
    {
        var order = flight.Order;
        var taken = target.Fields.Values.Where(f => f.Kind == "ProjectileSettings" && f.Record == flight.Record).Select(f => f.Offset).ToHashSet();
        foreach (var (leaf, name, offset, storage, unit, note) in RicochetFields)
            if (!target.Fields.ContainsKey(prefix + leaf) && !taken.Contains(offset))
                target.Fields[prefix + leaf] = flight with
                {
                    Name = name, Offset = offset, Storage = storage, Min = 0, Max = storage == "u32" ? 255 : null, Unit = unit, Order = ++order, Note = note,
                    Options = default, LiveId = null, Hd2rKey = null,
                };
    }

    // An impact payload picker on every stratagem round that has none (the Eagle 110mm Rocket Pods', the orbitals'
    // shells): the round's ProjectileSettings +0x90, as the hand-held weapons' rounds have it.
    static void StratagemPayloads(StatsSchema schema)
    {
        foreach (var target in schema.Targets["stratagems"].Values)
            foreach (var round in target.Fields.Where(f => f.Value.Kind == "ProjectileSettings" && FlightOffsets.Contains(f.Value.Offset))
                .GroupBy(f => (Prefix: f.Key[..(f.Key.LastIndexOf('.') + 1)], f.Value.Record)).ToList())
            {
                if (target.Fields.Values.Any(f => f is { Kind: "ProjectileSettings", Offset: 144 } && f.Record == round.Key.Record)) continue;
                var middle = round.Key.Prefix.Split('.', StringSplitOptions.RemoveEmptyEntries).Skip(1).FirstOrDefault() ?? "primary";
                AddField(target, $"terminal.{middle}.impact.explosion", new StatsField("Impact payload", "ProjectileSettings", "", "0x0", round.Key.Record, 144, "u32",
                    null, null, null, true, true) { Order = -100 });
            }
    }

    // The fire an explosion leaves (ExplosionSettings +0x60, FireTemplate): ProcessExplosion (game.dll 0x13C0D10) hands a
    // non-zero one to the fire system (0x12B06C0) at the blast. The G/40-K Melta Mine's flame pillar is the only Small.
    // Added after each explosion row's last field, wherever a page shows one; runs after every source of explosion rows.
    static readonly JsonElement FireTemplateNames = JsonDocument.Parse(
        "[[0,\"None\"],[1,\"Small (G/40-K Melta Mine)\"],[2,\"Medium (G-142 Pyrotech)\"],[3,\"Large (G-13 Incendiary Impact, MD-I4 mines)\"]," +
        "[4,\"Massive (napalm)\"],[5,\"Template 5\"]]").RootElement.Clone();
    static void FireTemplates(StatsSchema schema)
    {
        foreach (var target in schema.Targets.Values.SelectMany(t => t.Values))
            foreach (var blast in target.Fields.Where(f => f.Value.Kind == "ExplosionSettings" && f.Value.Offset is 16 or 20 or 24 or 80)
                .GroupBy(f => (Prefix: f.Key[..(f.Key.LastIndexOf('.') + 1)], f.Value.Record)).ToList())
            {
                if (target.Fields.Values.Any(f => f is { Kind: "ExplosionSettings", Offset: 96 } && f.Record == blast.Key.Record)) continue;
                var last = blast.MaxBy(f => f.Value.Order).Value;
                target.Fields[blast.Key.Prefix + "fire_template"] = last with
                {
                    Name = "Fire left behind", Offset = 96, Storage = "u32", Min = 0, Max = 5, Unit = null, Order = last.Order, Options = FireTemplateNames,
                    Note = "The fire it starts where it goes off, by size. The G/40-K Melta Mine's flame pillar is Small; None puts it out.",
                    LiveId = null, Hd2rKey = null,
                };
            }
    }

    // The cone a round's explosion throws its shrapnel in (ExplosionSettings +0x1C, degrees): a round's explosion goes off
    // along its flight when it is above 0 (game.dll 0x13B06C0), and ProcessExplosion (0x13C0D10) throws each shrapnel
    // within it. After each explosion row's shrapnel count, wherever a page shows one; the Orbital Airburst shell has 35.
    static void ShrapnelCones(StatsSchema schema)
    {
        foreach (var target in schema.Targets.Values.SelectMany(t => t.Values))
            foreach (var count in target.Fields.Where(f => f.Value is { Kind: "ExplosionSettings", Offset: 80 }).ToList())
            {
                if (target.Fields.Values.Any(f => f is { Kind: "ExplosionSettings", Offset: 28 } && f.Record == count.Value.Record)) continue;
                target.Fields[count.Key[..(count.Key.LastIndexOf('.') + 1)] + "cone_angle"] = count.Value with
                {
                    Name = "Shrapnel cone", Offset = 28, Storage = "f32", Min = 0, Max = 180, Unit = "degrees", Options = default,
                    Note = "Degrees off the round's flight its shrapnel flies within when a round sets it off: small is a narrow spray along the path, " +
                        "180 all around. 0 has no direction (all around too).",
                    LiveId = null, Hd2rKey = null,
                };
            }
    }
}
