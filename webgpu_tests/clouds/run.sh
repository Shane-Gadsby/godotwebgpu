#!/bin/bash
# usage: run.sh <godot editor binary> [outdir]
# Native Vulkan Forward+ only. The volumetric clouds' checks (webgpu_notes/TASKS.md section 2.80) in a windowed run under
# Xvfb: an overcast and a cumulus sky draw at every quality level and the levels agree. Saves a PNG per case to <outdir>
# (default /tmp/clouds_shots) and exits 1 when a CHECK fails or the run does not finish.
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
OUT=${2:-/tmp/clouds_shots}
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
LOG=$(mktemp)
mkdir -p "$OUT"
timeout 400 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE" --rendering-driver vulkan --rendering-method forward_plus -- --out="$OUT" > "$LOG" 2>&1
grep -E "^(CHECK|CLOUDS_DONE)|SCRIPT ERROR|SHADER ERROR|ERROR:" "$LOG" | head -60
grep -q CLOUDS_DONE "$LOG" || { echo "FAIL: the run did not finish"; exit 1; }
if grep -q "^CHECK fail" "$LOG" || grep -q "SHADER ERROR" "$LOG" || ! grep -q "CLOUDS_DONE failures=0" "$LOG"; then echo "FAIL"; exit 1; fi
echo PASS
