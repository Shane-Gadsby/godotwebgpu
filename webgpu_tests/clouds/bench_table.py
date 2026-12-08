#!/usr/bin/env python3
"""bench.sh's table: median and spread of each arm per binary, over the rounds that ran at the boost clock.

usage: bench_table.py <dir of r<round>_b<binary>.log> <rounds> <binaries>
"""
import re
import statistics
import sys

out, rounds, nb = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
data = {}  # (binary, arm) -> [(round, ms)]
passes = {}
floor = 1e9
for b in range(nb):
    for r in range(1, rounds + 1):
        try:
            text = open(f"{out}/r{r}_b{b}.log").read()
        except OSError:
            continue
        for m in re.finditer(r"^CLOUDBENCH (\S+(?: q\d)?) ([\d.]+)$", text, re.M):
            data.setdefault((b, m.group(1)), []).append((r, float(m.group(2))))
            if m.group(1) == "none":
                floor = min(floor, float(m.group(2)))
        for m in re.finditer(r"^CLOUDPASSES:(.*)$", text, re.M):
            passes.setdefault(b, []).append(m.group(1))
good = set()
for (b, arm), v in data.items():
    if arm == "none":
        for r, x in v:
            if x < 1.6 * floor:
                good.add((b, r))
arms = []
for _, arm in data:
    if arm not in arms:
        arms.append(arm)
print("rounds %d, binaries %d, boost-clock rounds kept per binary: %s" % (rounds, nb, [len([1 for (bb, r) in good if bb == b]) for b in range(nb)]))
print("%-14s" % "arm", *["%-34s" % ("bin%d median [min..max] n" % b) for b in range(nb)])
for arm in arms:
    row = []
    for b in range(nb):
        v = [x for r, x in data.get((b, arm), []) if (b, r) in good]
        row.append("%.3f [%.3f..%.3f] n=%d" % (statistics.median(v), min(v), max(v), len(v)) if v else "-")
    print("%-14s" % arm, *["%-34s" % c for c in row])
for b in range(nb):
    print("bin%d passes (last round): %s" % (b, passes.get(b, ["-"])[-1]))
