#!/usr/bin/env python3
"""Assemble the AquaAqua Windows x86-64 app folder from a product build.

Usage (from a shell with Python 3.11+; the build is the --build-root of scripts/build_product_runtime.py):
  python scripts/package_aqua_windows.py --build build-product-NAME [--version 0.3.0]
      [--output local/app] [--workload config/product] [--windowed]

Layout (what src/app/aqua_app_win.cpp and src/host/rrv_resource_package_win.cpp expect):

  AquaAqua/
    AquaAqua.exe                      <build>/candidate-bin/AquaAqua.exe
    SDL2.dll, z.dll, zstd.dll       the executable's own DLLs (<build>/candidate-bin/*.dll)
    resources/.rrv-resource-package.lock
    resources/.rrv-resource-packages/current/   (byte-identical copy: the GS bridge, its DLLs, PCSX2 resources)
    share/aqua-default.ini        rrv.ini with the app defaults
    share/workload/bound-workload.txt
    share/LICENSE.txt

It writes the folder the app runs from, with the Visual C++ runtime beside the exe when run from a vcvars64 shell,
and with --zip the release archive. It does not check the DLL import closure.

The output holds the compiled game code (owner option A, 2026-09-29): it goes to an ignored folder and is never
committed. No disc data, ELF/IRX or captures are copied; the script refuses if any appears in the tree.
"""
from __future__ import annotations

import argparse
import glob
import os
import zipfile
from pathlib import Path
import re
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
FORBIDDEN_NAMES = re.compile(r'(?i)(\.(elf|irx|iso|chd|bin|img|gsr|gs|irf)$|^SLUS_|^R5\.ALL$|^SYSTEM\.CNF$)')

sys.path.insert(0, str(ROOT / 'scripts'))
from package_aqua_app import default_ini  # noqa: E402  (same ini defaults as the Mac app)


README = """Aqua Aqua {version} for Windows (x86-64)
https://github.com/seventy-two/aqua

A native PC port of Aqua Aqua (PlayStation 2, USA, SLUS-20162). No game data is included:
you need your own copy of the game, dumped from your own disc.

1. Run AquaAqua.exe.
2. It asks for your disc image: a .cue (with its .bin), a .bin, an .iso or a .chd. You can also
   drop the image on AquaAqua.exe. Every file on it is checked; any other disc, or a changed one,
   is refused. The game files are unpacked once into %LOCALAPPDATA%\\AquaAqua, where your settings
   (aqua.ini) and memory card (mc\\) live too. You can delete the image afterwards.
3. The game starts full screen.

Keys: arrows move, Space = Cross, C = Circle, Z = Square, X = Triangle, Return = Start,
Tab = Select, Esc or F1 = settings menu, F11 = full screen. Controllers work too.

Optional HD textures go in %LOCALAPPDATA%\\AquaAqua\\textures\\SLUS-20162\\replacements
(made from your own disc: see the project page).

Based on Fukami (https://github.com/danisandoval/fukami), the Ridge Racer V port.
Licence: GNU GPL v3 (share\\LICENSE.txt). Not affiliated with the game's rights holders or Sony.
"""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--build', type=Path, required=True, help='product build root (holds candidate-bin/)')
    parser.add_argument('--version', default=(ROOT / 'VERSION').read_text(encoding='utf-8').strip(),
                        help='default: the VERSION file')
    parser.add_argument('--output', type=Path, default=ROOT / 'local/app')
    parser.add_argument('--workload', type=Path,
                        default=(ROOT / 'local/gate3/product-live-v1'
                                 if (ROOT / 'local/gate3/product-live-v1/bound-workload.txt').is_file()
                                 else ROOT / 'config/product'),
                        help='directory holding bound-workload.txt (default: your local one, else config/product)')
    parser.add_argument('--zip', action='store_true',
                        help='also write AquaAqua-<version>-windows-x86_64.zip beside the folder (a release)')
    parser.add_argument('--windowed', action='store_true',
                        help='keep `fullscreen = false` in the default ini (development runs)')
    args = parser.parse_args()

    build = args.build.resolve()
    exe = build / 'candidate-bin/AquaAqua.exe'
    packages = build / '.rrv-resource-packages'
    if not exe.is_file() or not (packages / 'current').is_dir():
        sys.exit(f'{build} is not a finished Windows product build (candidate-bin/AquaAqua.exe, .rrv-resource-packages)')
    bound = args.workload / 'bound-workload.txt'
    if 'storage persistent_user_card' not in bound.read_text(encoding='utf-8').splitlines():
        sys.exit(f'{bound} is not a product workload')

    app = args.output.resolve() / f'{args.version}-windows' / 'AquaAqua'
    if app.exists():
        shutil.rmtree(app)
    (app / 'share/workload').mkdir(parents=True)
    (app / 'resources').mkdir()
    for item in sorted((build / 'candidate-bin').iterdir()):
        if item.name == 'AquaAqua.exe' or item.suffix.lower() == '.dll':  # not a stale exe of an older name
            shutil.copy2(item, app / item.name)
    (app / 'resources/.rrv-resource-package.lock').touch()
    # The reader refuses reparse points, so the package is copied, never linked.
    shutil.copytree(packages, app / 'resources/.rrv-resource-packages', symlinks=False)
    shutil.copy2(bound, app / 'share/workload/bound-workload.txt')
    ini = default_ini()
    if args.windowed:
        ini = re.sub(r'(?m)^fullscreen = .*$', 'fullscreen = false', ini)
    (app / 'share/aqua-default.ini').write_bytes(ini.encode('utf-8'))
    shutil.copy2(ROOT / 'LICENSE', app / 'share/LICENSE.txt')
    shutil.copy2(ROOT / 'THIRD_PARTY_NOTICES.md', app / 'share/THIRD_PARTY_NOTICES.md')
    (app / 'README.txt').write_text(README.format(version=args.version), encoding='utf-8', newline='\r\n')
    # The Visual C++ runtime beside the exe (Microsoft allows app-local copies), so nothing has to be installed.
    vs = os.environ.get('VCToolsRedistDir', '')
    crt = sorted(glob.glob(os.path.join(vs, 'x64', 'Microsoft.VC*.CRT'))) if vs else []
    if crt:
        for dll in sorted(Path(crt[-1]).glob('*.dll')):
            if not (app / dll.name).exists():
                shutil.copy2(dll, app / dll.name)
    else:
        print('note: VCToolsRedistDir not set (run from a vcvars64 shell): the Visual C++ runtime is not bundled')

    forbidden = [str(p.relative_to(app)) for p in app.rglob('*') if p.is_file() and FORBIDDEN_NAMES.search(p.name)]
    if forbidden:
        shutil.rmtree(app)
        sys.exit('refusing to package game data: ' + ', '.join(forbidden[:10]))
    size = sum(p.stat().st_size for p in app.rglob('*') if p.is_file())
    print(f'{app}  ({size / 1e6:.1f} MB)')
    if args.zip:
        archive = app.parent.parent / f'AquaAqua-{args.version}-windows-x86_64.zip'
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for path in sorted(app.rglob('*')):
                if path.is_file():
                    z.write(path, Path('AquaAqua') / path.relative_to(app))
        print(f'{archive}  ({archive.stat().st_size / 1e6:.1f} MB)')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
