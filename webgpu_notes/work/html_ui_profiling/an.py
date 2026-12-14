#!/usr/bin/env python3
# mypy: ignore-errors
"""an.py <samples> <frames> [--under S] [--not-under S] [--rows N] [--callers S] [--callees S] [--us 100] [--short N]
Function-level table from the preload sampler's output. Times are ms per frame (samples * interval / frames)."""

import argparse
import bisect
import os
import pickle
import re
import sys
from collections import Counter

F = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument("samples")
ap.add_argument("frames", type=float)
ap.add_argument("--under", action="append", default=[])
ap.add_argument("--not-under", action="append", default=[])
ap.add_argument("--rows", type=int, default=40)
ap.add_argument("--callers")
ap.add_argument("--callees")
ap.add_argument("--us", type=float, default=100)
ap.add_argument("--short", type=int, default=110)
ap.add_argument("--depth", type=int, default=3)
ap.add_argument("--selfonly", action="store_true")
ap.add_argument("--inclonly", action="store_true")
a = ap.parse_args()
pk = F + "/syms.pickle"
if os.path.exists(pk):
    addrs, names = pickle.load(open(pk, "rb"))
else:
    rows = []
    for line in open(F + "/syms.txt"):
        p = line.rstrip("\n").split(" ", 2)
        if len(p) == 3:
            rows.append((int(p[0], 16), p[2]))
    rows.sort()
    addrs = [r[0] for r in rows]
    names = [r[1] for r in rows]
    pickle.dump((addrs, names), open(pk, "wb"))


def short(n):
    n = re.sub(r"\[abi:[^\]]*\]", "", n).replace("(anonymous namespace)::", "").replace("HtmlUI::", "")
    # drop argument lists
    i = n.find("(")
    if i > 0 and not n.startswith("("):
        n = n[:i]
    return n[: a.short]


cache = {}


def sym(x):
    if x in cache:
        return cache[x]
    try:
        v = int(x, 16)
    except ValueError:
        return "?"
    if v > 0x40000000:
        r = "[lib]"
    else:
        i = bisect.bisect_right(addrs, v - 1) - 1
        r = short(names[i]) if i >= 0 else "?"
    cache[x] = r
    return r


stacks = []
for line in open(a.samples):
    s = line.split()
    if not s:
        continue
    stacks.append([sym(x) for x in s])
tot = len(stacks)


def keep(st):
    for u in a.under:
        if not any(u in f for f in st):
            return False
    for u in a.not_under:
        if any(u in f for f in st):
            return False
    return True


sel = [s for s in stacks if keep(s)]
k = a.us / 1000.0 / a.frames
print(f"samples {tot}, selected {len(sel)} = {len(sel) * k:.4f} ms/frame (all: {tot * k:.4f})")
if a.callers or a.callees:
    t = a.callers or a.callees
    c = Counter()
    n = 0
    for s in sel:
        for i, f in enumerate(s):
            if t in f:
                n += 1
                if a.callers:
                    c[" <- ".join(s[i + 1 : i + 1 + a.depth])] += 1
                else:
                    c[" -> ".join(reversed(s[max(0, i - a.depth) : i])) or "(self)"] += 1
                break
    print(f"with {t}: {n} = {n * k:.4f} ms/frame")
    for kk, v in c.most_common(a.rows):
        print(f"{v * k:8.4f} {100.0 * v / max(n, 1):5.1f}%  {kk}")
    sys.exit()
selfc = Counter()
incl = Counter()
for s in sel:
    selfc[s[0]] += 1
    for f in set(s):
        incl[f] += 1
n = max(len(sel), 1)
if not a.selfonly:
    print("--- inclusive (ms/frame, % of selected) ---")
    for f, c in incl.most_common(a.rows):
        print(f"{c * k:8.4f} {100.0 * c / n:5.1f}%  {f}")
if not a.inclonly:
    print("--- self ---")
    for f, c in selfc.most_common(a.rows):
        print(f"{c * k:8.4f} {100.0 * c / n:5.1f}%  {f}")
