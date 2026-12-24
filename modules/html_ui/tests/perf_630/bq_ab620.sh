#!/usr/bin/env bash
# Task 620: an A/B of the paint rows, on the media server (pb proc media-bench), for a change that must not move them: the incremental paint
# bail-out reasons (counters, and try_incremental_build() in named steps) and _build_specs_chunks() in named steps.
#   bq_ab620.sh <editor binary before> <editor binary after> <out folder> [task]
# The probe's `ebench620` mode times the display list and paint stages of a hover on a 1,200 cell page, a scroll step and a one row change of a
# 800 row list, and every row repainted. The number that decides is the geometric mean of the four.
# Submit: bq submit <out>/job.json --machine media --project godotwebgpu --task <id>; bq wait <id>.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
BEFORE="$(readlink -f "$1")"
AFTER="$(readlink -f "$2")"
OUT="$(mkdir -p "$3" && readlink -f "$3")"
TASK="${4:-620}"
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
rows = [f"e620.{n}_us" for n in ("hover", "scroll", "one_row", "all_rows")]
job = {
    "title": "html_ui paint rows: hover, scroll, one row, every row, before against after (task 620)",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/before", "to": "before"}, {"from": f"{out}/after", "to": "after"}],
    "variants": {"before": {"cwd": "before"}, "after": {"cwd": "after"}},
    "cmd": "export XDG_CONFIG_HOME=$PWD/xdg XDG_DATA_HOME=$PWD/xdg XDG_CACHE_HOME=$PWD/xdg; ./godot --headless --path project -s res://probe630.gd -- --mode=ebench620 --steps=41",
    "metrics": {"paint_rows_us": {"prefix": "BENCH_RESULT", "json": rows, "unit": " us"}},
    "primary": "paint_rows_us",
    "threshold": 2,
    "maxMinutes": 20,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
