#!/usr/bin/env bash
# Spike pipeline: disc image -> Ghidra function map -> PS2Recomp C++ -> runtime.
# Everything game-derived lands in local/ (ignored by git).
#
#   scripts/generate.sh <game.bin> <PS2Recomp checkout>
#
# Needs Ghidra 12.2 with ghidra-emotionengine-reloaded installed, 7z, and a
# built PS2Recomp (ps2_recomp, ps2_analyzer). Runs at low priority on 4 cores.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
bin="$1"; recomp="$2"
local="$here/local"
ghidra="${GHIDRA_HOME:-/opt/ghidra_12.2_PUBLIC}"
mkdir -p "$local/disc" "$local/ghidra" "$local/export"

nice -n 19 python3 -I "$here/scripts/bin2iso.py" "$bin" "$local/game.iso"
7z x -y -o"$local/disc" "$local/game.iso" >/dev/null
echo "expected SLES_500.53 sha256 674a83919ae0fc197e259cecce9be137599df5b5b592889ecdd8389408087f96"
sha256sum "$local/disc/SLES_500.53"

nice -n 19 taskset -c 0-3 "$ghidra/support/analyzeHeadless" "$local/ghidra" wetrix2 \
  -import "$local/disc/SLES_500.53" -processor r5900:LE:32:default -overwrite \
  -scriptPath "$recomp/ps2xRecomp/tools/ghidra" \
  -postScript ExportPS2Functions.java "$local/export/wetrix2.toml" "$local/export/wetrix2.csv"

nice -n 19 "${PS2_ANALYZER:-$recomp/out/build/ps2xAnalyzer/ps2_analyzer}" "$local/disc/SLES_500.53" "$local/export/analyzer.toml"
python3 -I "$here/scripts/merge_stubs.py" "$local/export/wetrix2.toml" "$local/export/analyzer.toml" "$local/export/merged.toml"
python3 -I "$here/scripts/code_pointers.py" "$local/disc/SLES_500.53" "$local/export/wetrix2.csv" "$local/export/merged.toml" "$local/export/final.toml"
nice -n 19 "${PS2_RECOMP:-$recomp/out/build/ps2xRecomp/ps2_recomp}" "$local/export/final.toml"
