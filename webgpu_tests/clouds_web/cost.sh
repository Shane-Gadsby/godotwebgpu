#!/usr/bin/env bash
# GPU cost of the volumetric clouds on the web, per quality, at 1080p: the frame with the clouds off (the atmosphere still on)
# and each quality 1 (Low) to 4 (Ultra), the camera and the sun moving every frame (the clouds' worst case), with every
# pass timed on the GPU (perf_guard/gpu_time.mjs --passes). Prints the rows that belong to the clouds and the whole GPU time.
#   VIEWPORT=1920x1080 ./export.sh <dir> release clouds_web/project     first, then:
#   ./cost.sh <export dir> [rounds]
# Hold the GPU lock. The 10th-percentile reading is what a busy shared card makes trustworthy (TASKS.md 3, trap 2.78-a),
# so the script runs each arm ROUNDS times and prints every round.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DIR="$1"
ROUNDS="${2:-3}"
for arm in off 1 2 3 4; do
	for r in $(seq 1 "$ROUNDS"); do
		out=$(xvfb-run -a -s "-screen 0 1920x1080x24" node "$ROOT/webgpu_tests/perf_guard/gpu_time.mjs" --dir "$DIR" --query "bench=$arm&move=1" --uncapped --passes --top 40 --size 1920x1080 --rounds 3 2>&1)
		clouds=$(echo "$out" | awk '/CloudsShaderRD|CloudsComposeShaderRD/ {s += $1} END {printf "%.3f", s}')
		busy=$(echo "$out" | sed -n 's/^GPU busy \([0-9.]*\) ms.*/\1/p')
		fmt=$(echo "$out" | grep -o "unnamed#[0-9]* [0-9]*x[0-9]*x1 mip1 fmt40" | head -1)
		echo "arm=$arm round=$r clouds_passes_ms=$clouds gpu_busy_ms=$busy  ($fmt)"
	done
done
