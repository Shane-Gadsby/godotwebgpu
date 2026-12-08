#!/usr/bin/env python3
"""bench.sh's table: median and spread of each arm per binary, over the rounds that ran at the boost clock.

usage: bench_table.py <dir of r<round>_b<binary>.log> <rounds> <binaries>
"""

import re
import statistics
import sys

out, rounds, nb = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
data: dict[tuple[int, str], list[tuple[int, float]]] = {}  # (binary, arm) -> [(round, ms)]
passes: dict[int, list[str]] = {}
floor = 1e9
for b in range(nb):
    for r in range(1, rounds + 1):
        try:
            with open(f"{out}/r{r}_b{b}.log") as f:
                text = f.read()
        except OSError:
            continue
        for m in re.finditer(r"^CLOUDBENCH (\S+(?: q\d)?) ([\d.]+)$", text, re.M):
            data.setdefault((b, m.group(1)), []).append((r, float(m.group(2))))
            if m.group(1) == "none":
                floor = min(floor, float(m.group(2)))
        for m in re.finditer(r"^CLOUDPASSES:(.*)$", text, re.M):
            passes.setdefault(b, []).append(m.group(1))
good = set()
for (b, arm), rows in data.items():
    if arm == "none":
        for r, x in rows:
            if x < 1.6 * floor:
                good.add((b, r))
arms: list[str] = []
for _, arm in data:
    if arm not in arms:
        arms.append(arm)
kept = [len([1 for (bb, _) in good if bb == b]) for b in range(nb)]
print(f"rounds {rounds}, binaries {nb}, boost-clock rounds kept per binary: {kept}")
print(f"{'arm':<14}", *[f"{f'bin{b} median [min..max] n':<34}" for b in range(nb)])
for arm in arms:
    row = []
    for b in range(nb):
        v = [x for r, x in data.get((b, arm), []) if (b, r) in good]
        row.append(f"{statistics.median(v):.3f} [{min(v):.3f}..{max(v):.3f}] n={len(v)}" if v else "-")
    print(f"{arm:<14}", *[f"{c:<34}" for c in row])
for b in range(nb):
    print(f"bin{b} passes (last round): {passes.get(b, ['-'])[-1]}")
