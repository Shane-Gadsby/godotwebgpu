#!/usr/bin/env bash
# A bench job for the build queue (`pb proc media-bench`): the benchmark's screens in two editor builds, HtmlView side only, timed on the
# media server against each other (task 627). Makes the job file and its two input folders, each with the editor binary and the project
# already imported. Submit the job file with `bq submit <out>/job.json --project godotwebgpu --task <id>` and wait with `bq wait <id>`.
#   bq_job.sh <editor binary before> <editor binary after> <out folder> [screens, comma separated] [task]
# The screens default to the two for what the older seven cannot see: dialogue (a typewriter, counters, a prompt, a blend) and deep_nesting.
# The number that decides is the geometric mean of the HtmlView update time (ms before the draw) of the screens named.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BEFORE="$(readlink -f "$1")"
AFTER="$(readlink -f "$2")"
OUT="$(mkdir -p "$3" && readlink -f "$3")"
SCREENS="${4:-dialogue,deep_nesting}"
TASK="${5:-627}"
for v in before after; do
	bin="$BEFORE"
	[ "$v" = after ] && bin="$AFTER"
	rm -rf "${OUT:?}/$v"
	mkdir -p "$OUT/$v/tests/data"
	cp "$bin" "$OUT/$v/godot"
	touch "$OUT/$v/tests/data/placeholder.txt" # (the runner wants a tests/data folder beside the binary)
	cp -r "$HERE/project" "$OUT/$v/project"
	(cd "$OUT/$v" && XDG_CONFIG_HOME="$OUT/$v/xdg" XDG_DATA_HOME="$OUT/$v/xdg" XDG_CACHE_HOME="$OUT/$v/xdg" ./godot --headless --path project --import >/dev/null 2>&1 || true)
done
python3 - "$OUT" "$SCREENS" "$TASK" <<'PY'
import json, sys
out, screens, task = sys.argv[1:4]
paths = [f"screens.{s}.html.frame.update_ms.median" for s in screens.split(",")]
job = {
    "title": f"HtmlView bench screens {screens}: before against after",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/before", "to": "before"}, {"from": f"{out}/after", "to": "after"}],
    "variants": {"before": {"cwd": "before"}, "after": {"cwd": "after"}},
    "cmd": f"./godot --path project --rendering-method forward_plus --rendering-driver vulkan -- --impls=html --only={screens} --rounds=1 --frames=300 --warmup=60 --clicks=0",
    "display": "1280x720",
    "gpu": True,
    "metrics": {"update_ms": {"prefix": "BENCH_RESULT", "json": paths, "unit": " ms"}},
    "primary": "update_ms",
    "threshold": 2,
    "maxMinutes": 25,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
