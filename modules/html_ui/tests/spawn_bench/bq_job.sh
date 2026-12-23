#!/usr/bin/env bash
# A bench job for the build queue (`pb proc media-bench`): the spawn bench (README.md) in one editor build, one variant for each MODE, timed on
# the media server against the first (task 625). Makes the job file and its input folder; submit with
# `bq submit <out>/job.json --project godotwebgpu --task <id>` and wait with `bq wait <id>` in the background.
#   bq_job.sh <editor binary> <out folder> [task] [modes, comma separated, the baseline first]
# The number that decides is the mean main-thread CPU of a frame (microseconds) with one view spawned in every frame.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="$(readlink -f "$1")"
OUT="$(mkdir -p "$2" && readlink -f "$2")"
TASK="${3:-625}"
MODES="${4:-html,html_reuse,html_keep}"
rm -rf "${OUT:?}/bench"
mkdir -p "$OUT/bench/tests/data"
cp "$BIN" "$OUT/bench/godot"
touch "$OUT/bench/tests/data/placeholder.txt" # (the runner wants a tests/data folder beside the binary)
cp -r "$HERE" "$OUT/bench/project"
rm -f "$OUT/bench/project/bq_job.sh" "$OUT/bench/project/README.md"
python3 - "$OUT" "$MODES" "$TASK" <<'PY'
import json, sys
out, modes, task = sys.argv[1:4]
variants = {m: {"cwd": "bench", "env": {"MODE": m}} for m in modes.split(",")}
job = {
    "title": f"HtmlView spawn bench, one new view a frame: {' against '.join(modes.split(','))}",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/bench", "to": "bench"}],
    "variants": variants,
    "cmd": "./godot --path project --audio-driver Dummy",
    "display": "1280x720",
    "gpu": True,
    "metrics": {
        "frame_us": {"prefix": "BENCH", "json": "frame.mean", "unit": " us"},
        "frame_p99_us": {"prefix": "BENCH", "json": "frame.p99", "unit": " us"},
        "spawn_us": {"prefix": "BENCH", "json": "spawn.p50", "unit": " us"},
    },
    "primary": "frame_us",
    "threshold": 2,
    "maxMinutes": 20,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
