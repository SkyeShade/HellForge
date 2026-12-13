"""Export the fields players asked the editor for that sit on records the exported catalogues never reach (the Discord
list "Missing stuff from the HellForge's editor" and the #feature-requests forum). Metadata only: field ids, labels, record ids, offsets, ranges and row
ids; no game values.

Usage: py scripts/ExportEditorRequests.py <HD2Runtime-0.40.1> mappings/editor-requests.json

Reads src/HellForge.Core/stats-schema.json, mappings/references.json (the explosions' ids) and the pinned build's
datalibrary through HD2Runtime 0.40.1's scripts/migration/build_view (which component records an entity owns, an
explosion row's shrapnel and cone). Adds:
  lock-on      a weapon's or seeker grenade's own SensorEye range (+0): how far the FAF-14 Spear, the W.A.S.P., the
               Commando, the Warrant and the Missile Pistol lock on, and how far each one's missile looks for targets
  c4           the B/MD C4 Pack's backpack (rack slot 1): its DepositComponent, the charges it holds, starts with and
               gets from a resupply
  battlement   the E/GL-21 Grenadier Battlement's gun (its MountComponent slot 0): handling, rate of fire and
               ammunition, the fields the GL-21 Grenade Launcher shows, on the gun's own records
  designator   the MS-11 Solo Silo's laser remote (rack slot 1): its sway and ergonomics
  payloads     the FAF-14 Spear's impact payload (its ProjectileWeapon +0 round, the missile's hit row) and the Solo
               Silo missile's detonation and impact payloads (its ExplosiveComponent +0x24 / +0x28)
  shrapnel     each explosion's shrapnel projectile (ExplosionSettings +0x54), for the bomblet fields of its page
  delay        the explosion delay (ExplosiveComponent +0xC) HD2Runtime leaves out where it is not the wiki's fuse (the
               impact grenades, the mines, the TED-63 Dynamite, the G/SH-39 Shield), and the Solo Silo missile's
  stims        the Helldiver's starting and maximum stims (InventoryComponent +0x30, +0x38), beside its stims from supply
  spool        a flamethrower's spool-up (SprayWeapon +0): every page owning a spray record that deals damage itself
  cone         a stratagem's shrapnel explosions (references.json ids "stratagem/<name>/..."): their shrapnel count and
               the cone it flies in (ExplosionSettings +0x50, +0x1C), as the Orbital Airburst Strike's shell has them
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SPEAR, SPEAR_ROUND = 'FAF-14 Spear', 225
C4_RACK, SILO_RACK = 0x0AC9CDDBE8C64851, 0xDE18775FA447A9BF
BATTLEMENT = 0x0C8257D1C0255593
BATTLEMENT_KEYS = ['weapon.sway', 'weapon.horizontal_spread', 'weapon.vertical_spread', 'weapon.recoil_drift_horizontal',
                   'weapon.recoil_drift_vertical', 'weapon.recoil_climb_horizontal', 'weapon.recoil_climb_vertical', 'weapon.fire_rate',
                   'weapon.capacity', 'magazine.starting_magazines', 'magazine.magazines_from_supply', 'magazine.spare_magazines',
                   'reload.duration']
EXTRA = ('AbilityWeaponComponentData', 'LaserDesignatorComponentData', 'InventoryComponentData')
# ExplosiveMode (+0): 0 timed, 2 set off from outside (a hit), 3 a device that ends, 4 a mine's trigger
DELAY_NOTES = {0: ('Explosion delay', 'Seconds from the throw to the blast.'),
               2: ('Explosion delay', 'Seconds from the hit to the blast. 0 goes off at once.'),
               3: ('Device duration', 'Seconds the deployed device lasts before it ends.'),
               4: ('Explosion delay', 'Seconds from an enemy setting it off to the blast.')}
CONE_NOTE = ("Degrees off the round's flight its shrapnel flies within: small is a narrow spray along the path, 180 all around. "
             '0 has no direction (all around too).')
DELAY_EXTRA = {'TED-63 Dynamite': ' Its first fuse setting only: the other settings keep theirs.'}


def view_of(runtime):
    sys.path.insert(0, str(Path(runtime) / 'scripts'))
    import build_profile  # noqa: E402 (HD2Runtime 0.40.1: the pinned build's datalibrary)
    from migration import build_view  # noqa: E402
    build_view.COMPONENTS = tuple(build_view.COMPONENTS) + EXTRA
    return build_view.from_datalibrary(build_profile.datalibrary())


def u32(raw, offset):
    return struct.unpack_from('<I', raw, offset)[0]


def u64(raw, offset):
    return struct.unpack_from('<Q', raw, offset)[0]


def field(key, label, component, resource, record, offset, storage, unit=None, lo=None, hi=None, note=None, kind='component'):
    f = {'kind': kind, 'component': component if kind == 'component' else '', 'resource': '0x%016X' % resource if kind == 'component' else '0x0',
         'record': record, 'offset': offset, 'storage': storage, 'min': lo, 'max': hi, 'unit': unit, 'shared': kind != 'component',
         'key': key, 'label': label}
    if note:
        f['note'] = note
    return f


def main(runtime, out):
    schema = json.loads((ROOT / 'src/HellForge.Core/stats-schema.json').read_text(encoding='utf-8'))
    targets = schema['targets']
    view = view_of(runtime)
    comps = view.resource_components()
    added = {}

    def record(component, resource):
        r = view.record(component, resource)
        return None if r is None else r['recordIndex']

    def add(category, name, f):
        t = targets[category][name]
        taken = {(g['kind'], g.get('component', ''), g['resource'], g['record'], g['offset']) for g in t['fields'].values()}
        if f['key'] in t['fields'] or (f['kind'], f['component'], f['resource'], f['record'], f['offset']) in taken:
            return
        if f['kind'] == 'component':
            f['shared'] = len(view.component(f['component']).owners_of(f['record'])) > 1
        added.setdefault(category, {}).setdefault(name, []).append(f)

    # every target's catalogued records must be this build's (the schema and the datalibrary agree)
    for category in ('weapons', 'throwables'):
        for name, t in targets[category].items():
            for f in t['fields'].values():
                if f['kind'] == 'component' and f['resource'] != '0x0':
                    assert record(f['component'], int(f['resource'], 16)) == f['record'], (name, f)

    # lock-on: the SensorEye of the weapon itself (Lock-on range) and of its missile (Missile seeker range), where no
    # page shows that record yet (a sentry's is on its stratagem's page)
    shown = {(f['resource'], f['record']) for c in targets.values() for t in c.values() for f in t['fields'].values()
             if f.get('component') == 'SensorEyeComponentData'}
    for category in ('weapons', 'throwables'):
        for name, t in targets[category].items():
            resources = sorted({int(f['resource'], 16) for f in t['fields'].values() if f['kind'] == 'component' and f['resource'] != '0x0'})
            for res in resources:
                eye = record('SensorEyeComponentData', res)
                if eye is None or ('0x%016X' % res, eye) in shown:
                    continue
                if 'SeekingMissileComponentData' in (comps.get(res) or []):
                    # the missile's own fields name it: missile.* or, for a weapon function's missile, function_missile.*
                    prefix = next((k.split('.')[0] for k, f in t['fields'].items() if f['resource'] == '0x%016X' % res and '.' in k), 'missile')
                    add(category, name, field(prefix + '.seeker_range', ('Function missile' if prefix == 'function_missile' else 'Missile') + ' seeker range', 'SensorEyeComponentData', res, eye, 0, 'f32', 'meters', 0, 1000,
                                              'How far its missile looks for a target in flight.'))
                else:
                    add(category, name, field('targeting.range', 'Seeker range' if category == 'throwables' else 'Lock-on range',
                                              'SensorEyeComponentData', res, eye, 0, 'f32', 'meters', 0, 1000,
                                              'How far it finds a target to lock on to.'))

    def rack_item(rack, slot):
        return u64(view.record('HellpodRackComponentData', rack)['bytes'], slot * 64)

    # the C4 pack's backpack: the charges it holds
    pack = rack_item(C4_RACK, 1)
    dep = record('DepositComponentData', pack)
    for key, label, offset, storage in (('deposit.capacity', 'Charges the pack holds', 0, 'u32'), ('deposit.start_amount', 'Charges at call-in (-1 = full)', 4, 'i32'),
                                        ('deposit.refill_amount', 'Charges from supply', 8, 'u32')):
        add('weapons', 'B/MD C4 Pack', field(key, label, 'DepositComponentData', pack, dep, offset, storage, 'count', -1 if storage == 'i32' else 0, 1048575))

    # the Grenadier Battlement's gun: the GL-21's handling and ammunition fields on the gun's own records
    gun = u64(view.record('MountComponentData', BATTLEMENT)['bytes'], 0)
    gl21 = targets['weapons']['GL-21 Grenade Launcher']['fields']
    for key in BATTLEMENT_KEYS:
        f = gl21[key]
        add('stratagems', 'E/GL-21 Grenadier Battlement', field(key, f['name'], f['component'], gun, record(f['component'], gun), f['offset'], f['storage'],
                                                                 f.get('unit'), f.get('min'), f.get('max')))

    # the Solo Silo's laser remote: its handling
    remote = rack_item(SILO_RACK, 1)
    wd = record('WeaponDataComponentData', remote)
    spear = targets['weapons'][SPEAR]['fields']
    for key in ('weapon.sway', 'weapon.ergonomics'):
        f = spear[key]
        add('weapons', 'MS-11 Solo Silo', field('remote.' + key.split('.')[1], 'Remote ' + f['name'][0].lower() + f['name'][1:], f['component'], remote, wd,
                                                f['offset'], f['storage'], f.get('unit'), f.get('min'), f.get('max')))

    # payloads: the Spear's round (the missile's hit row) and the silo missile's explosive
    assert u32(view.record('ProjectileWeaponComponentData', 0x25AA2FD4643CF4EE)['bytes'], 0) == SPEAR_ROUND
    add('weapons', SPEAR, field('terminal.primary.impact.explosion', 'Impact payload', '', 0, SPEAR_ROUND, 144, 'u32', kind='ProjectileSettings',
                                note="The explosion where the missile hits (its round's impact payload)."))
    missile = rack_item(SILO_RACK, 0)
    ex = record('ExplosiveComponentData', missile)
    add('weapons', 'MS-11 Solo Silo', field('fired.detonation_payload', 'Detonation payload', 'ExplosiveComponentData', missile, ex, 36, 'u32',
                                            note='The explosion the missile sets off at its target.'))
    add('weapons', 'MS-11 Solo Silo', field('fired.impact_payload', 'Impact payload', 'ExplosiveComponentData', missile, ex, 40, 'u32',
                                            note='The explosion where the missile hits something on its way.'))

    # delay: the game hands ExplosiveComponent +0xC to its explode-after-delay RPC when the explosive goes off (game.dll
    # 0x8CE4B0, 0x11CBD80). What starts it is the record's ExplosiveMode (+0).
    for name, t in targets['throwables'].items():
        if 'throwable.explosion_delay' in t['blocked'] and 'throwable.arming_delay' in t['fields']:
            arm = t['fields']['throwable.arming_delay']
            resource = int(arm['resource'], 16)
            label, note = DELAY_NOTES[u32(view.record('ExplosiveComponentData', resource)['bytes'], 0)]
            add('throwables', name, field('throwable.explosion_delay', label, 'ExplosiveComponentData', resource, arm['record'], 12, 'f32', 'seconds',
                                          0, 600, note + DELAY_EXTRA.get(name, '')))
    label, note = DELAY_NOTES[u32(view.record('ExplosiveComponentData', missile)['bytes'], 0)]
    add('weapons', 'MS-11 Solo Silo', field('fired.explosion_delay', label, 'ExplosiveComponentData', missile, ex, 12, 'f32', 'seconds', 0, 600, note))

    # stims: the spawn set-up (game.dll 0x9B0570) gives +0x30, capped at +0x38 (0x9ADF00), which caps refills too
    hd = targets['helldiver']['Helldiver']['fields']['helldiver.supply.stims_from_supply']
    inventory = int(hd['resource'], 16)
    for key, label, offset, note in (('starting_stims', 'Starting stims', 48, 'Stims a Helldiver drops in with, up to the maximum. '
                                      'Hellpod Space Optimization fills them to the maximum instead.'),
                                     ('max_stims', 'Maximum stims', 56, 'Stims a Helldiver can carry; armor that adds stims adds to it.')):
        add('helldiver', 'Helldiver', field('helldiver.supply.' + key, label, 'InventoryComponentData', inventory, hd['record'], offset, 'u32', 'stims',
                                            0, 100, note))

    # spool: a spray's start phase (game.dll 0x67EED0 copies +0 into its timer; 0x67F3D0 starts the spray when it runs
    # out, if the trigger is still held). Enemy sprays throw a projectile and deal no damage of their own.
    for category in ('weapons', 'stratagems', 'throwables'):
        for name, t in targets[category].items():
            for res in sorted({int(f['resource'], 16) for f in t['fields'].values() if f['kind'] == 'component' and f['resource'] != '0x0'}):
                spray = view.record('SprayWeaponComponentData', res) if 'SprayWeaponComponentData' in (comps.get(res) or []) else None
                if spray is not None and u32(spray['bytes'], 200) and not u32(spray['bytes'], 196):
                    add(category, name, field('windup.spool_up_time', 'Spool-up time', 'SprayWeaponComponentData', res, spray['recordIndex'], 0, 'f32',
                                              'seconds', 0, 30, 'Seconds from pulling the trigger to the flames coming out and burning. '
                                              'Letting go sooner fires nothing.'))

    # cone: a round's explosion goes off along its flight when the cone is above 0 (game.dll 0x13B06C0), its shrapnel
    # within that many degrees of it (ProcessExplosion 0x13C0D10)
    references = json.loads((ROOT / 'mappings/references.json').read_text(encoding='utf-8'))
    rows = {kind: raw for _, kind, raw in view.settings_table('explosion').rows}
    for x in references['explosions']:
        parts = x['id'].split('/')
        name = x['label'].split(' (')[0]
        raw = rows.get(x['type'])
        if parts[0] != 'stratagem' or name not in targets['stratagems'] or raw is None or not u32(raw, 80) or struct.unpack_from('<f', raw, 28)[0] <= 0:
            continue
        phase = '_'.join(parts[2:])
        prefix = 'explosion.%s.' % phase
        add('stratagems', name, field(prefix + 'shrapnel_count', 'Shrapnel count', '', 0, x['type'], 80, 'u32', 'projectiles', 0, 512,
                                      'How many shrapnel projectiles it throws.', kind='ExplosionSettings'))
        add('stratagems', name, field(prefix + 'cone_angle', 'Shrapnel cone', '', 0, x['type'], 28, 'f32', 'degrees', 0, 180, CONE_NOTE,
                                      kind='ExplosionSettings'))

    # shrapnel: each explosion's shrapnel projectile
    shrapnel = {}
    for _, kind, raw in view.settings_table('explosion').rows:
        if u32(raw, 80) and u32(raw, 84):
            shrapnel[str(kind)] = u32(raw, 84)

    result = {'format': 1, 'build': '25480438',
              'note': 'Fields players asked for on records the catalogues never reach (scripts/ExportEditorRequests.py).',
              'targets': {c: dict(sorted(v.items())) for c, v in sorted(added.items())},
              'shrapnel': dict(sorted(shrapnel.items(), key=lambda kv: int(kv[0])))}
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(json.dumps(result, indent=1, ensure_ascii=False) + '\n')
    print('Exported', sum(len(v) for c in added.values() for v in c.values()), 'fields and', len(shrapnel), 'shrapnel rows')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
