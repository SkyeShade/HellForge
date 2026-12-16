"""Build or check the optional Lua companion ZIP from the Megapack's sources."""
import json
import sys
import zipfile
from pathlib import Path

from lua_patch import ARCHIVE, archive_resources, source_resource

NAME = 'vanilla-plus-megapack-lua-menus.zip'
ROOT = Path(__file__).resolve().parent.parent
SOURCES = (
    'src/components/mod_options_menu/lua/options_facade.lua',
    'src/components/mod_bindings_menu/lua/bindings_facade.lua',
)


def entries():
    manifest = {
        'format': 1,
        'id': 'cowboybingus.vpm-lua-menus',
        'name': 'Vanilla Plus Megapack Lua Menus',
        'version': json.loads((ROOT / 'hellforge-mod.json').read_bytes())['version'],
        'description': 'Optional Lua Options and Bindings clients. Use with the Megapack and Bingus Shared Loader.',
        'gameplay': False,
    }
    payload = archive_resources([source_resource(ROOT / name) for name in SOURCES])
    return {
        'hellforge-mod.json': (json.dumps(manifest, indent=2) + '\n').encode(),
        'LICENSE': (ROOT / 'LICENSE').read_bytes(),
        f'data/{ARCHIVE}': payload,
        f'data/{ARCHIVE}.stream': b'',
        f'data/{ARCHIVE}.gpu_resources': b'',
    }


def main(args):
    check = args[:1] == ['--check']
    if check:
        args = args[1:]
    if len(args) != 1:
        raise SystemExit(f'Usage: {Path(__file__).name} [--check] <output folder>')
    target = Path(args[0]) / NAME
    content = entries()
    if check:
        with zipfile.ZipFile(target) as archive:
            if len(archive.namelist()) != len(content) or {
                name: archive.read(name) for name in archive.namelist()
            } != content:
                raise SystemExit(f'{target}: does not match the two companion sources')
        print(f'{target}: matches the two companion sources')
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(target, 'w') as archive:
        for name, data in content.items():
            info = zipfile.ZipInfo(name)
            info.external_attr = 0o644 << 16
            archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)
    print(f'Built optional companion: {target}')


if __name__ == '__main__':
    main(sys.argv[1:])
