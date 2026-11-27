#!/usr/bin/env bash
# Run the Wetrix product binary on a private Xvfb display (never the desktop), muted, on 4
# low-priority cores, with the environment the Fukami launcher sets (src/app/fukami_settings.cpp),
# and follow a timed script of key presses and screenshots.
#
#   wetrix-scripts/run_product.sh <Fukami binary> <disc dir> <out dir> [step...]
#
# A step is <seconds>:<action>, run in order at that many seconds after launch:
#   shot          screenshot of the game window -> shot-<seconds>.png
#   key <name>    tap a key (xdotool names)
#   rec <s>       record <s> seconds of the window at 30 fps -> rec-<seconds>.mp4 (in the background)
#   holdfor <s> <name>  hold a key for <s> seconds, in the background (later steps keep running)
#   hold <name>   hold a key for 0.3 s (WETRIX_HOLD_S); at full speed 0.3 s auto-repeats in
#                 menus: use WETRIX_HOLD_S=0.1. `key` taps are too short for the game to see.
# Keyboard pad (src/host/rrv_sdl_presentation.cpp): arrows/WASD, space = Cross, c = Circle,
# z = Square, x = Triangle, Return = Start, Tab = Select.
# Extra RRV_* settings can be passed in the environment (they override the defaults below).
set -uo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
runner=$(realpath "$1"); disc=$(realpath "$2"); out="$3"; shift 3
steps=("$@")
[ ${#steps[@]} -eq 0 ] && steps=("10:shot" "30:shot" "55:shot")
mkdir -p "$out/mc"; out=$(realpath "$out"); cd "$out"; rm -f shot-*.png
disp=:92
screen=${WETRIX_XVFB_SIZE:-1280x960} # e.g. 3840x2160 for a 4K window (RRV_WINDOW_SIZE=3840x2160)
Xvfb $disp -screen 0 ${screen}x24 >/dev/null 2>&1 & xvfb=$!
trap 'kill $xvfb 2>/dev/null' EXIT
export DISPLAY=$disp LP_NUM_THREADS=4 SDL_AUDIODRIVER=dummy PULSE_SERVER=unix:/nonexistent \
  LD_LIBRARY_PATH="${RRV_DEPS:-/opt/rrv-deps}/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export RRV_GATE3_BOUND_WORKLOAD="${RRV_GATE3_BOUND_WORKLOAD:-$repo/config/product/bound-workload.txt}" \
  RRV_GATE3_MC_ROOT="${RRV_GATE3_MC_ROOT:-$out/mc}" RRV_GATE3_MC_PERSISTENT=1 RRV_GATE3_LIVE_PAD=1 \
  RRV_GATE3_REALTIME="${RRV_GATE3_REALTIME:-1}" \
  RRV_GS_EXECUTION="${RRV_GS_EXECUTION:-worker-sync}" RRV_VU1GS_EXECUTION="${RRV_VU1GS_EXECUTION:-owner-async}" \
  RRV_GS_RENDER_MODE="${RRV_GS_RENDER_MODE:-full}" RRV_PCSX2_GS_FULL_SCALE="${RRV_PCSX2_GS_FULL_SCALE:-1}" \
  RRV_PCSX2_GS_BACKEND="${RRV_PCSX2_GS_BACKEND:-vulkan}" RRV_WINDOW_SIZE="${RRV_WINDOW_SIZE:-640x480}" \
  RRV_RR5_NATIVE_HOT="${RRV_RR5_NATIVE_HOT:-1}" WETRIX_FAST_LOADS="${WETRIX_FAST_LOADS:-1}" RRV_GIF_PATH_LATENCY="${RRV_GIF_PATH_LATENCY:-0}" RRV_FUKAMI_CHILD=1 RRV_BOOT_ARGV0='cdrom0:\SLUS_201.62;1'
last=${steps[-1]%%:*}
nice -n 19 taskset -c 0-3 timeout $((last + 5)) "$runner" "$disc/SLUS_201.62" > run.log 2>&1 &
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
        ffmpeg -loglevel error -y -f x11grab -video_size "$screen" -i $disp -frames:v 1 "shot-$at.png"
      fi ;;
    rec\ *)
      geo=(-video_size "$screen" -i $disp)
      if [ -n "$win" ]; then eval "$(xdotool getwindowgeometry --shell "$win")"; geo=(-video_size "${WIDTH}x${HEIGHT}" -i "$disp+$X,$Y"); fi
      nice -n 19 taskset -c 0-3 ffmpeg -loglevel error -y -f x11grab -framerate 30 "${geo[@]}" -t "${action#rec }" -c:v libx264 -preset ultrafast -crf 18 "rec-$at.mp4" & ;;
    key\ *)  [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool key "${action#key }" ;;
    hold\ *) [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null; xdotool keydown "${action#hold }"; timeout "${WETRIX_HOLD_S:-0.3}" tail -f /dev/null; xdotool keyup "${action#hold }" ;;
    holdfor\ *) set -- ${action#holdfor }; [ -n "$win" ] && xdotool windowfocus "$win" 2>/dev/null
                xdotool keydown "$2"; (timeout "$1" tail -f /dev/null; xdotool keyup "$2") & ;;
  esac
done
wait $game; echo "exit=$?" >> run.log
