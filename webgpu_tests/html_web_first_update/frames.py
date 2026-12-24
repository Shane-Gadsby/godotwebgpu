# ruff: noqa: UP031
"""frames.py <res dir> <tag>: medians from webrun.mjs results without a profiler: the rest of the frame that holds _ready (A), the first frame after it (B1), B2..B12."""

import collections
import glob
import json
import re
import statistics as st
import sys

# frames.py <res dir> <tag>: unprofiled medians: boot-frame remainder (A), B1, B2..B12, sum, per export
res, tag = sys.argv[1:3]
runs = collections.defaultdict(list)
for f in sorted(glob.glob(f"{res}/{tag}-*.json")):
    m = re.match(rf".*/{tag}-\d+-(.*)\.json", f)
    if m:
        runs[m.group(1)].append(json.load(open(f)))
print(
    "%-18s %3s %8s %8s %8s %8s %8s %8s"
    % ("export", "n", "A rest", "B1", "B2..B12", "first12", "A+first12", "page->_ready")
)
for name, rs in runs.items():
    A = []
    B1 = []
    R = []
    S = []
    for r in rs:
        i = r["bootRaf"]
        raf = r["raf"]
        bf = raf[i]
        a = bf["t"] + bf["d"] - r["boot"]
        fr = [x["d"] for x in raf[i + 1 : i + 13]]
        A.append(a)
        B1.append(fr[0])
        R.append(sum(fr[1:]))
        S.append(sum(fr))
    print(
        "%-18s %3d %8.1f %8.1f %8.1f %8.1f %8.1f %8.0f"
        % (
            name,
            len(rs),
            st.median(A),
            st.median(B1),
            st.median(R),
            st.median(S),
            st.median(A) + st.median(S),
            st.median([r["boot"] for r in rs]),
        )
    )
