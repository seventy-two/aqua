@echo off
rem Build the Windows x86-64 Wetrix product from a clone of this repository on a Windows drive.
rem
rem Needs: Visual Studio 2022 (C++ workload: vcvars64, its CMake and Ninja), LLVM (clang-cl, lld-link) in
rem C:\Program Files\LLVM, Git and Python 3.10+. The clone also needs, copied in (both ignored by git):
rem   generated\               the game code from scripts\wetrix_generate.py (never commit or share it)
rem   build-deps\pcsx2-2.8.2\  the pinned PCSX2 checkout (scripts\prepare_dependencies.py --prepare)
rem Run it with the low-priority launcher (4 cores, below-normal priority), from the clone's folder:
rem   powershell -File %TEMP%\lowbuild.ps1 -dir E:\wetrix2      (runs build.bat; this file is copied there)
rem Output: local\app\...\AquaAqua\AquaAqua.exe; the log is build.log.
setlocal
cd /d "%~dp0"
if not exist scripts\build_product_runtime.py cd ..
set ROOT=%CD%
call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul || goto :fail
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
rem The PCSX2 checkout and this clone may be owned by another user (copied from WSL).
set GIT_CONFIG_COUNT=1
set GIT_CONFIG_KEY_0=safe.directory
set GIT_CONFIG_VALUE_0=*
rem Windows Python's own certificate store can miss an intermediate (CERTIFICATE_VERIFY_FAILED): use certifi's.
for /f "delims=" %%c in ('python -c "import certifi;print(certifi.where())" 2^>nul') do set "SSL_CERT_FILE=%%c"
rem lowbuild.ps1 sets _CL_=/MP4 for cl.exe; clang-cl reads _CL_ too and takes /MP4 for a file. Ninja's -j limits jobs.
set _CL_=
set JOBS=4

echo == SDL
python scripts\prepare_sdl.py --prepare --jobs %JOBS% || goto :fail

echo == PCSX2 dependencies
python scripts\build_pcsx2_windows_deps.py || goto :fail

echo == GS bridge
set "PCSX2_SOURCE_DIR=%ROOT%\build-deps\pcsx2-2.8.2"
rem A new folder whenever the bridge patches change (the bridge is only built when its manifest is missing).
set "PCSX2_GS_BRIDGE_BUILD_DIR=%ROOT%\build\win-bridge-hud24"
set CMAKE_BUILD_TYPE=Release
if not exist "%PCSX2_GS_BRIDGE_BUILD_DIR%\rrv-pcsx2-gs-bridge-manifest.json" (
    python scripts\build_pcsx2_gs_bridge.py --jobs %JOBS% || goto :fail
)

echo == product
rem SDL 2.32.10 defines _m_prefetch itself for clang under MSVC (guarded by __PRFCHWINTRIN_H); clang 23+ has it
rem built in and rejects the redefinition. Predefining the guard skips SDL's copy.
set "CFLAGS=-D__PRFCHWINTRIN_H"
set "CXXFLAGS=-D__PRFCHWINTRIN_H"
python scripts\build_product_runtime.py --build-root "%ROOT%\build-product-win" ^
    --bridge-manifest "%PCSX2_GS_BRIDGE_BUILD_DIR%\rrv-pcsx2-gs-bridge-manifest.json" ^
    --pcsx2-spu2-source "%ROOT%\build-deps\pcsx2-2.8.2" --parallel %JOBS% --incremental || goto :fail

echo == package
python scripts\package_aqua_windows.py --build "%ROOT%\build-product-win" --output "%ROOT%\local\app" --zip || goto :fail
echo == done
exit /b 0

:fail
echo == FAILED
exit /b 1
