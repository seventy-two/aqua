#!/usr/bin/env bash
# Copy the generated C++ into a PS2Recomp checkout's runtime and build ps2EntryRunner.
#   scripts/build_runtime.sh <generated output dir> <PS2Recomp checkout>
# Low priority, 4 jobs. GCC needs SSE4.1/AVX enabled explicitly (MSVC doesn't).
set -euo pipefail
gen="$1"; recomp="$2"
rt="$recomp/ps2xRuntime"
find "$rt/src/runner" -name '*.cpp' -delete
cp "$gen"/*.cpp "$rt/src/runner/"
cp "$gen"/*.h "$rt/include/"
if [ ! -f "$recomp/out/rt/build.ninja" ]; then
  cmake -S "$recomp" -B "$recomp/out/rt" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_ANALYZER=OFF \
    -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_ENABLE_SCCACHE=OFF \
    -DCMAKE_CXX_FLAGS=-march=x86-64-v3 -DCMAKE_C_FLAGS=-march=x86-64-v3
else
  cmake "$recomp/out/rt" >/dev/null   # pick up the new file list (CONFIGURE_DEPENDS)
fi
nice -n 19 ninja -C "$recomp/out/rt" -j4 ps2EntryRunner
