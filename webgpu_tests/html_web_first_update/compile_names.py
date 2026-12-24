# ruff: noqa: UP031
"""compile_names.py <log> <sizes.json> <NIMP>: V8 lazy compile ms by class and the dearest functions for A (rest of the _ready frame), B1 and B2..B12.

The log is the one trace_full.sh wrote; sizes.json comes from wasmsizes.py on the names-kept template, NIMP is its imported function count.
"""

import collections
import datetime
import json
import re
import sys

# cnames.py log sizes.json NIMP groupsel : compile ms by class and top functions in the window groups (A = boot frame after _ready, B1, R = B2..B12)
logf, sz, nimp = sys.argv[1], json.load(open(sys.argv[2])), int(sys.argv[3])


def name(i):
    k = i - nimp
    return sz[k][1] if 0 <= k < len(sz) else "import%d" % i


def ts(x):
    return (
        datetime.datetime.strptime(x[:23], "%Y-%m-%dT%H:%M:%S.%f").replace(tzinfo=datetime.timezone.utc).timestamp()
        * 1000
    )


marks = {}
booted = 0.0
comp = []
bfname = None
lines = open(logf, errors="replace").read().split("\n")
for ln in lines:
    m = re.search(r"MARKF (\d+) ([\d.]+) __frame(\d+)", ln)
    if m:
        marks[int(m.group(3))] = (float(m.group(1)), float(m.group(2)))
        continue
    m = re.search(r"BOOTED (\d+)", ln)
    if m:
        booted = float(m.group(1))
        continue
    m = re.search(
        r"^(\S+Z) pw:browser \[pid=\d+\]\[out\] Compiled function (\S+)#(\d+) using (\w+), took (\d+) .s and (\d+) bytes; bodysize (\d+)",
        ln,
    )
    if m:
        comp.append((ts(m.group(1)), int(m.group(3)), m.group(4), int(m.group(5)), int(m.group(7))))
# boot frame = the marked frame that contains booted
bf = [k for k, (a, d) in marks.items() if a <= booted <= a + d][0]
wins = {"A": (booted, marks[bf][0] + marks[bf][1]), "B1": (marks[bf + 1][0], marks[bf + 1][0] + marks[bf + 1][1])}
rest = [(marks[bf + i][0], marks[bf + i][0] + marks[bf + i][1]) for i in range(2, 40) if bf + i in marks]


def cls(n):
    n = (
        re.sub(r"^(bool|void|int|float|unsigned int|long|double|[A-Za-z_:<>, ]+?)\s+(?=[A-Za-z_]+::)", "", n)
        if False
        else n
    )
    if n.startswith("HtmlUI::(anonymous namespace)::"):
        n = n[len("HtmlUI::(anonymous namespace)::") :]
        return (
            "HtmlUI::" + re.match(r"^[A-Za-z_0-9]+", n).group(0) if re.match(r"^[A-Za-z_0-9]+", n) else "HtmlUI::anon"
        )
    m = re.match(r"^((?:[A-Za-z_][A-Za-z0-9_]*::){1,2})", n)
    if m:
        return m.group(1)[:-2]
    return re.sub(r"[(<].*", "", n)[:30]


for g in ["A", "B1", "R"]:
    if g == "R":
        w = [c for c in comp if c[2] == "Liftoff" and any(a - 5 <= c[0] <= b + 15 for a, b in rest)]
    else:
        a, b = wins[g]
        w = [c for c in comp if c[2] == "Liftoff" and a - 5 <= c[0] <= b + 15]
    tot = sum(c[3] for c in w) / 1000
    print("== %s: %d funcs, %.1f ms compile, %d KB body" % (g, len(w), tot, sum(c[4] for c in w) // 1024))
    by: collections.Counter[str] = collections.Counter()
    byn: collections.Counter[str] = collections.Counter()
    byf: collections.Counter[str] = collections.Counter()
    for c in w:
        n = name(c[1])
        by[cls(n)] += c[3]
        byn[cls(n)] += 1
        byf[n] += c[3]
    for k, v in by.most_common(8):
        print("   %6.2f ms %4d f  %s" % (v / 1000, byn[k], k))
    for k, v in byf.most_common(5):
        print(f"   fn {v / 1000:6.2f} ms  {k[:100]}")
