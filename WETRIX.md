# wetrix2

An attempt at a native PC port of **Aqua Aqua: Wetrix 2.0** (PlayStation 2, Europe, `SLES_500.53`)
by static recompilation, the way [Fukami](https://github.com/danisandoval/fukami) does Ridge Racer V:
the game's MIPS code is translated ahead of time into C++ with
[PS2Recomp](https://github.com/ran-j/PS2Recomp) and run on a PS2 hardware layer.

**Status: spike.** Nothing here plays yet. This repository holds tools and notes only; it contains no
game code, data or generated output. You need your own disc image.

## The game

| | |
|---|---|
| Boot file | `SLES_500.53` (PAL, 50 Hz), stripped, about 0.9 MB of code |
| SHA-256 | `674a83919ae0fc197e259cecce9be137599df5b5b592889ecdd8389408087f96` |
| Engine | RenderWare 3 (Criterion, mid-2000), with VU1 microcode as DVP overlays |
| Libraries | Sony SDK 1.6.2–1.6.5 (libgraph, libdma, libcdvd, libmc, libpad, libmpeg, libipu) |
| IOP | `IOPRP165.IMG` reboot image, Sony pad/memory-card/SPU2 drivers, the game's own `BGM.IRX` + `IPMEM.IRX` |
| Movies | `IMAGINEE.PSS`, `RWPAL.PSS` (MPEG via the IPU) |

## Pipeline

```sh
scripts/generate.sh "Aqua Aqua - Wetrix 2 (Europe) (En,Fr,De,Es,It).bin" /path/to/PS2Recomp
```

1. `bin2iso.py` turns the MODE2/2352 image into an ISO; 7z unpacks it to `local/disc/`.
2. Ghidra 12.2 with [ghidra-emotionengine-reloaded](https://github.com/chaoticgd/ghidra-emotionengine-reloaded)
   (`r5900:LE:32:default`) analyses the ELF headless and runs PS2Recomp's `ExportPS2Functions.java`.
3. `ps2_analyzer` names the Sony SDK functions by signature; `merge_stubs.py` adds them to Ghidra's config.
4. `ps2_recomp` writes the C++ to `local/export/output/`.
5. The generated files go into PS2Recomp's `ps2xRuntime` (`src/runner/`, `include/`) and build as `ps2EntryRunner`.
6. `code_pointers.py` scans the data sections for pointers into code that no function starts at
   (callback and handler tables reached only by indirect calls) and adds them as `entry_points`.

Then build and run:

```sh
scripts/build_runtime.sh local/export/output /path/to/PS2Recomp   # GCC: -march=x86-64-v3
scripts/run_headless.sh /path/to/PS2Recomp/out/rt/ps2xRuntime/ps2EntryRunner local/disc local/run 10 30 55
```

PS2Recomp is used at the commit in `patches/ps2recomp/BASE`, with the patches in that folder applied.

## Progress

| Date | Where it gets to |
|---|---|
| 24 Nov 2026 | ELF loads, GS reset, first GIF/VIF1 DMA; stopped at `sceDmaRecvN` (fromSPR), now implemented |
| 24 Nov 2026 | Next stop: indirect call into an unmarked empty function (`0x1BB918`); fixed by `code_pointers.py` |
| 24 Nov 2026 | IOP runs the game's own `BGM.IRX` ("Aquaqua BGM driver version 1.65a"), pad and memory-card modules; `FILES.PAK` opens |
| 24 Nov 2026 | Legal screen (only some glyphs draw), **Select Language** screen complete and answers the pad, LOADING screen with the characters and a moving bar |
| 24 Nov 2026 | Then solid magenta: both threads alive (game code running, window presenting). Most likely the first 3D scene (RenderWare VU1 pipelines), which upstream's renderer doesn't draw |

| 24 Nov 2026 | **Fukami fork**, target switched to the US release (SLUS_201.62, NTSC: Fukami's clock and CRTC are NTSC only). Builds natively in WSL; boots on PCSX2's Vulkan GS |
| 25 Nov 2026 | Fixed on the way: dispatch shadowing (nested Ghidra ranges hid SDK stubs), unmarked functions (gaps, data pointers, lui+addiu), sceDmaRecvN/Recv, SifGet/SetReg syscalls, INTC/alarm policies, guest CP0 Status, callback stacks, SPR DMA completions, CHCR.TAG, IRQ-tag chain ends, INTC_STAT acknowledge, PMODE across buffer flips |
| 25 Nov 2026 | Runs at full speed without errors; RenderWare's VU1 microcode runs through the AOT path and the GS receives real draw data, but the screen stays black: the game waits in RenderWare's DMA queue (0x1A7AB0, in-flight count >= 4) after ~365 VIF1 completions |
| 25 Nov 2026 | Reference: PCSX2 2.8.2 built from source with trace hooks (local/pcsx2-ref, Qt 6.10.1 in /opt/qt, KDDockWidgets in /opt/pcsx2-qt-deps), runs the real game with the user's BIOS. Comparing traces found the DMAC interrupt timing bug (taken inside the kicking CHCR write) |
| 25 Nov 2026 | Plus a sceSpu2Remote stand-in (the boot sound asserts' BREAK left EXL set): **first picture**, the legal screen, at ~58 s. Capitals missing from the font (as in the spike: upstream of the GS) and the picture magnified/cropped |
| 25 Nov 2026 | **Legal screen correct** (all glyphs, right scale, fades out on time): the runtime's libgraph stand-ins laid out Ridge Racer's 448-line field-mode buffers, so the second framebuffer overlapped the font atlas's top rows (capitals, digits, punctuation) and the display showed a quarter of the frame. The game's own libgraph display and draw-environment code now runs instead (found by comparing GS register writes and image transfers with the reference) |
| 25 Nov 2026 | Boot speed fixed (interrupt storms: timer handler ~12x per overflow, VBlank handler every checkpoint, quiet checkpoint path never armed): legal screen 10 s, LOADING 20 s, as on PCSX2 |
| 25 Nov 2026 | Intro movie skipped (no MPEG decoder; open/play/tear-down at 0x14F740/0x14F510/0x14F928): **3DO, Imagineer, Zed Two and Aqua Aqua logos, then the main menu** (~170 s). The 3D space intro renders black |
| 25 Nov 2026 | Menus and Quick Puzzle reachable with the pad (Options, Stage Select, LOADING, gameplay HUD) |
| 25 Nov 2026 | **3D renders** (professor on the main menu, LOADING characters, falling pieces): the recompiler's PEXEW read `$zero` and used the wrong shuffle, so the colour-scale quadword the game builds with `mfc1`/`pexew`/`ppacw` lost y and w, and every RenderWare vertex had green and alpha 0. Found by diffing VU1 data memory with the reference. The landscape, the menu globe and its water background still don't show (vertices off-screen) |
| 25 Nov 2026 | Next suspect, fixed: VU0 `vf0` was (0,0,0,0) on the EE side, not the hardwired (0,0,0,1), so RenderWare's matrix multiply (`vmaddw ..., $vf0w`) dropped every parent translation (camera at (0,0,-75) instead of (4464,4464,4389)) |
| 25 Nov 2026 | **Gameplay renders**: the space intro, the main menu globe and water background, Stage Select previews and Quick Puzzle's landscape, with pieces falling and building walls. Last fix: LWU sign-extended (it is a zero-extending load), so the matrix rows RenderWare packs with `lwu`/`dsll32`/`or` got 0xFFFFFFFF lanes |
| 25 Nov 2026 | **Sound**: the game's sceSpu2Remote reaches Fukami's host RSPU2DRV and PCSX2 SPU2 core (plus SetTransferMode/StartAddr, SpuWrite, IsTransferCompleted, GetKeyStatus); BGM.IRX (RPC 0x12345) is a host module (`src/audio/wetrix_bgm.cpp`) streaming the `.INT` files (48 kHz PCM, 0x200-byte L/R blocks). Also needed: BGM.IRX's master volume passed to the SPU2 (SpuInit zeroes it), and `sceSifLoadIopHeap` actually loading the effect banks (it was an empty stub) |
| 25 Nov 2026 | **Speed ~2.4x**: RenderWare's DMA queue wait (0x1A7AB0) runs di/ei every pass, and the quiet and lazy checkpoint windows wanted an exact CP0 Status match, so ~66M checkpoints per 10 s took the full path. Both windows now tolerate IE/EIE/IM changes when nothing would be deliverable even with interrupts on. Unpaced on 4 cores with lavapipe: 48 -> 117 guest s per 125 s (94 %); main menu at ~105 s (was ~190 s). The attract demo renders as on the reference |
| 25 Nov 2026 | **Windows build** (`wetrix-scripts/build_windows.bat`, MSVC 2022 env + LLVM 23 clang-cl, 4 jobs): runs at full speed on Direct3D 11 with music and effects. Fixes on the way: certifi CA bundle for downloads, tar extraction on Python 3.10, patches checked out byte-for-byte, `_CL_` cleared for clang-cl, SDL 2.32's `_m_prefetch` skipped for clang 23. Playable folder `E:\AquaAqua` (Fukami\, disc\, saves\, play.bat from `wetrix-scripts/play_windows.bat`) |
| 26 Nov 2026 | **Spin skip** (`SPIN_SKIPS` in `scripts/wetrix_generate.py`): RenderWare's DMA-queue wait (back-edge 0x1A7B58) jumps to the end of the lazy window. Unpaced Linux 117 -> 170 guest s per 125 s; Windows now keeps real time at ~0.7 core (vsync-capped). The game flips at ~60 Hz of guest time throughout (DISPFB trace with VBlank counts) |
| 26 Nov 2026 | **Helper texture fixed**: the helper's hat/arms/body were black because Fukami's `RRV_GIF_PATH_LATENCY` hold (Ridge Racer V: a small PATH3 packet kicked after a VIF1 chain beats that chain's PATH1 output) also held VIF1 chains whose texture-upload setup goes out as PATH2 DIRECT, so each mip chain's 8x8 PSMT8 level data (80 B on PATH3) reached the GS before its BITBLTBUF/TRXDIR: the 16x16 transfer got 352 B and the 8x8 none (reference: 272 and 80; `WETRIX_GS_XFER_TRACE`, reference `WETRIX_REF_TRACE`). Both launchers set `RRV_GIF_PATH_LATENCY=0`. Not the cause: vertex colour, CLUT, HW mipmapping, VU1 AOT, the RR5 GS hacks (TextureInsideRt, PALTEX, CPU sprite BW) |
| 26 Nov 2026 | **Fast loads** (`WETRIX_FAST_LOADS=1`, on in both launchers; 0 restores the PS2's timing). Most of each LOADING screen is a fixed animation: after the work the game restarts the bar at 0 and waits ~14 s for its per-frame handler (sub_00108548) to fill it (waits at 0x10803C, 0x107C1C); the generated code now fills it there. The real-time pacer also stops waiting while the disc is read or the load-time subdivision (sub_001AF578) runs, and that function is a native hot function (`NATIVE_HOT`; `RRV_RR5_NATIVE_HOT=1` now set by both launchers). Paced: boot load 20 s -> ~3 s, after the logos 10 s -> ~1.5 s, stage load ~9 s -> ~2 s. Trace: `WETRIX_FAST_LOADS_TRACE=1` |
| 26 Nov 2026 | **HD UI textures**: PCSX2's texture dumping/replacement works in the bridge (patch `tools/patches/pcsx2-gs-bridge-wetrix-textures.patch`, stacked last on Linux and Windows: the folder comes from `RRV_PCSX2_GS_TEXTURE_SERIAL` as there is no VM; `RRV_PCSX2_GS_TEXTURES_DIR`, `RRV_PCSX2_GS_DUMP_TEXTURES=1`, `RRV_PCSX2_GS_LOAD_TEXTURES=1`). 29 UI sheets (menu text, buttons, digits, pad icons; no character art) upscaled 4x with RTX VSR in the G: ComfyUI (`wetrix-scripts/upscale_textures.py`; alpha clamped to the PS2's 0..128). Point-sampled sprites alias with larger textures, so the launcher forces bilinear (`RRV_PCSX2_GS_TEXTURE_FILTER=bilinear`). `play.bat` loads `textures\SLUS-20162\replacements` when present (`WETRIX_HD_UI=0` off). Textures stay under `local/` / `E:\AquaAqua\textures`, never committed |
| 26 Nov 2026 | **Sound fix**: SpuIsTransferCompleted answered at once and a second SpuWrite cut the first short, so half the effect bank stayed empty and menu/move sounds ran on into a voice sample (the per-input 'oof'); transfers now finish first (`WETRIX_KON_TRACE`, `WETRIX_SPU_DUMP`, reference `WETRIX_REF_KON`/`WETRIX_REF_WAV`). **Widescreen**: `WETRIX_WIDESCREEN` widens `RwCameraSetViewWindow` (0x191510) for Hor+; the HUD un-stretch runs on PATH1 for Z exactly 0xFFFF with a 2 px clustering gap (`RRV_PCSX2_GS_HUD_PATH1`, `_ZMIN/_ZMAX`, `_GAP`); `play.bat` `WETRIX_ASPECT=16:9/16:10/21:9`, `play-ultrawide.bat`. **More HD textures**: 51 scenery/effect sheets of the first stage (other eras are locked on an empty card; no character art) |
| 26 Nov 2026 | Training and Options screens dumped; 9 more menu sheets upscaled (lesson list, lesson text, speech bubble, titles, backgrounds): 89 replacements. A CodeBreaker save (`.cbs`, BASLUS-20162) to unlock the other eras is waiting on a tool to unpack it (mymcplus; its install needs the owner's permission) |
| 26 Nov 2026 | Save import: the owner's CodeBreaker save unpacked with mymcplus (scratchpad venv) into `mc0/BASLUS-20162/` (icon.sys, aqua.ico, BASLUS-20162); it unlocks all five eras and Story Puzzle. Eras 2-5 dumped (on the stage select, 4 s between era changes) and 75 more scenery sheets upscaled (no character art): 164 replacements |
| 27 Nov 2026 | **GAME OVER fix**: the letters swelled past the camera and turned inside out. Their wobble is `0.8 (1 + exp(-t/8) (0.5 + 0.5 cos 40t))` (0x137E08), and the game's libm is built with software doubles (argument in a0/a1, result in v0), while the runtime's stand-ins for exp, pow, ceil and fabs take and return single floats in the FPU registers. exp's returned its argument, so the decay became a line heading to -91. These four now run the game's own code (`UNSTUBBED_SDK_FUNCTIONS`); found with `WETRIX_FN_TRACE` (arguments and results of chosen functions) on the RenderWare frame calls, then on the maths the scale comes from. `rec <s>` in both runners records video. |
| 27 Nov 2026 | **Menus, loading screen, more textures.** Outside play (`RRV_PCSX2_GS_HUD_MENU_CENTRE=1`) every 2D piece keeps the 4:3 layout centred (the Options panels and Select bar had split to the right edge). The LOADING picture is a textured sprite at depth 0, not 0xFFFF, so the HUD code never saw it: `RRV_PCSX2_GS_HUD_PICTURE_Z=0` treats full-width sprites at that depth as pictures (one known leftover: the bar's progress block still sits left of the bar). 183 more replacements: HUD icons, silver ball, tube water frames, then (the owner's ask) the character art, faces, LOADING picture and logos too: 347 in all. `RRV_TEST_PAD_SCRIPT` / `RRV_TEST_EXIT_AFTER_S` drive hidden test runs (also over a connected controller). Living room PC (RTX 3080, i5-7600K, 4K): installed in `D:\AquaAqua` with `play-16x9.bat`; hidden test reached gameplay at 30-40 % CPU, but the Windows log stops before the exit statistics, so full speed is not confirmed. |
| 28 Nov 2026 | **CPU: VU1 4.5x lighter at peaks** (masked VIF1 UNPACK fast path, hand-written RenderWare vertex output loop `RRV_VU_HLE`, EFU ops native): on the living room PC the rrv-vu1 thread peaks at 49 % of a core (was 78 %), hitches in play 52 (was 66). **4096 land and sky textures** (`wetrix-scripts/detail_textures.py`): each era's ground is one 256 texture stretched over the board (~8 px per texel at 4K), so RTX upscaling only blurred it; Krea img2img adds detail in two passes (1024 whole, then 1024 tiles at 2048), the original's broad colour put back each time, RTX to 4096. The sky is built from panels whose UVs do not meet, so sharp sky detail shows seams: space skies keep the smooth gas plus a wrapping procedural star field, cloud/sunset skies a smooth 4096 upscale with light grain. Eras 1-4 done (7 land, 9 sky); era 5's circuit board tiles many times and is left as is. Era 2 had never been dumped: 25 more 4x replacements (372 in all). Era navigation for tests with the unlocked card (`mc-save`): Return 40 s, Down 46, Cross 48 (stage select ~51 s), Right per era, Cross x3; at 4K/scale 5 under llvmpipe everything takes ~2.3x longer |

## Next (spike notes)

- Bring in Fukami's layer: PCSX2's GS as the renderer, VU1 microcode compiled ahead of time, guest-time clock, SPU2 audio.
  Fukami is tied to Ridge Racer V (ELF hash checks, `rrv` names), so this means forking it and making the game a parameter.
- Missing glyphs on the legal screen: a texture/CLUT upload case in upstream's GS; check again under PCSX2's GS before fixing.
- PAL 50 Hz: decide whether to keep the game's timing or patch its logic for 60.
