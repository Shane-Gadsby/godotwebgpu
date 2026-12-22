#!/usr/bin/env bash
# The GTX 1080 run of the GI probe (board task 544), as the body of a build queue job (bq): the job copies the inputs listed in
# bench_media_job.json, the queue gives it a display and the card, and BQ_OUT gets the result. Native Vulkan Forward+ only
# (the media server has no Chrome in the queue's job folder). Needs: editor (the binary), project/ and summarize.py beside this script.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${BQ_OUT:-$(mktemp -d)}"
mkdir -p "$OUT/config" "$OUT/data" "$OUT/cache"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
rm -rf "$OUT/project" && cp -r "$HERE/project" "$OUT/project"
"$HERE/editor" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
timeout 900 "$HERE/editor" --path "$OUT/project" --rendering-driver vulkan --resolution 640x360 --audio-driver Dummy -- --out "$OUT/out" "$@" >"$OUT/run.log" 2>&1
grep -E "GIPROBE_(INFO|FAIL)" "$OUT/run.log" | head
python3 -I "$HERE/summarize.py" "$OUT/out/result.json"
rm -rf "$OUT/config" "$OUT/data" "$OUT/cache" "$OUT/project"
