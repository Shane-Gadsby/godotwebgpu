#!/usr/bin/env python3
"""Turns the raw samples written by HTML_UI_PERF_PROFILE (tests/test_html_ui_perf.h) into a table of self and inclusive
time per function: perf_profile.py <executable> <samples file> [rows]."""

import subprocess
import sys
from collections import Counter

exe, samples = sys.argv[1], sys.argv[2]
rows = int(sys.argv[3]) if len(sys.argv) > 3 else 45
stacks = [line.split() for line in open(samples) if line.strip()]
addrs = sorted({a for s in stacks for a in s})
out = subprocess.run(
    ["addr2line", "-C", "-f", "-i", "-a", "-e", exe] + ["0x" + a for a in addrs], capture_output=True, text=True
).stdout.split("\n")
chains: dict[str, list[str]] = {}
cur: str | None = None
i = 0
while i < len(out):
    line = out[i]
    if line.startswith("0x"):
        cur = line[2:].lstrip("0") or "0"
        chains[cur] = []
        i += 1
        continue
    if cur is not None and line and i + 1 < len(out):
        chains[cur].append(line.split("(")[0][:90])
        i += 2
        continue
    i += 1
selfc: Counter[str] = Counter()
incl: Counter[str] = Counter()
for s in stacks:
    seen: set[str] = set()
    for depth, a in enumerate(s):
        fns = chains.get(a.lstrip("0") or "0", ["?"])
        if depth == 0:
            selfc[fns[0]] += 1
        for fn in fns:
            if fn not in seen:
                seen.add(fn)
                incl[fn] += 1
n = len(stacks)
print("samples:", n)
print("--- inclusive ---")
for fn, c in incl.most_common(rows):
    print(f"{100.0 * c / n:5.1f}%  {fn}")
print("--- self ---")
for fn, c in selfc.most_common(rows):
    print(f"{100.0 * c / n:5.1f}%  {fn}")
