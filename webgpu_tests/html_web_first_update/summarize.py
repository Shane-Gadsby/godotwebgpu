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
print(
    f"{'export':<22} {'n':>3} {'boot ms':>8} {'first12 ms':>10} {'longest ms':>10} {'settle':>8} {'init ms':>8} {'reads<boot':>10} {'reads all':>9}"
)
for name, rs in runs.items():
    first12, longest, settle, init, reads_boot, reads_all = [], [], [], [], [], []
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
        # Engine start-up: from the first long frame (the engine's own init) to _ready, and the shader and program status
        # reads (ms) made before _ready and in all (webrun.mjs's whole-page totals; absent in older results).
        long0 = next((x for x in r["raf"] if x["d"] > 100), None)
        init.append(r["boot"] - long0["t"] if long0 else float("nan"))

        def ms(d):
            return sum(d.get(k, [0, 0])[1] for k in ("getShaderParameter", "getProgramParameter"))

        reads_boot.append(ms(r.get("glBoot") or {}))
        reads_all.append(ms(r.get("glTot") or {}))
    print(
        f"{name:<22} {len(rs):>3} {st.median([r['boot'] for r in rs]):>8.0f} {st.median(first12):>10.1f} {st.median(longest):>10.1f} {st.median(settle):>8.0f} {st.median(init):>8.0f} {st.median(reads_boot):>10.0f} {st.median(reads_all):>9.0f}"
    )
