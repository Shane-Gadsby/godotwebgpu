#!/usr/bin/env bash
# Task 630: an A/B of the layout cases a change to counters moves, on the media server (pb proc media-bench).
#   bq_ab.sh <editor binary before> <editor binary after> <out folder> [task]
# The probe's `ebench` mode times, on 1,000-row pages, a row that changes size and a row that comes at the end, with a counter on the row
# itself, in the items of an <ol> on a page with counters, and (the control, no counters) in plain rows. The number that decides is the
# geometric mean of the four counted cases. Submit: bq submit <out>/job.json --project godotwebgpu --task <id>; bq wait <id>.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
BEFORE="$(readlink -f "$1")"
AFTER="$(readlink -f "$2")"
OUT="$(mkdir -p "$3" && readlink -f "$3")"
TASK="${4:-630}"
for v in before after; do
	bin="$BEFORE"
	[ "$v" = after ] && bin="$AFTER"
	rm -rf "${OUT:?}/$v"
	mkdir -p "$OUT/$v/tests/data"
	touch "$OUT/$v/tests/data/placeholder.txt"
	cp "$bin" "$OUT/$v/godot"
	cp -r "$ROOT/modules/html_ui/kits/game_ui" "$OUT/$v/project"
	rm -rf "$OUT/$v/project/tests/golden"
	cp "$HERE/probe630.gd" "$OUT/$v/project/probe630.gd"
	(cd "$OUT/$v" && XDG_CONFIG_HOME="$OUT/$v/xdg" XDG_DATA_HOME="$OUT/$v/xdg" XDG_CACHE_HOME="$OUT/$v/xdg" ./godot --headless --path project --import >/dev/null 2>&1 || true)
done
python3 - "$OUT" "$TASK" <<'PY'
import json, sys
out, task = sys.argv[1:3]
paths = [f"e630.{k}" for k in ("counter_height_us", "counter_append_us", "ordered_list_height_us", "ordered_list_append_us")]
job = {
    "title": "html_ui counters: a row that changes size or comes at the end, before against after (task 630)",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/before", "to": "before"}, {"from": f"{out}/after", "to": "after"}],
    "variants": {"before": {"cwd": "before"}, "after": {"cwd": "after"}},
    "cmd": "export XDG_CONFIG_HOME=$PWD/xdg XDG_DATA_HOME=$PWD/xdg XDG_CACHE_HOME=$PWD/xdg; ./godot --headless --path project -s res://probe630.gd -- --mode=ebench --steps=31",
    "metrics": {"counted_us": {"prefix": "BENCH_RESULT", "json": paths, "unit": " us"}},
    "primary": "counted_us",
    "threshold": 2,
    "maxMinutes": 20,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
