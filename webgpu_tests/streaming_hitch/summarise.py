import glob
import os
import re
import statistics
import sys

pat = re.compile(
    r"\[hitch\] t=([\d.]+) frame ([\d.]+) ms: physics ([\d.]+) process ([\d.]+) rs_sync ([\d.]+) rs_draw ([\d.]+) cpu ([\d.]+) \|(.*)"
)
vp_pat = re.compile(r"vk_present=([\d.]+)")
METRIC = os.environ.get("METRIC", "cpu")  # cpu = main thread CPU time; work = wall minus present


def frames(path, skip=3.0):
    pts = []
    for line in open(path, errors="replace"):
        m = pat.match(line)
        if m:
            t, fr = float(m.group(1)), float(m.group(2))
            cpu = float(m.group(7))
            vp = vp_pat.search(m.group(8))
            work = fr - (float(vp.group(1)) if vp else 0.0)
            pts.append((t, cpu if METRIC == "cpu" else work))
    if not pts:
        return []
    t0 = pts[0][0]
    return [ms for t, ms in pts if t - t0 > skip]


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p / 100))]


if __name__ == "__main__":
    print("metric:", METRIC)
    print(
        "{:<34} {:>6} {:>6} {:>7} {:>7} {:>7} {:>7} {:>5}".format(
            "config (median of reps)", "p50", "p99", "p99.9", "max", ">3ms", ">8.3ms", "reps"
        )
    )
    for spec in sys.argv[1:]:
        prefix, label = spec.split("=", 1)
        stats = []
        for f in sorted(glob.glob(prefix + "_[0-9].err")):
            fr = frames(f)
            if not fr:
                continue
            stats.append((
                pct(fr, 50),
                pct(fr, 99),
                pct(fr, 99.9),
                max(fr),
                sum(1 for x in fr if x > 3) / len(fr) * 1000,
                sum(1 for x in fr if x > 8.3) / len(fr) * 1000,
            ))
        if not stats:
            continue
        med: list[float] = [statistics.median(s[i] for s in stats) for i in range(6)]
        print("{:<34} {:6.2f} {:6.2f} {:7.2f} {:7.2f} {:7.1f} {:7.2f} {:>5}".format(label, *med, len(stats)))
        if os.environ.get("REPS"):
            for s in stats:
                print(
                    "      rep: p50 {:.2f} p99 {:.2f} p99.9 {:.2f} max {:.2f}  >3ms/1000f {:.1f} >8.3ms/1000f {:.2f}".format(
                        *s
                    )
                )
    print("(>3ms and >8.3ms are frames per 1000 frames)")
