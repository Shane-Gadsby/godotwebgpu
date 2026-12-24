#!/usr/bin/env bash
# Task 630: the probe's timings on the media server (pb proc media-bench). Makes the input folder (the editor binary, the kit's demo
# project already imported, the probe) and a `run` job that runs the modes in a window on the media server's own display.
#   bq_job.sh <editor binary> <out folder> [modes, comma separated, default a,b,d,e,kit] [task]
# Submit: bq submit <out>/job.json --project godotwebgpu --task <id> ; bq wait <id>. The results come back as files in the job's output
# (probe_<mode>.out, `P630 {json}` lines; python3 ../show.py style readers are in the task's note).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
BIN="$(readlink -f "$1")"
OUT="$(mkdir -p "$2" && readlink -f "$2")"
MODES="${3:-a,b,d,e,kit}"
TASK="${4:-630}"
IN="$OUT/p630"
rm -rf "${IN:?}"
mkdir -p "$IN/tests/data"
touch "$IN/tests/data/placeholder.txt"
cp "$BIN" "$IN/godot"
cp -r "$ROOT/modules/html_ui/kits/game_ui" "$IN/project"
rm -rf "$IN/project/tests/golden"
cp "$HERE/probe630.gd" "$IN/project/probe630.gd"
(cd "$IN" && XDG_CONFIG_HOME="$IN/xdg" XDG_DATA_HOME="$IN/xdg" XDG_CACHE_HOME="$IN/xdg" ./godot --headless --path project --import >/dev/null 2>&1 || true)
python3 - "$OUT" "$MODES" "$TASK" <<'PY'
import json, sys
out, modes, task = sys.argv[1:4]
cmds = " ; ".join(f"./godot --path project --rendering-driver vulkan -s res://probe630.gd -- --mode={m} 2>&1 | grep -E '^P630|ERROR|SCRIPT' > \"$BQ_OUT/probe_{m}.out\"" for m in modes.split(","))
job = {
    "title": f"html_ui probe 630 ({modes}) on the media server",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/p630", "to": "p630"}],
    "cmd": f"cd p630 ; export XDG_CONFIG_HOME=$PWD/xdg XDG_DATA_HOME=$PWD/xdg XDG_CACHE_HOME=$PWD/xdg PULSE_SINK=claude_silent ; {cmds}",
    "display": "1280x720",
    "gpu": True,
    "machine": "media",
    "timeoutSec": "40m",
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
