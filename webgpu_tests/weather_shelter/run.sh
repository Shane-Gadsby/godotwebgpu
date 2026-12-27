#!/bin/bash
# usage: run.sh <godot editor binary> [outdir] [only]
# Native Vulkan Forward+ only, on a real GPU, windowed under Xvfb (~1 min). Rain kept out of rooms (WeatherExclusion3D), a
# grey sky with full cloud and no sun (Environment.atmosphere_overcast) and materials that never get wet
# (BaseMaterial3D.disable_wetness), each as numbers read off the frame. Saves PNGs to <outdir> (default /tmp/weather_shelter)
# and exits 1 when a CHECK fails or the run does not finish. [only] is rooms, sky or material.
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
OUT=${2:-/tmp/weather_shelter}
ONLY=${3:-}
HERE="$(cd "$(dirname "$0")" && pwd)"
LOG=$(mktemp)
mkdir -p "$OUT"
timeout 500 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE" --rendering-driver vulkan --rendering-method forward_plus --fixed-fps 60 -- --out="$OUT" --only="$ONLY" > "$LOG" 2>&1
grep -E "^(CHECK|INFO|SHELTER_DONE)|SCRIPT ERROR|SHADER ERROR|ERROR:" "$LOG" | head -80
grep -q SHELTER_DONE "$LOG" || { echo "FAIL: the run did not finish"; tail -20 "$LOG"; exit 1; }
if grep -q "^CHECK fail" "$LOG" || grep -q "SHADER ERROR" "$LOG" || ! grep -q "SHELTER_DONE failures=0" "$LOG"; then echo "FAIL"; exit 1; fi
echo PASS
