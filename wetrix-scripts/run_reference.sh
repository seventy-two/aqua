#!/usr/bin/env bash
# Run the game in the reference PCSX2 (local/pcsx2-ref, with trace hooks) on a private Xvfb display,
# 4 low-priority cores, no audio, and follow a timed script of key presses and screenshots.
#   wetrix-scripts/run_reference.sh <out dir> <seconds> [step...]
# A step is <seconds> or <seconds>:shot (screenshot -> ref-<seconds>.png), <seconds>:key <name> or
# <seconds>:hold <name> (xdotool names; held 0.3 s),
# <seconds>:rec <s> (video -> rec-<seconds>.mp4). The pad keys match run_product.sh: arrows,
# space = Cross, c = Circle, z = Square, x = Triangle, Return = Start, Tab = Select (bound in
# [Pad1] of build/bin/inis/PCSX2.ini).
# Trace: WETRIX_REF_TRACE=1 (and WETRIX_REF_TRACE_MAX) in the environment; output in <out>/ref.log.
set -uo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
out="$1"; secs="$2"; shift 2
bin="$repo/local/pcsx2-ref/build/bin/pcsx2-qt"
image="$repo/local/ntsc/img/Aqua Aqua (USA).bin"
mkdir -p "$out"; cd "$out"; rm -f ref-*.png
disp=:94
Xvfb $disp -screen 0 1280x960x24 >/dev/null 2>&1 & xvfb=$!
trap 'kill $xvfb 2>/dev/null' EXIT
export DISPLAY=$disp LP_NUM_THREADS=4 QT_QPA_PLATFORM=xcb PULSE_SERVER=unix:/nonexistent
nice -n 19 taskset -c 0-3 timeout "$secs" "$bin" -nogui -batch -fastboot -- "$image" > ref.log 2>&1 &
game=$!
start=$(date +%s.%N)
for step in "$@"; do
  at=${step%%:*}; action=shot; [[ $step == *:* ]] && action=${step#*:}
  wait_s=$(echo "$at - ($(date +%s.%N) - $start)" | bc)
  if (( $(echo "$wait_s > 0" | bc) )); then timeout "$wait_s" tail -f /dev/null; fi
  win=$(xdotool search --onlyvisible --name 'Aqua|PCSX2' 2>/dev/null | tail -1)
  case "$action" in
    shot) ffmpeg -loglevel error -y -f x11grab -video_size 1280x960 -i $disp -frames:v 1 "ref-$at.png" ;;
    rec\ *) nice -n 19 taskset -c 0-3 ffmpeg -loglevel error -y -f x11grab -framerate 30 -video_size 1280x960 -i $disp -t "${action#rec }" -c:v libx264 -preset ultrafast -crf 18 "rec-$at.mp4" & ;;
    key\ *)  [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool key "${action#key }" ;;
    hold\ *) [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool keydown "${action#hold }"; timeout "${WETRIX_HOLD_S:-0.3}" tail -f /dev/null; xdotool keyup "${action#hold }" ;;
    holdfor\ *) set -- ${action#holdfor }; [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null
                xdotool keydown "$2"; (timeout "$1" tail -f /dev/null; xdotool keyup "$2") & ;;
  esac
done
wait $game
