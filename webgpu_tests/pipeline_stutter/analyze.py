# Frame times and pipeline compiles from a GODOT_PIPELINE_LOG file. usage: analyze.py <log.pso.tsv> [skip_seconds]
import statistics as st
import sys


def load(path):
    P = []
    F = []
    for line in open(path):
        if line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if f[0] == "P":
            P.append(
                dict(
                    t=float(f[1]),
                    kind=f[2],
                    thr=f[3],
                    dur=float(f[4]),
                    extra=int(f[5]),
                    name=f[6] if len(f) > 6 else "",
                )
            )
        elif f[0] == "F":
            F.append(
                dict(t=float(f[1]), frame=int(f[2]), dt=float(f[4]), nfg=int(f[5]), fgms=float(f[6].split("=")[1]))
            )
    return P, F


def pct(a, p):
    a = sorted(a)
    return a[min(len(a) - 1, int(len(a) * p))]


def summarize(path, skip_s=0.0, name=""):
    P, F = load(path)
    t0 = skip_s * 1000
    F = [f for f in F if f["t"] >= t0]
    P = [p for p in P if p["t"] >= t0]
    dts = [f["dt"] for f in F]
    med = st.median(dts)
    spikes = [f for f in F if f["dt"] > med * 1.5 and f["dt"] > med + 3]
    spikes_fg = [f for f in spikes if f["nfg"] > 0]
    fgs = [p for p in P if p["thr"] == "fg"]
    bgs = [p for p in P if p["thr"] == "bg"]
    out = []
    out.append(
        f"{name}: frames={len(F)} median={med:.2f}ms p99={pct(dts, 0.99):.2f} p99.9={pct(dts, 0.999):.2f} max={max(dts):.1f}"
    )
    out.append(
        f"  spikes(>1.5x median and >+3ms)={len(spikes)}  of which with a foreground compile={len(spikes_fg)}; >2x median={sum(1 for f in F if f['dt'] > 2 * med)}; >50ms={sum(1 for f in F if f['dt'] > 50)}; >100ms={sum(1 for f in F if f['dt'] > 100)}"
    )
    out.append(
        f"  pipeline creations: foreground={len(fgs)} ({sum(p['dur'] for p in fgs):.1f} ms total), background={len(bgs)} ({sum(p['dur'] for p in bgs):.1f} ms total)"
    )
    for k in ("render", "compute", "wait"):
        s = [p for p in fgs if p["kind"] == k]
        if s:
            out.append(
                f"    fg {k}: n={len(s)} total={sum(p['dur'] for p in s):.1f}ms max={max(p['dur'] for p in s):.1f}ms"
            )
    return P, F, spikes, out


if __name__ == "__main__":
    path = sys.argv[1]
    skip = float(sys.argv[2]) if len(sys.argv) > 2 else 0
    P, F, spikes, out = summarize(path, skip, path)
    print("\n".join(out))
    fgs = sorted([p for p in P if p["thr"] == "fg"], key=lambda p: -p["dur"])
    print("  top fg:")
    for p in fgs[:15]:
        print(f"    t={p['t'] / 1000:6.1f}s {p['kind']:7s} {p['dur']:7.2f}ms spec={p['extra']} {p['name']}")
    print("  worst frames:")
    for f in sorted(F, key=lambda f: -f["dt"])[:12]:
        print(f"    t={f['t'] / 1000:6.1f}s dt={f['dt']:7.2f}ms nfg={f['nfg']} fg_ms={f['fgms']:.2f}")
