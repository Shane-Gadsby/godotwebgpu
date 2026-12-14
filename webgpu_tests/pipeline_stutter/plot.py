# Frame-time graph with foreground compiles marked. usage: plot.py out.png "title@log.pso.tsv" ... (needs matplotlib)
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from analyze import load

# usage: plot.py out.png label1:file1 label2:file2 ...  (time axis: seconds after first frame completes)
out = sys.argv[1]
runs = [a.rsplit("@", 1) for a in sys.argv[2:]]
fig, axes = plt.subplots(len(runs), 1, figsize=(14, 3.2 * len(runs)), sharex=True)
if len(runs) == 1:
    axes = [axes]
for ax, (label, path) in zip(axes, runs):
    P, F = load(path)
    big = [f for f in F if f["dt"] > 3000]
    t0 = big[0]["t"] if big and F.index(big[0]) < 5 else F[0]["t"]
    xs = [(f["t"] - t0) / 1000 for f in F if f["t"] > t0]
    ys = [f["dt"] for f in F if f["t"] > t0]
    ax.plot(xs, ys, lw=0.8, color="#3b6ea5")
    fg = [p for p in P if p["thr"] == "fg" and p["t"] > t0 and p["dur"] >= 1]
    ax.scatter(
        [(p["t"] - t0) / 1000 for p in fg],
        [max(p["dur"], 1) for p in fg],
        s=18,
        color="#d94f30",
        zorder=3,
        label="foreground pipeline compile/wait (ms)",
    )
    bg = [p for p in P if p["thr"] == "bg" and p["t"] > t0]
    ax.scatter(
        [(p["t"] - t0) / 1000 for p in bg],
        [p["dur"] for p in bg],
        s=10,
        marker="x",
        color="#888",
        label="background compile (ms, does not stall)",
    )
    import os
    import re

    lp = path.replace(".pso.tsv", ".log")
    start = None
    for line in open(path):
        if line.startswith("# start_ticks_usec="):
            start = int(line.split("=")[1])
    if start and os.path.exists(lp):
        for line in open(lp, errors="ignore"):
            m = re.match(r"TOGGLE ticks=(\d+) t=[\d.]+ graphics\.(\S+)", line)
            if m:
                x = ((int(m.group(1)) - start) / 1000.0 - t0) / 1000
                ax.axvline(x, color="#2a9d4a", lw=0.8, alpha=0.7)
                ax.text(x, 11000, m.group(2), rotation=90, fontsize=6, va="top", ha="right", color="#2a9d4a")
    ax.set_yscale("log")
    ax.set_ylim(1, 12000)
    ax.set_ylabel("ms")
    ax.set_title(label, fontsize=10, loc="left")
    ax.grid(alpha=0.3)
    ax.legend(loc="upper right", fontsize=7)
axes[-1].set_xlabel("seconds after the first frame of the race scene presents (loading excluded)")
plt.tight_layout()
plt.savefig(out, dpi=110)
