#!/usr/bin/env python3
"""Control vs HtmlView benchmark runner (see README.md; run it through run.sh).

Runs project/ in the editor binary natively (a hidden Xvfb display, the real GPU through Vulkan) or as a web export in headed
Chrome, one or more times, and writes results.json and results.md. With --check it compares HtmlView against baseline.json and
exits 1 when it regressed; --update-baseline stores the run as the new baseline.
"""

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))

SCREEN_TITLES = {
    "main_menu": "Main menu (static, 6 buttons, 2 panels)",
    "hud": "HUD (about 15 values rewritten per frame)",
    "inventory": "Inventory grid (500 slots, 5 counts and the highlight change per frame)",
    "list": "Scrolling list (5,000 rows, one wheel notch per frame)",
    "list_cv": "Scrolling list with content-visibility: auto on the rows (HtmlView only differs)",
    "settings": "Settings form (about 45 widgets, 3 sliders move per frame)",
    "transitions": "Transitions (60 cards, CSS transitions vs one Tween)",
    "tooltips": "Tooltip storm (300 cells, the pointer moves one cell per frame)",
    "dialogue": "Dialogue box (a typewriter line, counted choices, an input prompt and a blended glow over 300 chips)",
    "deep_nesting": "Deep nesting (40 panels inside each other, a six-level row, card, row menu, the innermost value changes per frame)",
}

# (label, path into the implementation's aggregate, unit/format, higher_is_better, html_only)
ROWS = [
    ("load: build code (ms)", ("load_build_ms", "median"), "ms", False, False),
    ("load: until the first frame is ready to draw (ms)", ("load_ready_ms", "median"), "ms", False, False),
    ("load: until the first frame is presented (ms)", ("load_first_frame_ms", "median"), "ms", False, False),
    ("frame time, median (ms)", ("frame", "frame_ms", "median"), "ms", False, False),
    ("frame time, p99 (ms)", ("frame", "frame_ms", "p99"), "ms", False, False),
    ("frame time, 1% low (ms, mean of the slowest 1%)", ("frame", "frame_ms", "low1"), "ms", False, False),
    (
        "CPU: update before draw (ms): scripts, containers or HtmlView, canvas item updates",
        ("frame", "update_ms", "median"),
        "ms",
        False,
        False,
    ),
    ("CPU: of which the screen's own script (ms)", ("frame", "script_ms", "median"), "ms", False, False),
    ("CPU: render, viewport measure (ms)", ("frame", "render_cpu_ms", "median"), "ms", False, False),
    ("GPU: render, viewport measure (ms)", ("frame", "render_gpu_ms", "median"), "ms", False, False),
    ("HtmlView: sheets and environment (ms)", ("frame", "sheets_ms", "mean"), "ms", False, True),
    ("HtmlView: style (ms)", ("frame", "style_ms", "mean"), "ms", False, True),
    ("HtmlView: layout (ms)", ("frame", "layout_ms", "mean"), "ms", False, True),
    ("HtmlView: display list (ms)", ("frame", "display_list_ms", "mean"), "ms", False, True),
    ("HtmlView: canvas items (ms)", ("frame", "paint_ms", "mean"), "ms", False, True),
    ("HtmlView: updates per frame", ("frame", "html_updates", "mean"), "n", False, True),
    ("canvas draw calls per frame", ("frame", "draw_calls", "median"), "n", False, False),
    ("canvas objects drawn per frame", ("frame", "canvas_objects", "median"), "n", False, False),
    ("canvas items alive", ("canvas_items", "median"), "n", False, False),
    ("nodes (engine) added", ("nodes", "median"), "n", False, False),
    ("HTML elements", ("elements", "median"), "n", False, True),
    ("memory: heap (malloc), added (KiB)", ("memory_malloc_kb", "median"), "kb", False, False),
    ("memory: static (Godot only), added (KiB)", ("memory_static_kb", "median"), "kb", False, False),
    ("memory: video, added (KiB)", ("video_memory_kb", "median"), "kb", False, False),
    ("click: until the handler ran (ms)", ("click", "handler_ms", "median"), "ms", False, False),
    ("click: until the change was drawn (ms)", ("click", "visible_ms", "median"), "ms", False, False),
]

# What --check compares: (path, kind). "ratio": HtmlView / Control (cancels how fast the machine is just now), "abs": the HtmlView
# number itself (counts do not depend on the machine's speed); "mem": the same for memory, with 25% and 2 MiB of slack because
# what the allocator gave back from the screen before is in the figure.
CHECKS = [
    (("load_ready_ms", "median"), "ratio"),
    (("frame", "update_ms", "median"), "ratio"),
    (("frame", "render_cpu_ms", "median"), "ratio"),
    (("frame", "draw_calls", "median"), "abs"),
    (("canvas_items", "median"), "abs"),
    (("memory_malloc_kb", "median"), "mem"),
    (("memory_static_kb", "median"), "mem"),
    (("video_memory_kb", "median"), "mem"),
]


def dig(d, path):
    for p in path:
        if not isinstance(d, dict) or p not in d:
            return None
        d = d[p]
    return d


def log(msg):
    print(msg, file=sys.stderr, flush=True)


def sh(cmd, **kw):
    return subprocess.run(cmd, text=True, **kw)


def machine_load():
    scons = sh(["pgrep", "-c", "scons"], capture_output=True).stdout.strip() or "0"
    la = os.getloadavg()
    return {"loadavg": [round(x, 2) for x in la], "scons_processes": int(scons), "cpus": os.cpu_count()}


def prepare_project(work):
    proj = os.path.join(work, "project")
    shutil.rmtree(proj, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "project"), proj)
    return proj


def run_native(args, work, proj, index):
    cmd = [args.editor, "--path", proj, "--rendering-method", args.renderer]
    cmd += ["--rendering-driver", "opengl3" if args.renderer == "gl_compatibility" else "vulkan"]
    cmd += [
        "--",
        f"--frames={args.frames}",
        f"--warmup={args.warmup}",
        f"--rounds={args.rounds}",
        f"--clicks={args.clicks}",
    ]
    if args.only:
        cmd.append(f"--only={args.only}")
    if args.shots:
        os.makedirs(args.shots, exist_ok=True)
        cmd.append(f"--shots={os.path.abspath(args.shots)}")
    if not args.no_xvfb:
        cmd = ["xvfb-run", "-a", "-s", "-screen 0 1280x720x24"] + cmd
    out = os.path.join(work, f"native_{index}.log")
    with open(out, "w") as f:
        r = sh(cmd, stdout=f, stderr=subprocess.STDOUT)
    result = None
    script_errors = []
    with open(out, errors="replace") as f:
        for line in f:
            if line.startswith("BENCH_RESULT "):
                result = json.loads(line[len("BENCH_RESULT ") :])
            elif line.startswith("SCRIPT ERROR"):
                script_errors.append(line.strip())
    if script_errors:
        log(f"{len(script_errors)} script error(s) in {out}, so the numbers cannot be trusted: {script_errors[0]}")
        sys.exit(2)
    if result is None:
        log(f"no BENCH_RESULT in {out} (exit {r.returncode}); tail:")
        log("".join(open(out, errors="replace").readlines()[-15:]))
        sys.exit(2)
    return result


def run_web(args, work, proj, index):
    template = args.template or os.path.join(ROOT, "bin", "godot.web.template_release.wasm32.nothreads.zip")
    if not os.path.isfile(template):
        log(f"no web template at {template}; build it (README.md)")
        sys.exit(2)
    web = os.path.join(work, "web")
    if index == 0:
        preset = os.path.join(proj, "export_presets.cfg")
        txt = open(preset).read().replace("@TEMPLATE@", template)
        open(preset, "w").write(txt)
        shutil.rmtree(web, ignore_errors=True)
        os.makedirs(web)
        cmd = [
            "xvfb-run",
            "-a",
            args.editor,
            "--path",
            proj,
            "--rendering-driver",
            "vulkan",
            "--export-release",
            "Web",
            os.path.join(web, "index.html"),
        ]
        sh(cmd, stdout=open(os.path.join(work, "export.log"), "w"), stderr=subprocess.STDOUT)
        if not os.path.isfile(os.path.join(web, "index.html")):
            log(f"export failed, see {work}/export.log")
            sys.exit(2)
    harness = os.path.join(work, "chrome", "chrome-harness.mjs")
    if not os.path.isfile(harness):
        sh(
            [args.pb, "proc", "browser-gpu", "--files", os.path.join(work, "chrome")],
            capture_output=True,
            cwd=os.path.dirname(args.pb),
        )
    if not os.path.isfile(harness):
        log("cannot fetch the browser harness with pb proc browser-gpu --files")
        sys.exit(2)
    query = f"frames={args.frames}&warmup={args.warmup}&rounds={args.rounds}&clicks={args.clicks}"
    if args.only:
        query += f"&only={args.only}"
    out = os.path.join(work, f"web_{index}.json")
    env = dict(os.environ, HARNESS_HIDDEN_DISPLAY="1")
    r = sh(
        [
            "xvfb-run",
            "-a",
            "-s",
            "-screen 0 1920x1080x24",
            "node",
            os.path.join(HERE, "run_chrome.mjs"),
            harness,
            web,
            out,
            query,
        ],
        env=env,
        stdout=subprocess.DEVNULL,
    )
    if r.returncode != 0 or not os.path.isfile(out):
        log("the Chrome run failed")
        sys.exit(2)
    return json.load(open(out))


def combine(runs):
    """Pools the aggregates of several processes: the median of their medians; the spread of every round median."""
    out = {"meta": runs[0]["meta"], "screens": {}}
    out["meta"]["runs"] = len(runs)
    for name in runs[0]["screens"]:
        out["screens"][name] = {}
        for impl in runs[0]["screens"][name]:
            agg = [r["screens"][name][impl] for r in runs]
            out["screens"][name][impl] = merge_impl(agg)
    return out


def merge_impl(aggs):
    res = {}
    first = aggs[0]
    for key in (
        "load_build_ms",
        "load_ready_ms",
        "load_first_frame_ms",
        "memory_malloc_kb",
        "memory_static_kb",
        "video_memory_kb",
        "nodes",
        "elements",
        "canvas_items",
    ):
        if key in first:
            vals = [a[key]["median"] for a in aggs if key in a]
            res[key] = {
                "median": statistics.median(vals),
                "min": min(a[key]["min"] for a in aggs if key in a),
                "max": max(a[key]["max"] for a in aggs if key in a),
            }
    res["frame"] = {}
    for k in first["frame"]:
        rounds = [x for a in aggs for x in a["frame"][k]["round_medians"]]
        res["frame"][k] = {
            "median": statistics.median(a["frame"][k]["median"] for a in aggs),
            "mean": statistics.median(a["frame"][k]["mean"] for a in aggs),
            "p99": statistics.median(a["frame"][k]["p99"] for a in aggs),
            "low1": statistics.median(a["frame"][k]["low1"] for a in aggs),
            "min": min(rounds),
            "max": max(rounds),
        }
    res["click"] = {}
    for k in ("handler_ms", "visible_ms"):
        rounds = [x for a in aggs for x in a["click"][k]["round_medians"]]
        if not rounds:  # No click target in this version of the screen: the table says n/a.
            res["click"][k] = {}
            continue
        res["click"][k] = {
            "median": statistics.median(a["click"][k]["median"] for a in aggs if "median" in a["click"][k]),
            "min": min(rounds),
            "max": max(rounds),
        }
    res["click"]["misses"] = sum(a["click"]["misses"] for a in aggs)
    if "extra" in first:
        res["extra"] = first["extra"]
    return res


def fmt(v, unit):
    if v is None:
        return "n/a"
    if unit == "ms":
        return f"{v:.3f}" if v < 10 else f"{v:.1f}"
    if unit == "kb":
        return f"{v:,.0f}"
    return f"{v:,.1f}" if v != int(v) else f"{int(v):,}"


def cell(impl, path, unit):
    v = dig(impl, path)
    if v is None:
        return None, ""
    spread = ""
    holder = dig(impl, path[:-1])
    if isinstance(holder, dict) and "min" in holder and "max" in holder and path[-1] in ("median", "mean"):
        lo, hi = holder["min"], holder["max"]
        if hi - lo > 0:
            spread = f" ({fmt(lo, unit)}-{fmt(hi, unit)})"
    return v, fmt(v, unit) + spread


def write_markdown(res, path, extra_header=""):
    m = res["meta"]
    lines = ["# Control vs HtmlView", ""]
    lines.append(
        f"Engine {m['engine']}, {m['os']}, {'web (Chrome)' if m['web'] else 'native'}, renderer {m['renderer']} ({m.get('driver', '')}), adapter {m.get('adapter', '')}."
    )
    lines.append(
        f"Viewport {int(m['viewport'][0])}x{int(m['viewport'][1])}, window {m['window'][0]}x{m['window'][1]}; {m['frames']} frames after {m['warmup']} warm-up, {m['rounds']} rounds per side (order alternating), {m['runs']} process run(s), {m['clicks']} clicks."
    )
    if extra_header:
        lines.append(extra_header)
    if not m.get("malloc_memory_tracked", False):
        if m.get("web"):
            lines.append("Memory: heap (malloc) is unavailable in web exports (requires Linux glibc mallinfo2()).")
        else:
            lines.append(
                "Memory: heap (malloc) is unavailable on this platform/build (requires Linux glibc mallinfo2())."
            )
    lines += [
        "",
        "Each cell is the median over the rounds; (a-b) is the range of the round medians. Ratio is HtmlView / Control, so below 1 means HtmlView is cheaper.",
        "",
    ]
    for name, impls in res["screens"].items():
        c = impls.get("control")
        h = impls.get("html")
        lines.append(f"## {SCREEN_TITLES.get(name, name)}")
        lines.append("")
        lines.append("| metric | Control | HtmlView | ratio |")
        lines.append("| --- | ---: | ---: | ---: |")
        for label, mpath, unit, _hib, html_only in ROWS:
            cv, cs = cell(c, mpath, unit) if c else (None, "")
            hv, hs = cell(h, mpath, unit) if h else (None, "")
            if cv is None and hv is None:
                if mpath in (("memory_malloc_kb", "median"), ("memory_static_kb", "median")):
                    lines.append(f"| {label} | n/a | n/a |  |")
                continue
            if html_only:
                cs = "-"
            elif mpath[0] == "click":
                cs, hs = cs or "n/a", hs or "n/a"
            ratio = ""
            if cv and hv is not None and cv > 0 and not html_only:
                ratio = f"{hv / cv:.2f}"
            elif cv == 0 and hv == 0:
                ratio = "1.00"
            lines.append(f"| {label} | {cs or 'n/a'} | {hs or 'n/a'} | {ratio} |")
        for impl, tag in ((c, "Control"), (h, "HtmlView")):
            if impl and impl["click"]["misses"]:
                lines.append(f"\n{tag}: {impl['click']['misses']} scripted click(s) never reached the handler.")
        lines.append("")
    open(path, "w").write("\n".join(lines))


def baseline_key(args):
    return ("web" if args.web else "native") + "-" + args.renderer


def collect_checkable(res):
    out = {}
    for name, impls in res["screens"].items():
        c, h = impls.get("control"), impls.get("html")
        if not c or not h:
            continue
        for path, kind in CHECKS:
            hv, cv = dig(h, path), dig(c, path)
            if hv is None:
                continue
            key = f"{name}/{'.'.join(path)}"
            if kind == "ratio":
                if cv is None or cv <= 0:
                    continue
                out[key] = {"kind": kind, "value": hv / cv, "html": hv, "control": cv}
            else:
                out[key] = {"kind": kind, "value": hv, "html": hv}
    return out


def check(res, args):
    path = os.path.join(HERE, "baseline.json")
    if not os.path.isfile(path):
        log("no baseline.json yet: run with --update-baseline first")
        return 2
    base = json.load(open(path)).get(baseline_key(args))
    if not base:
        log(f"baseline.json has no entry for {baseline_key(args)}")
        return 2
    cur = collect_checkable(res)
    failures = []
    for key, b in base["metrics"].items():
        c = cur.get(key)
        if c is None:
            continue
        tol = args.tolerance if b["kind"] == "ratio" else (0.25 if b["kind"] == "mem" else args.count_tolerance)
        # Timings under 0.05 ms are noise on either side.
        if b["kind"] == "ratio" and max(b["html"], c["html"]) < 0.05:
            continue
        slack = {"ratio": 0.0, "abs": 1.0, "mem": 2048.0}[b["kind"]]
        limit = max(b["value"], 0.0) * (1 + tol) + slack
        if c["value"] > limit:
            failures.append(f"{key}: {c['value']:.3f} against baseline {b['value']:.3f} (limit {limit:.3f})")
    if failures:
        print("HtmlView regressed against the baseline:")
        for f in failures:
            print("  " + f)
        return 1
    print(f"no regression against the baseline ({len(base['metrics'])} checks, {baseline_key(args)})")
    return 0


def update_baseline(res, args):
    path = os.path.join(HERE, "baseline.json")
    data = json.load(open(path)) if os.path.isfile(path) else {}
    data[baseline_key(args)] = {
        "recorded": time.strftime("%Y-%m-%d"),
        "engine": res["meta"]["engine"],
        "adapter": res["meta"].get("adapter", ""),
        "metrics": collect_checkable(res),
    }
    json.dump(data, open(path, "w"), indent=1, sort_keys=True)
    print(f"baseline written for {baseline_key(args)}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--renderer", default="forward_plus", choices=["forward_plus", "mobile", "gl_compatibility"])
    ap.add_argument("--web", action="store_true", help="export for the web and run in headed Chrome on the real GPU")
    ap.add_argument("--runs", type=int, default=1, help="separate processes to run and pool")
    ap.add_argument("--frames", type=int, default=240)
    ap.add_argument("--warmup", type=int, default=40)
    ap.add_argument("--rounds", type=int, default=3, help="builds per side per screen; the order flips every round")
    ap.add_argument("--clicks", type=int, default=20)
    ap.add_argument("--only", default="", help="screens, comma separated")
    ap.add_argument("--shots", default="", help="also save a PNG of each screen and version into this folder")
    ap.add_argument(
        "--out", default="", help="where to write results.json and results.md (default: the scratch folder)"
    )
    ap.add_argument(
        "--editor", default=os.environ.get("EDITOR_BIN", os.path.join(ROOT, "bin", "godot.linuxbsd.editor.x86_64"))
    )
    ap.add_argument("--template", default=os.environ.get("TEMPLATE_ZIP", ""))
    ap.add_argument("--pb", default=os.environ.get("PB", "/media/media-server-storage/servers/project-boards/bin/pb"))
    ap.add_argument("--no-xvfb", action="store_true", help="use the current display (the machine's own)")
    ap.add_argument("--check", action="store_true", help="fail when HtmlView regressed against baseline.json")
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument(
        "--tolerance", type=float, default=0.30, help="--check: allowed growth of an HtmlView/Control timing ratio"
    )
    ap.add_argument(
        "--count-tolerance", type=float, default=0.05, help="--check: allowed growth of a count or a memory figure"
    )
    ap.add_argument("--from-json", default="", help="skip running: use this results.json (for --check and the table)")
    args = ap.parse_args()

    work = os.environ.get("SCRATCH") or tempfile.mkdtemp(prefix="bench_vs_control_")
    os.makedirs(work, exist_ok=True)
    out = args.out or work
    os.makedirs(out, exist_ok=True)
    if args.from_json:
        res = json.load(open(args.from_json))
    else:
        if not os.path.isfile(args.editor):
            log(f"no editor at {args.editor}")
            return 2
        proj = prepare_project(work)
        sh(
            [args.editor, "--headless", "--path", proj, "--import"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        runs = []
        loads = [machine_load()]
        for i in range(args.runs):
            log(f"run {i + 1}/{args.runs} ({'web' if args.web else 'native'}, {args.renderer}); load {loads[-1]}")
            runs.append((run_web if args.web else run_native)(args, work, proj, i))
            loads.append(machine_load())
        res = combine(runs)
        res["meta"]["machine_load"] = loads
        json.dump(res, open(os.path.join(out, "results.json"), "w"), indent=1)
    note = ""
    if "machine_load" in res["meta"]:
        l0, l1 = res["meta"]["machine_load"][0], res["meta"]["machine_load"][-1]
        note = f"Machine load (shared: other builds may run): 1-minute load average {l0['loadavg'][0]} before, {l1['loadavg'][0]} after, on {l0['cpus']} CPUs; scons processes running: {l0['scons_processes']} before, {l1['scons_processes']} after."
    write_markdown(res, os.path.join(out, "results.md"), note)
    print(open(os.path.join(out, "results.md")).read())
    print(f"results in {out}")
    if args.update_baseline:
        update_baseline(res, args)
    if args.check:
        return check(res, args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
