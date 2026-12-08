#!/bin/bash
# usage: bench.sh <godot editor binary>
# The atmosphere's frame time, off against on and each phase 2 feature on top: 1920 x 1080 shown in a quarter size window on
# Xvfb (webgpu_notes/TASKS.md trap 126), the mean of viewport_get_measured_render_time_gpu over every frame, six rounds with the
# arms interleaved. The GPU clock is sampled while it runs: the locked clock is the one thing this cannot do without root, so
# the sample says whether it ran at its boost clock.
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1
HERE="$(cd "$(dirname "$0")" && pwd)"
export PULSE_SINK=claude_silent
LOG=$(mktemp)
CLK=$(mktemp)
( while true; do nvidia-smi --query-gpu=clocks.sm,utilization.gpu --format=csv,noheader,nounits >> "$CLK" 2>/dev/null; sleep 1; done ) &
SAMPLER=$!
timeout 1200 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$HERE" --rendering-driver vulkan --rendering-method forward_plus -- --bench > "$LOG" 2>&1
kill $SAMPLER 2>/dev/null
grep -E "^BENCH|^PASSES|SCRIPT ERROR|ERROR:" "$LOG"
awk -F', ' '$2 > 50 { n++; s += $1; if (min == "" || $1 < min) min = $1 } END { if (n) printf "GPU clock while busy: mean %.0f MHz, min %d MHz over %d samples\n", s / n, min, n }' "$CLK"
