#!/bin/bash
# usage: run_native.sh <godot editor binary> <outdir> [extra project args, e.g. --shots=sunset --quality=3 --video=240]
# The native Vulkan half of the volumetric clouds parity check (webgpu_notes/TASKS.md 2.80, "On the web"): windowed
# Forward+ under Xvfb, one PNG per shot in project/main.gd (or video_NNNN.png with --video=N, one per engine frame).
# Hold the GPU lock. Fails on a SHADER ERROR or a black capture.
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
OUT=$2
EXTRA="${@:3}"
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
LOG=$(mktemp)
mkdir -p "$OUT"
timeout 900 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE/project" --rendering-driver vulkan --rendering-method forward_plus -- --out=$OUT $EXTRA > "$LOG" 2>&1
grep -E "^(SHOT|CLOUDS_DONE)|SHADER ERROR|SCRIPT ERROR|ERROR:" "$LOG" | head -40
grep -q CLOUDS_DONE "$LOG" || { echo "FAIL: the run did not finish"; exit 1; }
grep -q "SHADER ERROR" "$LOG" && { echo "FAIL: shader error"; exit 1; }
for f in "$OUT"/*.png; do
	m=$(convert "$f" -colorspace gray -format '%[fx:maxima]' info:)
	[ "$m" = "0" ] && { echo "FAIL: $f is black"; exit 1; }
done
echo PASS
