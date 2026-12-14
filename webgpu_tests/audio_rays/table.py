#!/usr/bin/env python3
"""Prints run.sh's results as a table (microseconds a ray) and checks every engine and platform hit the same count."""

import json
import sys
from pathlib import Path

rows = []
for name in ("native.jsonl", "web.jsonl"):
    path = Path(sys.argv[1]) / name
    if path.exists():
        rows += [json.loads(line) for line in path.read_text().splitlines() if line.strip()]

ok = True
print(
    f"{'engine':16} {'platform':8} {'set':10} {'loop':>7} {'dict':>7} {'into':>7} {'into-loop':>9} {'into_mt':>8}  hits"
)
for r in rows:
    # A threaded web export is its own platform column ("web-mt"): its single-threaded numbers can differ too.
    if r["platform"] == "web" and r.get("web_threads"):
        r["platform"] = "web-mt"
keys = sorted({(r["engine"], r["platform"], r["set"]) for r in rows}, key=lambda k: (k[2], k[0], k[1] != "linux"))
for engine, platform, ray_set in keys:
    m = {r["method"]: r for r in rows if (r["engine"], r["platform"], r["set"]) == (engine, platform, ray_set)}
    us = {k: m[k]["us_per_ray"] if k in m else float("nan") for k in ("loop", "dict", "into", "into_mt")}
    hits = m.get("into", m.get("dict", {})).get("hits")
    print(
        f"{engine:16} {platform:8} {ray_set:10} {us['loop']:7.3f} {us['dict']:7.3f} {us['into']:7.3f} "
        f"{us['into'] - us['loop']:9.3f} {us['into_mt']:8.3f}  {hits}"
    )
for ray_set in sorted({k[2] for k in keys}):
    counts = {r["hits"] for r in rows if r["set"] == ray_set and r["method"] in ("dict", "into")}
    if len(counts) > 1:
        ok = False
        print(f"MISMATCH {ray_set}: hit counts differ between engines/platforms: {sorted(counts)}")
    # Concurrent queries are a measurement, not a requirement: GodotPhysics3D's are not thread-safe (lost hits).
    for r in rows:
        if r["set"] == ray_set and r["method"] == "into_mt" and r["hits"] not in counts:
            print(
                f"NOT THREAD-SAFE {r['engine']} {r['platform']} {ray_set}: {r['hits']} hits from {r['threads']} threads"
            )
sys.exit(0 if ok else 1)
