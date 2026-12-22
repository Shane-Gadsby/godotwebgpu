#!/usr/bin/env bash
# rounds.sh <tag> <rounds> <export>... : interleaved rounds of webrun.mjs, one real-GPU Chrome per run under its own Xvfb.
# Run from the work folder BENCH_BASE (default: here) that holds exports/<name>/web/index.html and node_modules/playwright-core.
# Results: res/<tag>-<round>-<export>.json. EARLY=1 stops each run 150 frames after _ready (about 12 s instead of the whole bench).
B=${BENCH_BASE:-$PWD}
S=$(cd "$(dirname "$0")" && pwd)
tag=$1
n=$2
shift 2
cd "$B" && mkdir -p res
for r in $(seq 1 "$n"); do
	for b in "$@"; do
		timeout 250 xvfb-run -a -s "-screen 0 1280x800x24" node "$S/webrun.mjs" "$B/exports/$b" "res/$tag-$r-$b.json" >"res/$tag-$r-$b.log" 2>&1 || echo "FAIL $b $r"
	done
done
