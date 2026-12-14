# Per-toggle pipeline cost. usage: toggles_report.py <log.pso.tsv> <godot stdout log holding TOGGLE lines>
#
# One row per toggle: the compiles and waits that ran on the thread that draws (fg), the ones on workers (bg), and the
# frame times until the next toggle. Under each row, the three longest foreground pipelines, then the "setup" lines:
# first-use work that is not a pipeline (shader modules, NGX features, a feature's constructor), which may enclose the
# pipelines above it and is not part of the sum.
import re
import statistics
import sys

from analyze import load

path = sys.argv[1]
logp = sys.argv[2]
P, F = load(path)
start = 0
for line in open(path):
    if line.startswith("# start_ticks_usec="):
        start = int(line.split("=")[1])
tg = []
for line in open(logp, errors="ignore"):
    m = re.match(r"TOGGLE ticks=(\d+) t=([\d.]+) (\S+)", line)
    if m:
        tg.append(((int(m.group(1)) - start) / 1000.0, m.group(3)))
big = [f for f in F if f["dt"] > 3000][-1]["t"]
bounds = [(big, tg[0][0], "before toggles")] + [
    (tg[i][0], tg[i + 1][0] if i + 1 < len(tg) else 1e18, tg[i][1]) for i in range(len(tg))
]
for lo, hi, n in bounds:
    fg = [p for p in P if p["thr"] == "fg" and p["kind"] != "setup" and lo <= p["t"] < hi]
    setup = [p for p in P if p["kind"] == "setup" and p["thr"] == "fg" and lo <= p["t"] < hi]
    bg = [p for p in P if p["thr"] == "bg" and lo <= p["t"] < hi]
    fr = [f for f in F if lo <= f["t"] < hi]
    med = statistics.median([f["dt"] for f in fr]) if fr else 0
    mx = max([f["dt"] for f in fr] or [0])
    first3 = max([f["dt"] for f in fr if f["t"] < lo + 3000] or [0])  # the worst frame in the 3 s after the toggle
    total = sum(p["dur"] for p in fg)
    worst = max([p["dur"] for p in fg] or [0])
    print(
        f"{n:<26s} fg n={len(fg):2d} sum={total:7.1f}ms max={worst:6.1f}ms | bg n={len(bg):2d} | frames={len(fr):3d} median={med:5.1f} max={mx:6.1f} first3s={first3:6.1f}"
    )
    for p in sorted(fg, key=lambda p: -p["dur"])[:3]:
        print(f"      {p['kind']:<8s} {p['dur']:7.1f}ms {p['name']}")
    for p in sorted(setup, key=lambda p: -p["dur"])[:8]:
        print(f"      {p['kind']:<8s} {p['dur']:7.1f}ms {p['name']}")
