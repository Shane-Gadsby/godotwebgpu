#!/usr/bin/env python3
"""write_hitch_stats.py <dir>: task 806. Reads web-<on|off>-<round>.json and native-<on|off>-<round>.json, pairs them by
round and prints the median difference with its bootstrap 95% interval, in ms. "write frame" is the frame the cache write
ran in (the last of them, when it is spread over frames); the off run's frame of the same number after start stands for it."""

import glob
import json
import os
import random
import re
import statistics
import sys


def boot(xs, n=10000):
    rng = random.Random(806)
    m = sorted(statistics.median(rng.choices(xs, k=len(xs))) for _ in range(n))
    return m[int(n * 0.025)], m[int(n * 0.975)]


def load(d, kind):
    runs = {}
    for f in glob.glob(os.path.join(d, kind + "-*.json")):
        m = re.match(kind + r"-(on|off)-(\d+)\.json", os.path.basename(f))
        if m:
            runs.setdefault(int(m[2]), {})[m[1]] = json.load(open(f))
    return [(r, v["on"], v["off"]) for r, v in sorted(runs.items()) if "on" in v and "off" in v]


def web(on, off):
    k = on["writtenRaf"] - 1 - on["bootRaf"]  # frames after start: the callback before the one that saw the file
    out = {}
    for tag, r in (("on", on), ("off", off)):
        i = r["bootRaf"] + k
        out[tag] = {
            "write frame": r["raf"][i],
            "frame before": r["raf"][i - 1],
            "frame after": r["raf"][i + 1],
            "write frame -5..+10": sum(r["raf"][i - 5 : i + 11]),
            # A write spread over frames ends in "write frame": the dozen before it hold the rest.
            "worst frame of write -12..+3": max(r["raf"][i - 12 : i + 4]),
            "frames -12..+3, summed": sum(r["raf"][i - 12 : i + 4]),
            "worst frame 1.0-3.0 s": max(r["raf"][r["bootRaf"] + 50 : r["bootRaf"] + 180]),
            "worst busy stretch 1.0-3.0 s": max([g for t, g in r["gaps"] if 1000 <= t <= 3000] or [0]),
        }
    return out


def native(on, off):
    k = on["written"]
    t = on["at_us"][k]
    out = {}
    for tag, r in (("on", on), ("off", off)):
        # Uncapped frames: the off run's frames around the same time, not the same number.
        i = min(range(len(r["at_us"])), key=lambda j: abs(r["at_us"][j] - t))
        ms = [u / 1000 for u in r["us"]]
        w = [ms[j] for j in range(len(ms)) if 1e6 <= r["at_us"][j] <= 3e6]
        out[tag] = {
            "write frame": ms[k] if tag == "on" else statistics.median(ms[i - 50 : i + 50]),
            "frame before": ms[(k if tag == "on" else i) - 1],
            "frame after": ms[(k if tag == "on" else i) + 1],
            "worst frame of write -12..+3": max(ms[(k if tag == "on" else i) - 12 : (k if tag == "on" else i) + 4]),
            "worst frame 1.0-3.0 s": max(w),
        }
    return out


d = sys.argv[1]
for kind, fn in (("web", web), ("native", native)):
    pairs = load(d, kind)
    rows = []
    for r, on, off in pairs:
        if (on.get("writtenRaf") if kind == "web" else on.get("written", -1)) in (None, -1):
            print(f"{kind} round {r}: the write was never seen")
            continue
        rows.append(fn(on, off))
    if not rows:
        continue
    print(f"\n{kind}, {len(rows)} pairs (ms)")
    print(f"{'':<30} {'write on':>9} {'off':>9}   on - off [95%]")
    for key in rows[0]["on"]:
        a = [x["on"][key] for x in rows]
        b = [x["off"][key] for x in rows]
        diff = [x - y for x, y in zip(a, b)]
        lo, hi = boot(diff)
        on_ms, off_ms = statistics.median(a), statistics.median(b)
        print(f"{key:<30} {on_ms:9.2f} {off_ms:9.2f}   {statistics.median(diff):+.2f} [{lo:+.2f}, {hi:+.2f}]")
    if kind == "web":
        puts = [sum(p[1] for p in on["puts"]) for _, on, _ in pairs]
        print(f"IndexedDB put of the cache files: median {statistics.median(puts):.2f} ms")
    logs = [line for _, on, _ in pairs for line in on.get("logs", []) if line.startswith("HGC806")]
    for line in logs[:4]:
        print(" ", line)
