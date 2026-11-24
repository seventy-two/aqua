#!/usr/bin/env bash
# Run the recompiled game on a private Xvfb display (never the desktop), muted,
# on 4 low-priority cores, and follow a timed script of key presses and
# screenshots.
#
#   scripts/run_headless.sh <ps2EntryRunner> <disc dir> <out dir> [step...]
#
# A step is <seconds>:<action>, actions run in order at that many seconds
# after launch:
#   shot          screenshot of the game window -> shot-<seconds>.png
#   key <name>    tap a key (xdotool names: F1, Return, x, Left...)
#   hold <name>   hold a key for 0.3 s
# Default: screenshots at 10, 30 and 55 s. The debugger starts hidden (F1 shows it).
# Keyboard pad: arrows/WASD, x/space = Cross, c = Circle, z = Square,
# v = Triangle, Return = Start, Tab = Select.
set -uo pipefail
runner="$1"; disc="$2"; out="$3"; shift 3
steps=("$@")
[ ${#steps[@]} -eq 0 ] && steps=("10:shot" "30:shot" "55:shot")
mkdir -p "$out"; cd "$out"; rm -f shot-*.png
disp=:91
Xvfb $disp -screen 0 1280x960x24 >/dev/null 2>&1 & xvfb=$!
trap 'kill $xvfb 2>/dev/null' EXIT
export PS2X_DEBUG_UI_HIDDEN=1 DISPLAY=$disp LP_NUM_THREADS=4 PULSE_SERVER=unix:/nonexistent SDL_AUDIODRIVER=dummy
last=${steps[-1]%%:*}
nice -n 19 taskset -c 0-3 timeout $((last + 5)) "$runner" "$disc/SLES_500.53" > run.log 2>&1 &
game=$!
start=$(date +%s.%N)
for step in "${steps[@]}"; do
  at=${step%%:*}; action=${step#*:}
  wait_s=$(echo "$at - ($(date +%s.%N) - $start)" | bc)
  if (( $(echo "$wait_s > 0" | bc) )); then timeout "$wait_s" tail -f /dev/null; fi
  win=$(xdotool search --onlyvisible --class "" 2>/dev/null | tail -1)
  case "$action" in
    shot)
      if [ -n "$win" ]; then
        eval "$(xdotool getwindowgeometry --shell "$win")"
        ffmpeg -loglevel error -y -f x11grab -video_size "${WIDTH}x${HEIGHT}" -i "$disp+$X,$Y" -frames:v 1 "shot-$at.png"
      else
        ffmpeg -loglevel error -y -f x11grab -video_size 1280x960 -i $disp -frames:v 1 "shot-$at.png"
      fi ;;
    key\ *)  [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool key "${action#key }" ;;
    hold\ *) [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool keydown "${action#hold }"; timeout 0.3 tail -f /dev/null; xdotool keyup "${action#hold }" ;;
  esac
done
wait $game; echo "exit=$?" >> run.log
