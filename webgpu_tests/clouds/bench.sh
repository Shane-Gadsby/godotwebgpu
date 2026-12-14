#!/bin/bash
# usage: bench.sh <rounds> <godot editor binary> [more binaries to compare, e.g. the build before a change]
# The clouds' GPU frame time (webgpu_notes/TASKS.md section 2.80): 1920 x 1080 drawn in a 480 x 270 window on Xvfb (trap 126),
# the mean of viewport_get_measured_render_time_gpu over 150 frames per arm (no clouds, then a cumulus and an overcast sky at
# every quality level). One process per binary per round, the binaries interleaved round after round because the GPU is
# shared and its clock moves (trap 128); the table gives the median and the spread (min..max) over the rounds that ran at
# the boost clock (within 1.6 times the fastest "none" arm of any binary). Keep this run's sound off the speakers.
# BENCH_ARGS="--bench-quality=4" narrows the arms to one quality; an argument may start with VAR=value words (env).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROUNDS=$1
shift
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
OUT=$(mktemp -d)
CLK="$OUT/clock"
( while true; do nvidia-smi --query-gpu=clocks.sm,utilization.gpu --format=csv,noheader,nounits >> "$CLK" 2>/dev/null; sleep 1; done ) &
SAMPLER=$!
for r in $(seq 1 "$ROUNDS"); do
	n=0
	for B in "$@"; do
		timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" env $B --path "$HERE" --rendering-driver vulkan --rendering-method forward_plus -- --bench $BENCH_ARGS > "$OUT/r${r}_b${n}.log" 2>&1
		n=$((n + 1))
	done
done
kill $SAMPLER 2>/dev/null
python3 "$HERE/bench_table.py" "$OUT" "$ROUNDS" "$#"
awk -F', ' '$2 > 50 { n++; s += $1; if (min == "" || $1 < min) min = $1 } END { if (n) printf "GPU clock while busy: mean %.0f MHz, min %d MHz over %d samples\n", s / n, min, n }' "$CLK"
echo "logs: $OUT"
