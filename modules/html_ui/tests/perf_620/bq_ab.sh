#!/usr/bin/env bash
# Task 620: an A/B of the layout rows that a restructuring of layout/inline_layout.cpp and layout/layout_engine.cpp must not slow down, on the media
# server (pb proc media-bench). The probe (probe620.gd) lays out two text pages at other widths and edits one text on each.
#   bq_ab.sh <editor binary before> <editor binary after> <out folder> [task]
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
	cp "$HERE/probe620.gd" "$OUT/$v/project/probe620.gd"
	(cd "$OUT/$v" && XDG_CONFIG_HOME="$OUT/$v/xdg" XDG_DATA_HOME="$OUT/$v/xdg" XDG_CACHE_HOME="$OUT/$v/xdg" ./godot --headless --path project --import >/dev/null 2>&1 || true)
done
python3 - "$OUT" "$TASK" <<'PY'
import json, sys
out, task = sys.argv[1:3]
width = [f"l620.{p}_{k}_us" for p in ("text", "rich") for k in ("width", "narrow")]
edit = [f"l620.{p}_edit_us" for p in ("text", "rich")]
job = {
    "title": "html_ui layout: text pages at other widths and one edit, before against after (task 620)",
    "project": "godotwebgpu",
    "task": task,
    "inputs": [{"from": f"{out}/before", "to": "before"}, {"from": f"{out}/after", "to": "after"}],
    "variants": {"before": {"cwd": "before"}, "after": {"cwd": "after"}},
    "cmd": "export XDG_CONFIG_HOME=$PWD/xdg XDG_DATA_HOME=$PWD/xdg XDG_CACHE_HOME=$PWD/xdg; ./godot --headless --path project -s res://probe620.gd -- --steps=41",
    "metrics": {
        "layout_us": {"prefix": "BENCH_RESULT", "json": width + edit, "unit": " us"},
        "width_us": {"prefix": "BENCH_RESULT", "json": width, "unit": " us"},
        "edit_us": {"prefix": "BENCH_RESULT", "json": edit, "unit": " us"},
    },
    "primary": "layout_us",
    "threshold": 2,
    "maxMinutes": 20,
}
json.dump(job, open(f"{out}/job.json", "w"), indent=1)
print(f"{out}/job.json")
PY
