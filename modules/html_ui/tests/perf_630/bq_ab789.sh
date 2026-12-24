#!/usr/bin/env bash
# Task 789: an A/B of the layout cases a change to how counters renumber moves, on the media server (pb proc media-bench).
#   bq_ab789.sh <editor binary before> <editor binary after> <out folder> [task]
# The probe's `ebench789` mode times, on 1,000-row pages, a row put in near the end, in the middle and near the top of a counted list, one hidden near
# the end, two in a frame and one appended, in the items of an <ol> with and without counters of the page's own, in a ten-item <ol> on a page of 1,000
# plain rows, and (the control, no counters) in plain rows. The number that decides is the geometric mean of the counted cases.
# Submit: bq submit <out>/job.json --machine media --project godotwebgpu --task <id>; bq wait <id>.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
BEFORE="$(readlink -f "$1")"
AFTER="$(readlink -f "$2")"
OUT="$(mkdir -p "$3" && readlink -f "$3")"
TASK="${4:-789}"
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
names = ["insert_end", "insert_middle", "insert_top", "hide_end", "two_rows", "append"]
counted = [f"e789.counter_{n}_us" for n in names] + [f"e789.bare_ol_{n}_us" for n in names] + [f"e789.small_ol_on_big_page_{n}_us" for n in names if n not in ("insert_middle", "two_rows")]
control = [f"e789.none_{n}_us" for n in names]
job = {
    "title": "html_ui counters: a row put in, hidden or taken out of a counted list or a bare <ol>, before against after (task 789)",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/before", "to": "before"}, {"from": f"{out}/after", "to": "after"}],
    "variants": {"before": {"cwd": "before"}, "after": {"cwd": "after"}},
    "cmd": "export XDG_CONFIG_HOME=$PWD/xdg XDG_DATA_HOME=$PWD/xdg XDG_CACHE_HOME=$PWD/xdg; ./godot --headless --path project -s res://probe630.gd -- --mode=ebench789 --steps=21",
    "metrics": {"counted_us": {"prefix": "BENCH_RESULT", "json": counted, "unit": " us"}, "control_us": {"prefix": "BENCH_RESULT", "json": control, "unit": " us"}},
    "primary": "counted_us",
    "threshold": 2,
    "maxMinutes": 20,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
