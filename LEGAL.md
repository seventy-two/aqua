# Legal notes

**This project is not affiliated with, authorised, sponsored or endorsed by the rights holders of Aqua Aqua (The 3DO
Company, Zed Two, or their successors), Sony Interactive Entertainment or anyone else.** *Aqua Aqua*, *Wetrix* and
*PlayStation* are trademarks of their respective owners; they are used here only to say which game this software works
with.

## What this project is

A compatibility layer: a runtime plus tools that let an Aqua Aqua binary that **you own** run natively. It is not an
emulator and it does not run other games. It is a fork of [Fukami](https://github.com/danisandoval/fukami) (Ridge
Racer V), under the same licence.

## What this repository and its releases contain

- Source code written for this project and for Fukami, and code derived from GPL-licensed projects (PCSX2,
  PS2Recomp), under the GNU General Public License v3.0 ([LICENSE](LICENSE), [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
- No disc data, executable, IOP modules, textures, models, audio, videos or any other asset, and no PS2 BIOS (the
  kernel is reimplemented). `config/aquaaqua-disc.json` holds only the sizes and SHA-256 hashes of the disc's files,
  used to check your copy. Where the VU microcode is recompiled ahead of time, the generator records SHA-1 hashes of
  the loops it recognises, not the microcode.
- Release builds also contain the game's code **translated into native machine code** by the recompiler, as Fukami's
  releases do. A release never contains disc data, the original executable, the IOP modules, textures, models, audio,
  videos or any other asset: the app unpacks those from your own disc image, after checking it.
- The source repository contains no game code at all: it is generated on your computer from your own disc
  (`wetrix-scripts/generate.sh`) and kept in ignored folders (`generated/`, `local/`). The same goes for HD textures,
  which are made from your own disc's textures and are never shipped.

## What you must provide

- A legally obtained copy of Aqua Aqua (USA), dumped by you from your own disc. The tools and the app verify every file
  on it by SHA-256 and refuse anything else. Do not ask for, offer or link to game files in this project.
- The project contains no copy-protection circumvention and does not accept work on it.

## Takedown and contact

If you represent a rights holder and believe something in this repository should not be here, please contact the
maintainer listed on the repository profile; it will be dealt with promptly.
