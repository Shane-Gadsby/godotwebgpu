#!/usr/bin/env python3
"""summarize.py <res folder> <tag>: medians over the rounds of webrun.mjs results (res/<tag>-<round>-<export>.json)."""

import collections
import glob
import json
import re
import statistics as st
import sys

res, tag = sys.argv[1], sys.argv[2]
runs = collections.defaultdict(list)
for f in sorted(glob.glob(f"{res}/{tag}-*.json")):
    m = re.match(rf".*{tag}-\d+-(.*)\.json", f)
    if m:
        runs[m.group(1)].append(json.load(open(f)))
print(f"{'export':<22} {'n':>3} {'boot ms':>8} {'first12 ms':>10} {'longest ms':>10} {'settle':>8}")
for name, rs in runs.items():
    first12, longest, settle = [], [], []
    for r in rs:
        i = r["bootRaf"]
        frames = r["raf"][i + 1 : i + 40]
        first12.append(sum(x["d"] for x in frames[:12]))
        longest.append(max(x["d"] for x in frames))
        end = 0
        for x in r["raf"][i + 1 : i + 60]:
            if x["d"] > 5:
                end = x["t"] + x["d"]
        settle.append(end)
    print(
        f"{name:<22} {len(rs):>3} {st.median([r['boot'] for r in rs]):>8.0f} {st.median(first12):>10.1f} {st.median(longest):>10.1f} {st.median(settle):>8.0f}"
    )
