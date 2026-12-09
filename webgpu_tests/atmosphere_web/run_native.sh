#!/bin/bash
# usage: run_native.sh <godot editor binary> <outdir> [sweep frames] [extra project args, e.g. --only-geo --sweep-geo]
# The native Vulkan half of the atmosphere sky parity check (webgpu_notes/TASKS.md 2.77 phase A): windowed Forward+ under
# Xvfb, one PNG per shot in project/main.gd (and sweep_NNNN.png for a sweep). Hold the GPU lock. Fails on a SHADER ERROR
# or a black capture.
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
OUT=$2
SWEEP=${3:-0}
EXTRA="${@:4}"
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
LOG=$(mktemp)
mkdir -p "$OUT"
ARGS="--out=$OUT $EXTRA"
[ "$SWEEP" != "0" ] && ARGS="$ARGS --sweep=$SWEEP"
timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE/project" --rendering-driver vulkan --rendering-method forward_plus -- $ARGS > "$LOG" 2>&1
grep -E "^(SHOT|ATMOWEB_DONE)|SHADER ERROR|SCRIPT ERROR|ERROR:" "$LOG" | head -40
grep -q ATMOWEB_DONE "$LOG" || { echo "FAIL: the run did not finish"; exit 1; }
grep -q "SHADER ERROR" "$LOG" && { echo "FAIL: shader error"; exit 1; }
for f in "$OUT"/*.png; do
	m=$(convert "$f" -colorspace gray -format '%[fx:maxima]' info:)
	[ "$m" = "0" ] && { echo "FAIL: $f is black"; exit 1; }
done
echo PASS
