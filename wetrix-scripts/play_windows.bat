@echo off
rem Play Aqua Aqua on Windows with the AquaAqua build of this repository.
rem
rem Layout (the folder this file sits in):
rem   AquaAqua\        the packaged app (local\app\<version>-windows\AquaAqua from build_windows.bat)
rem   disc\          your disc's files: SLUS_201.62, SYSTEM.CNF, AUDIO\, DATA\, USR\ (never shared)
rem   saves\         memory cards (made on first run)
rem   play.bat       this file
rem Settings below can be changed here or set beforehand in the environment.
rem Keyboard: arrows move, Space = Cross, C = Circle, Z = Square, X = Triangle, Return = Start, Tab = Select.
rem A connected controller works too. F11 toggles fullscreen.
setlocal
set "HERE=%~dp0"
set "APP=%HERE%AquaAqua"
if not defined WETRIX_DISC set "WETRIX_DISC=%HERE%disc"
if not exist "%WETRIX_DISC%\SLUS_201.62" (
    echo Put the disc's files in %WETRIX_DISC% ^(SLUS_201.62, AUDIO, DATA, USR^).
    pause
    exit /b 1
)
if not exist "%HERE%saves" mkdir "%HERE%saves"

rem Picture: internal resolution 1-8 (5 is sharp at 4K; 2-3 is plenty at 1080p), fullscreen on.
if not defined RRV_PCSX2_GS_FULL_SCALE set RRV_PCSX2_GS_FULL_SCALE=5
if not defined RRV_WINDOW_FULLSCREEN set RRV_WINDOW_FULLSCREEN=1
if not defined RRV_WINDOW_SIZE set RRV_WINDOW_SIZE=1280x960

rem Widescreen: WETRIX_ASPECT=16:9, 16:10 or 21:9 (play-ultrawide.bat sets 21:9). The 3D shows more at the
rem sides (Hor+); the HUD keeps its shape, pinned to the screen edges in play; menus stay centred.
if not defined WETRIX_ASPECT set WETRIX_ASPECT=4:3
set WETRIX_HUD=
if "%WETRIX_ASPECT%"=="21:9" set WETRIX_HUD=0.5714286
if "%WETRIX_ASPECT%"=="16:9" set WETRIX_HUD=0.75
if "%WETRIX_ASPECT%"=="16:10" set WETRIX_HUD=0.8333333
if defined WETRIX_HUD (
    set WETRIX_WIDESCREEN=%WETRIX_ASPECT%
    set RRV_PCSX2_GS_ASPECT=%WETRIX_ASPECT%
    set RRV_PCSX2_GS_HUD_SCALE=%WETRIX_HUD%
    set RRV_PCSX2_GS_HUD_PATH1=1
    set RRV_PCSX2_GS_HUD_ZMIN=0xFFFF
    set RRV_PCSX2_GS_HUD_ZMAX=0xFFFF
    set RRV_PCSX2_GS_HUD_GAP=2,2
    set RRV_PCSX2_GS_HUD_LINK_OVERLAP=0.5
    set RRV_PCSX2_GS_HUD_WIDE_PICTURES=1
    set RRV_PCSX2_GS_HUD_STICKY=1
    set RRV_PCSX2_GS_HUD_PLAY=1
    set RRV_PCSX2_GS_HUD_MENU_CENTRE=1
    set RRV_PCSX2_GS_HUD_PICTURE_Z=0
    set RRV_PCSX2_GS_HUD_CENTRE_BOX=-135,135,72,125
    set RRV_PCSX2_GS_HUD_PIVOT_BOX=240,330,-40,100,287
)

set "RRV_GATE3_BOUND_WORKLOAD=%APP%\share\workload\bound-workload.txt"
set "RRV_GATE3_MC_ROOT=%HERE%saves"
set RRV_GATE3_MC_PERSISTENT=1
set RRV_GATE3_LIVE_PAD=1
if not defined RRV_GATE3_REALTIME set RRV_GATE3_REALTIME=1
if not defined RRV_PCSX2_GS_VSYNC set RRV_PCSX2_GS_VSYNC=1
set RRV_GS_EXECUTION=worker-sync
set RRV_VU1GS_EXECUTION=owner-async
rem VU1 (geometry) and the GS on two threads: VU1 is the heaviest work, so it gets a core of its own.
if not defined RRV_VU1GS_SPLIT set RRV_VU1GS_SPLIT=1
set RRV_GS_RENDER_MODE=full
rem AquaAqua's launcher default: no hardware mipmapping (with it, the intro planet shows white holes).
if not defined RRV_PCSX2_GS_FULL_HWMIPMAP set RRV_PCSX2_GS_FULL_HWMIPMAP=0
rem Native hot functions (exact; AquaAqua's launcher default): faster loading screens.
if not defined RRV_RR5_NATIVE_HOT set RRV_RR5_NATIVE_HOT=1
rem Fast loads: no frame pacing while the game reads the disc (0 to load at the PS2's speed).
if not defined WETRIX_FAST_LOADS set WETRIX_FAST_LOADS=1
rem Sharper menus and HUD: 4x upscaled replacements of the game's UI textures, if textures\SLUS-20162\replacements
rem is there (made from your own disc with wetrix-scripts\upscale_textures.py). They alone are filtered bilinearly,
rem which keeps their edges smooth. Set WETRIX_HD_UI=0 to turn them off.
if not defined WETRIX_HD_UI set WETRIX_HD_UI=1
if "%WETRIX_HD_UI%"=="1" if exist "%HERE%textures\SLUS-20162\replacements" (
    set "RRV_PCSX2_GS_TEXTURES_DIR=%HERE%textures"
    set RRV_PCSX2_GS_TEXTURE_SERIAL=SLUS-20162
    set RRV_PCSX2_GS_LOAD_TEXTURES=1
    set RRV_PCSX2_GS_LINEAR_REPLACEMENTS=1
)
rem No PATH3-before-VIF1 hold (a Ridge Racer V timing rule): here it let small texture uploads
rem overtake their own setup, which left the helper character's hat and body black.
set RRV_GIF_PATH_LATENCY=0
set RRV_AQUA_CHILD=1
set "RRV_BOOT_ARGV0=cdrom0:\SLUS_201.62;1"
rem Both streams go to the log: with stdout unset, PCSX2 attaches to this console and reopens stderr onto it.
"%APP%\AquaAqua.exe" "%WETRIX_DISC%\SLUS_201.62" > "%HERE%last-run.log" 2>&1
