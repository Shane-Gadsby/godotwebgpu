#!/usr/bin/env python3
"""Prints native.json and web.json (written by run.sh) as one table, milliseconds, median of each run."""

import json
import os
import sys

out = sys.argv[1]
runs = {}
for name in ("native", "web"):
    path = os.path.join(out, name + ".json")
    if os.path.exists(path):
        runs[name] = json.load(open(path))

stages = ["total_ms", "sheets_ms", "style_ms", "layout_ms", "display_list_ms", "paint_ms", "other_ms"]
print(f"{'page / operation':<34} {'run':<7}" + "".join(f"{s[:-3]:>13}" for s in stages))
for page in ("game", "list2000"):
    for name, r in runs.items():
        if page not in r:
            continue
        print(f"-- {page}: {r[page]['elements']} elements ({name}: {r.get('engine', '')})")
        for op, row in r[page].items():
            if op == "elements":
                continue
            print(f"{op:<34} {name:<7}" + "".join(f"{row[s]:>13.3f}" for s in stages))
if "web" in runs and "browser" in runs["web"]:
    a = runs["web"]["browser"].get("adapter", {}).get("adapter") or {}
    print(
        f"browser: {runs['web']['browser'].get('version')}, adapter {a.get('vendor')} {a.get('architecture')} (fallback: {a.get('isFallbackAdapter')})"
    )
