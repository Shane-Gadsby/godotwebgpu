#!/usr/bin/env bash
# The cost of the 2D GI passes (board task 545), as the body of a build queue job (bq, bench_job.json): the job copies the inputs, the
# queue gives it a display and the card, and the variant's name arrives in BQ_VARIANT (off, full, half, quarter, half_high, half_nocons: the passes without any item taking the light).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${BQ_OUT:-$(mktemp -d)}"
mkdir -p "$OUT/config" "$OUT/data" "$OUT/cache"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
rm -rf "$OUT/project" && cp -r "$HERE/project" "$OUT/project"
"$HERE/editor" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
variant="${BQ_VARIANT:-half}"
quality=medium
consume=1
[[ "$variant" == *_nocons ]] && consume=0 && variant="${variant%_nocons}"
[[ "$variant" == *_high ]] && quality=high && variant="${variant%_high}"
timeout 300 "$HERE/editor" --path "$OUT/project" --rendering-driver vulkan --resolution 1280x720 --audio-driver Dummy -- --gi "$variant" --quality "$quality" --consume "$consume" 2>&1 | grep "^BENCH"
rm -rf "$OUT/config" "$OUT/data" "$OUT/cache" "$OUT/project"
