#!/bin/bash
# usage: run.sh <godot editor binary> [outdir] [cases]
# Native Vulkan Forward+ only. Runs the phase 2 cases (webgpu_notes/TASKS.md section 2.77) in a windowed run under Xvfb,
# saves a PNG per case to <outdir> (default /tmp/atmo2_shots) and exits 1 when a CHECK fails or the run does not finish.
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
OUT=${2:-/tmp/atmo2_shots}
CASES=${3:-}
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
LOG=$(mktemp)
mkdir -p "$OUT"
ARGS="--out=$OUT $EXTRA_ARGS"
[ -n "$CASES" ] && ARGS="$ARGS --cases=$CASES"
timeout 400 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE" --rendering-driver vulkan --rendering-method forward_plus -- $ARGS > "$LOG" 2>&1
grep -E "^(CASE|CHECK|sunset|ATMO2_DONE)|SCRIPT ERROR|ERROR:" "$LOG" | head -80
grep -q ATMO2_DONE "$LOG" || { echo "FAIL: the run did not finish"; exit 1; }
if grep -q "^CHECK fail" "$LOG" || ! grep -q "ATMO2_DONE failures=0" "$LOG"; then echo "FAIL"; exit 1; fi
echo PASS
