# Aqua Aqua user guide

Aqua Aqua (PlayStation 2, USA, `SLUS-20162`) running natively on Windows. **No game data is included: you need your
own copy of the game.** This project is not affiliated with or endorsed by the game's rights holders or Sony.

## What you need

- A Windows 10/11 PC (x86-64) with a graphics card that runs Direct3D 11 (or Vulkan).
- Your own copy of Aqua Aqua (USA), dumped from your disc: a `.cue`/`.bin` pair, a `.bin`, an `.iso` or a CHD.
- About 400 MB of free space for the game files, plus your saves.
- Optional: a game controller (DualShock 4/5, Xbox or any SDL-supported pad).

Only the USA disc is supported. A different release (such as the European *Aqua Aqua: Wetrix 2.0*) or a damaged dump is
refused with a message, and nothing is written.

## Windows

1. Unzip `AquaAqua-<version>-windows-x86_64.zip` anywhere and run **AquaAqua.exe**. The Visual C++ runtime is included.
2. It asks for your disc image. You can also drop the image on AquaAqua.exe. It checks every file on the disc and
   unpacks them once into `%LOCALAPPDATA%\AquaAqua`, where your settings and saves live too. You can delete the image
   afterwards.
3. The game starts full screen. Direct3D 11 is used by default; if it does not start or misbehaves with your graphics
   driver, set **Graphics API** to Vulkan in the menu.

Windows SmartScreen may warn about an app from an unknown publisher the first time (the release is not signed): choose
**More info**, then **Run anyway**.

## Controls

| PS2 | Controller | Keyboard |
|---|---|---|
| Cross / Circle / Square / Triangle | A / B / X / Y | Space / C / Z / X |
| D-pad | D-pad | Arrow keys |
| L1 / R1 | Shoulders | Q / E |
| Start / Select | Start / Back | Return / Tab |
| Menu | Guide / Home button | Esc or F1 |
| Fullscreen | | F11 |

There is no in-game remapping yet.

## The menu and settings

Esc, F1 or the controller's Guide button opens the settings menu over the game. Changes are saved at once; settings
marked *restart* apply after **Restart** in the menu. Everything the menu changes is in `aqua.ini` (below), so you can
also edit it while the game is closed.

Main options: **Widescreen** (4:3, 16:9, 16:10, 21:9: the 3D shows more at the sides and the HUD keeps its shape),
**Internal resolution** (2-3 is plenty at 1080p, 5 is sharp at 4K), anti-aliasing (AA1, FXAA, CAS), anisotropic
filtering, texture filtering, **HD textures**, **Fast loading**, fullscreen, and a Performance section.

**Quit:** the menu's **Quit**, or close the window. A save is safe even if power is lost mid-save; the previous one is
kept.

## Your files

Everything lives in `%LOCALAPPDATA%\AquaAqua`:

| Item | What it is |
|---|---|
| `aqua.ini` | Your settings (the menu writes it; you can edit it while the game is closed) |
| `mc\` | Your memory card (saves) |
| `disc\` | The unpacked game files |
| `textures\` | Optional HD textures (below) |
| `sessions\` | One log folder per play session; only created when **Write logs** (Game section) is on |

A setting missing from `aqua.ini` (for example one added by a newer version) uses the app's default; the app does not
rewrite your file for that. The menu has **Show saves** and **Show logs**. To start over, quit and delete the folder
(your saves go with it).

### HD textures

Sharper menus, HUD, land and skies can be made on your own PC from textures the game dumps while you play, with
ComfyUI (`wetrix-scripts/upscale_textures.py` and `wetrix-scripts/detail_textures.py` in the repository). They are
made from the game's art, so they are never shipped. Put them in `textures\SLUS-20162\replacements`; **HD textures**
in the menu turns them on and off.

### Advanced: environment variables

`aqua.ini` has an `[env]` section for advanced users. Only a short list of names is accepted (documented in the
comments of the file). Any other `RRV_` variable is for debugging the game itself and needs `enabled = true` under
`[developer]`. Some of those variables write files into your folders; leave developer mode off unless you know why you
are turning it on.

## Troubleshooting

- **"This disc image can't be used":** it is not the USA disc, or the dump is damaged. Dump it again.
- **The game stops at once with a message about the disc files:** the files in `disc\` have changed. Delete the
  `disc` folder and start again; you will be asked for the image.
- **A crash or odd behaviour:** turn on **Write logs** in the menu (Game), restart, reproduce it, then open **Show
  logs** and attach the newest `sessions\` folder to an issue (it contains no game data).

## Known issues

- The intro movies are not played yet.
- Only Windows has a release; Linux builds from source (see the README).
