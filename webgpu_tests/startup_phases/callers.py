#!/usr/bin/env python3
"""Callers and callees of functions in a .cpuprofile written by cpu_profile.mjs --out (board task 511).

  callers.py profile.cpuprofile <function-substring> [--depth 6] [--top 12]

Prints the inclusive time (ms) of every function whose name contains the substring, then, for each call path that reaches it,
the chain of callers (nearest first) with the time it accounts for.
"""

import json
import sys
from collections import defaultdict

args = [a for a in sys.argv[1:] if not a.startswith("--")]
opt = {sys.argv[i][2:]: int(sys.argv[i + 1]) for i in range(1, len(sys.argv) - 1) if sys.argv[i].startswith("--")}
depth, top = opt.get("depth", 6), opt.get("top", 12)
prof = json.load(open(args[0]))
needle = args[1]
nodes = {n["id"]: n for n in prof["nodes"]}
parent = {}
for n in prof["nodes"]:
    for c in n.get("children", []):
        parent[c] = n["id"]


def name(i):
    return nodes[i]["callFrame"]["functionName"] or "(anon)"


selfms: defaultdict[int, float] = defaultdict(float)
for sid, dt in zip(prof["samples"], prof["timeDeltas"]):
    selfms[sid] += dt / 1000
paths: defaultdict[tuple[str, ...], float] = defaultdict(float)
total = 0.0
for sid, ms in selfms.items():
    chain, c = [], sid
    while c is not None:
        chain.append(name(c))
        c = parent.get(c)
    hit = next((k for k, f in enumerate(chain) if needle in f), None)
    if hit is None:
        continue
    total += ms
    paths[tuple(chain[hit : hit + depth])] += ms
print(f"{total:.0f} ms inclusive of '{needle}' (own samples below it, any depth)")
for p, ms in sorted(paths.items(), key=lambda x: -x[1])[:top]:
    print(f"{ms:7.0f} ms  " + "  <-  ".join(f[:70] for f in p))
