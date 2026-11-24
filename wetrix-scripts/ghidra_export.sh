#!/usr/bin/env bash
# Analyse the game ELF with Ghidra (headless) and export PS2Recomp's function map.
#
#   wetrix-scripts/ghidra_export.sh <ELF> <out dir>     -> <out dir>/functions.csv (+ functions.toml)
#
# Needs Ghidra 12.2 with ghidra-emotionengine-reloaded (language r5900:LE:32:default).
# About a minute, at low priority on 4 cores.
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
elf=$(realpath "$1"); out=$(realpath -m "$2")
ghidra="${GHIDRA_HOME:-/opt/ghidra_12.2_PUBLIC}"
mkdir -p "$out/ghidra-project"
nice -n 19 taskset -c 0-3 "$ghidra/support/analyzeHeadless" "$out/ghidra-project" game \
  -import "$elf" -processor r5900:LE:32:default -overwrite \
  -scriptPath "$repo/tools/ghidra" \
  -postScript ExportPS2Functions.java "$out/functions.toml" "$out/functions.csv" > "$out/ghidra.log" 2>&1
echo "$(($(wc -l < "$out/functions.csv") - 1)) functions -> $out/functions.csv"
