#!/usr/bin/env bash
# Disc image -> verified game files -> Ghidra function map -> generated game code (generated/rr5).
# Everything game-derived lands in local/ and generated/ (both ignored by git): never commit or share them.
#
#   wetrix-scripts/generate.sh <your Aqua Aqua (USA) .cue, .bin or .iso> <PS2Recomp checkout> [--force]
#
# 1. verify_disc.py checks every file of the image against config/aquaaqua-disc.json (path, size,
#    SHA-256) and unpacks it to local/ntsc/disc. Any other disc, or a modified one, stops here.
# 2. Ghidra 12.2 with ghidra-emotionengine-reloaded analyses SLUS_201.62 headless, and the checkout's
#    ExportPS2Functions.java (ps2xRecomp/tools/ghidra) writes the function map.
# 3. scripts/wetrix_generate.py builds the in-tree recompiler (third_party/ps2recomp) and writes
#    generated/rr5; extra arguments (e.g. --force) go to it.
# Runs at low priority on 4 cores. GHIDRA_HOME defaults to /opt/ghidra_12.2_PUBLIC.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
image="$1"; recomp="$2"; shift 2
out="$here/local/ntsc"
ghidra="${GHIDRA_HOME:-/opt/ghidra_12.2_PUBLIC}"
mkdir -p "$out/disc" "$out/ghidra" "$out/export"

nice -n 19 python3 -I "$here/wetrix-scripts/verify_disc.py" "$image" --extract "$out/disc"

nice -n 19 taskset -c 0-3 "$ghidra/support/analyzeHeadless" "$out/ghidra" aquaaqua \
  -import "$out/disc/SLUS_201.62" -processor r5900:LE:32:default -overwrite \
  -scriptPath "$recomp/ps2xRecomp/tools/ghidra" \
  -postScript ExportPS2Functions.java "$out/export/aquaaqua.toml" "$out/export/aquaaqua.csv"

nice -n 19 python3 "$here/scripts/wetrix_generate.py" --elf "$out/disc/SLUS_201.62" \
  --ghidra-csv "$out/export/aquaaqua.csv" "$@"
