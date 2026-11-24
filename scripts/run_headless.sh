#!/usr/bin/env bash
# Run the recompiled game on a private Xvfb display, muted, on 4 low-priority
# cores, and screenshot it at the given seconds.
#   scripts/run_headless.sh <ps2EntryRunner> <disc dir> <out dir> [seconds...]
set -uo pipefail
runner="$1"; disc="$2"; out="$3"; shift 3
shots=("${@:-10 30 55}")
mkdir -p "$out"; cd "$out"
disp=:91
Xvfb $disp -screen 0 1280x960x24 >/dev/null 2>&1 & xvfb=$!
trap 'kill $xvfb 2>/dev/null' EXIT
export DISPLAY=$disp LP_NUM_THREADS=4 PULSE_SERVER=unix:/nonexistent SDL_AUDIODRIVER=dummy
last=${shots[-1]}
nice -n 19 taskset -c 0-3 timeout $((last + 5)) "$runner" "$disc/SLES_500.53" > run.log 2>&1 &
game=$!
prev=0
for t in "${shots[@]}"; do
  timeout $((t - prev)) tail -f /dev/null; prev=$t
  ffmpeg -loglevel error -y -f x11grab -video_size 1280x960 -i $disp -frames:v 1 "shot-$t.png"
done
wait $game; echo "exit=$?" >> run.log
