#!/usr/bin/env python3
"""write_hitch_pages_stats.py <dir> <variant>...: task 822. Reads web-<variant|off>-<round>.json and native-... from
write_hitch_pages.sh. The write of a many-page face lasts a hundred frames or more, so its window is every frame after the
start-up's heavy ones (over 15 ms, among the first 20 from start) up to two past the frame the file appeared in; the off run of the same round gives
the same frames by number after start. Prints each metric's median and the median paired difference with its bootstrap 95%
interval, in ms."""

import glob
import json
import os
import random
import statistics
import sys

HEAVY_MS = 15.0
START_UP_FRAMES = 20  # the heavy frames of start-up are among these; a heavy one later is counted, whatever made it
TASKS_FROM_MS = 1300.0  # after start; start-up's own long tasks are over by then


def boot(xs, n=10000):
    rng = random.Random(822)
    m = sorted(statistics.median(rng.choices(xs, k=len(xs))) for _ in range(n))
    return m[int(n * 0.025)], m[int(n * 0.975)]


def frames(kind, r):
    """The frame times in ms, the frame of start and the frame the file appeared in."""
    if kind == "web":
        # The file is looked for in the frame the write's steps run in (process_frame comes before _process). No file
        # in the off run: only its frames are used.
        return r["raf"], r["bootRaf"], r["writtenRaf"]
    return [u / 1000.0 for u in r["us"]], 0, r["written"]


def window(times, start, written):
    heavy = [i for i in range(start, min(written, start + START_UP_FRAMES)) if times[i] > HEAVY_MS]
    first = (heavy[-1] if heavy else start) + 3
    return first - start, written + 3 - start  # relative to start, end excluded


def measure(times, start, rel):
    w = times[start + rel[0] : start + rel[1]]
    return {"worst frame": max(w), "frames summed": sum(w), "frames over 4 ms": sum(1 for t in w if t > 4.0)}


def worst_task(run, written):
    """The longest main-thread busy stretch (ms) while the file was written and stored (task 927): from just before the
    write's timer, 1.5 s after the first draw, to half a second past the file's appearance in the run it is compared with.
    Stretches under 2 ms are not recorded, and count as 0."""
    return max([d for at, d in run["gaps"] if TASKS_FROM_MS <= at <= written + 500.0] or [0.0])


def put_task(run):
    """The longest busy stretch (ms) that holds a put of a cache file: the task the browser copies it in. 0 when every such
    task is under the 2 ms that is recorded."""
    return max([d for at, d in run["gaps"] if any(at - 0.5 <= p <= at + d for p, _ in run["puts"])] or [0.0])


def main(d, variants):
    for kind in ("web", "native"):
        runs = {}
        for f in glob.glob(os.path.join(d, kind + "-*.json")):
            v, r = os.path.basename(f)[len(kind) + 1 : -5].rsplit("-", 1)
            runs.setdefault(int(r), {})[v] = json.load(open(f))
        print("== " + kind)
        on = {}  # variant -> metric -> round -> (on, off)
        for r, by in sorted(runs.items()):
            for v in variants:
                if v not in by or "off" not in by:
                    continue
                t, start, written = frames(kind, by[v])
                if (kind == "web" and by[v]["written"] is None) or written < 0:
                    print(f"no file written: {kind} {v} {r}")
                    continue
                rel = window(t, start, written)
                off_t, off_start, _ = frames(kind, by["off"])
                if off_start + rel[1] > len(off_t):
                    print(f"off run too short: round {r}")
                    continue
                a, b = measure(t, start, rel), measure(off_t, off_start, rel)
                a["finish frame"], b["finish frame"] = t[written], off_t[off_start + written - start]
                if kind == "web":
                    # The browser's own copy of the finished file into IndexedDB: a task of its own, outside the frames.
                    a["IndexedDB put"], b["IndexedDB put"] = [
                        max([d for _, d in x["puts"]] or [0.0]) for x in (by[v], by["off"])
                    ]
                    a["browser task"], b["browser task"] = [worst_task(x, by[v]["written"]) for x in (by[v], by["off"])]
                    a["task with a put"], b["task with a put"] = [put_task(x) for x in (by[v], by["off"])]
                a["frames in the window"] = b["frames in the window"] = rel[1] - rel[0]
                for k in a:
                    on.setdefault(v, {}).setdefault(k, {})[r] = (a[k], b[k])
        for metric in next(iter(on.values()), {}):
            for v in variants:
                p = on[v][metric]
                diff = [a - b for a, b in p.values()]
                lo, hi = boot(diff)
                on_median = statistics.median(a for a, _ in p.values())
                off_median = statistics.median(b for _, b in p.values())
                print(
                    f"{metric:<22} {v:<8} n={len(p):2} on {on_median:7.2f} off {off_median:7.2f}"
                    f"  on-off {statistics.median(diff):+7.2f} [{lo:+.2f}, {hi:+.2f}]"
                )
            base = variants[0]
            for v in variants[1:]:
                rounds = sorted(set(on[v][metric]) & set(on[base][metric]))
                diff = [on[v][metric][r][0] - on[base][metric][r][0] for r in rounds]
                lo, hi = boot(diff)
                print(f"{metric:<22} {v} - {base}: {statistics.median(diff):+7.2f} [{lo:+.2f}, {hi:+.2f}]")
    sizes = {}
    for f in glob.glob(os.path.join(d, "size-*.txt")):
        v = os.path.basename(f)[5:-4].rsplit("-", 1)[0]
        sizes.setdefault(v, set()).add(open(f).read().strip())
    for v in sorted(sizes):
        print("file bytes {}: {}".format(v, ", ".join(sorted(sizes[v]))))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
