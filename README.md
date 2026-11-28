# Aqua Aqua

A native PC port of **Aqua Aqua** (PlayStation 2, USA, `SLUS-20162`; *Aqua Aqua: Wetrix 2.0* in Europe), made by
static recompilation: the game's MIPS code is translated ahead of time into C++ and compiled into a normal
application, with a PS2 hardware layer (the GS from [PCSX2](https://pcsx2.net/)) underneath. It is **not an
emulator** and it cannot run any other game.

It is a fork of [Fukami](https://github.com/danisandoval/fukami), the Ridge Racer V port, and keeps Fukami's runtime,
renderer and build tools (which is why the app and many files are still called Fukami or RRV).

> **This repository contains no game data.** You need your own copy of Aqua Aqua (USA), dumped from a disc you
> own. The project is not affiliated with, authorised or endorsed by the game's rights holders or Sony. See
> [LEGAL.md](LEGAL.md).

## Your disc is checked

The game code is recompiled from one exact executable, and the game reads its other files by name and offset, so only
an unmodified USA disc works:

- `config/aquaaqua-disc.json` lists the path, size and SHA-256 of all 44 files on the disc (hashes only).
- `wetrix-scripts/verify_disc.py <image or folder>` checks a `.cue`/`.bin`, an `.iso` or an unpacked folder against
  it, and with `--extract <folder>` unpacks a verified copy.
- The code generator refuses to run unless `SLUS_201.62` and the rest of the disc folder verify.
- The app checks `SLUS_201.62` and every disc file each time it starts. The full hash runs once (a second or two)
  and the result is remembered in `disc/.verified`. If anything is missing or different, it says so and does not start.

## Status

The menus, training and Quick Puzzle in all five eras play, with music and sound effects, at full speed, with real
widescreen (16:9, 16:10, 21:9) and a 4:3 HUD. The intro movies are not played yet. Development notes and the log of
fixes are in [WETRIX.md](WETRIX.md).

- **Windows** x86-64 (built with LLVM clang-cl).
- **Linux** x86-64 (built natively; used for development and automated tests).
- macOS is untested since the fork.

## Playing

There are no releases: build it yourself (below). The playable folder looks like this:

```
AquaAqua\
  Fukami\        the built app (local\app\<version>-windows\Fukami)
  disc\          your disc's files, unpacked by verify_disc.py --extract
  saves\         memory cards (made on first run)
  textures\      optional HD texture replacements made from your own disc (see below)
  play.bat       wetrix-scripts\play_windows.bat; play-16x9.bat and play-ultrawide.bat for widescreen
```

Keyboard: arrows move, Space = Cross, C = Circle, Z = Square, X = Triangle, Return = Start, Tab = Select. A controller
works too. F11 toggles fullscreen.

### HD textures (optional)

Replacement textures are made on your own machine from textures the game dumps while you play
(`RRV_PCSX2_GS_DUMP_TEXTURES=1`), with ComfyUI: `wetrix-scripts/upscale_textures.py` (4x RTX Video Super Resolution
for the menus, HUD and scenery) and `wetrix-scripts/detail_textures.py` (4096×4096 land and sky with added detail).
They are derived from the game's art, so they stay out of the repository.

## Building

The repository holds the tooling and the runtime; the game code is **generated from your own disc** and never
committed.

```sh
# 1. check your disc, unpack it, map its functions with Ghidra and generate the game code (generated/rr5)
wetrix-scripts/generate.sh "Aqua Aqua (USA).cue" /path/to/PS2Recomp
# 2. fetch the pinned dependencies
python3 scripts/prepare_dependencies.py --prepare && python3 scripts/prepare_sdl.py --prepare
# 3a. Linux: build a commit
wetrix-scripts/build_linux_native.sh HEAD          # -> local/app/<version>-linux/Fukami/bin/Fukami
# 3b. Windows: from a clone on a Windows drive, with generated\ and build-deps\ copied in
wetrix-scripts\build_windows.bat                    # -> local\app\<version>-windows\Fukami\Fukami.exe
```

Tools: Ghidra 12.2 with [ghidra-emotionengine-reloaded](https://github.com/chaoticgd/ghidra-emotionengine-reloaded), a
[PS2Recomp](https://github.com/ran-j/PS2Recomp) checkout (for its Ghidra export script), CMake, Ninja, Python 3.9+. Linux
builds use Fukami's Ubuntu 24.04 dependency set (`tools/linux-build/`); Windows builds need Visual Studio 2022 and
LLVM. Fukami's own build notes are in [BUILDING.md](BUILDING.md); how the runtime fits together is in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Credits

- [Fukami](https://github.com/danisandoval/fukami) by Dani Sandoval: the port this one is built on.
- [PCSX2](https://github.com/PCSX2/pcsx2) (GPL-3.0+): the GS renderer and SPU2 core.
- [PS2Recomp](https://github.com/ran-j/PS2Recomp) by ran-j (GPL-3.0): the recompiler and runtime Fukami started from.
- [SDL](https://libsdl.org/), [libchdr](https://github.com/rtissera/libchdr), [Dear ImGui](https://github.com/ocornut/imgui)
  and the other libraries listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Licence

Released under the **GNU General Public License v3.0** ([LICENSE](LICENSE)), like Fukami. PCSX2-derived code keeps its
upstream notices. The licence covers this project's source code only; Aqua Aqua is the property of its owners.
