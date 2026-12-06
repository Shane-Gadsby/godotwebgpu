# Per-toggle pipeline cost. usage: toggles_report.py <log.pso.tsv> <godot stdout log holding TOGGLE lines>
import re
import statistics
import sys

from analyze import load

path = sys.argv[1]
logp = sys.argv[2]
P, F = load(path)
start = None
for l in open(path):
    if l.startswith("# start_ticks_usec="):
        start = int(l.split("=")[1])
tg = []
for l in open(logp, errors="ignore"):
    m = re.match(r"TOGGLE ticks=(\d+) t=([\d.]+) (\S+)", l)
    if m:
        tg.append(((int(m.group(1)) - start) / 1000.0, m.group(3)))
big = [f for f in F if f["dt"] > 3000][-1]["t"]
bounds = [(big, tg[0][0], "before toggles")] + [
    (tg[i][0], tg[i + 1][0] if i + 1 < len(tg) else 1e18, tg[i][1]) for i in range(len(tg))
]
rows = []
for lo, hi, n in bounds:
    fg = [p for p in P if p["thr"] == "fg" and lo <= p["t"] < hi]
    bg = [p for p in P if p["thr"] == "bg" and lo <= p["t"] < hi]
    fr = [f for f in F if lo <= f["t"] < hi]
    med = statistics.median([f["dt"] for f in fr]) if fr else 0
    mx = max([f["dt"] for f in fr] or [0])
    # frames of the toggle itself: first 3 frames after lo
    print(
        "%-26s fg n=%2d sum=%7.1fms max=%6.1fms | bg n=%2d | frames=%3d median=%5.1f max=%6.1f"
        % (n, len(fg), sum(p["dur"] for p in fg), max([p["dur"] for p in fg] or [0]), len(bg), len(fr), med, mx)
    )
    for p in sorted(fg, key=lambda p: -p["dur"])[:3]:
        print("      %-8s %7.1fms %s" % (p["kind"], p["dur"], p["name"]))
