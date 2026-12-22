#!/usr/bin/env python3
"""Prints a probe result.json (or the GIPROBE_RESULT line of a log) as tables: ms per frame per configuration, then leaks and error.

summarize.py result.json [--budget 2.0]    --budget: the ms a configuration must stay under to be marked FIT
"""

import json
import sys


def load(path):
    text = open(path).read()
    for line in text.splitlines():
        if line.startswith("GIPROBE_RESULT "):
            return json.loads(line[len("GIPROBE_RESULT ") :])
    return json.loads(text)


def main():
    args = sys.argv[1:]
    budget = None
    if "--budget" in args:
        i = args.index("--budget")
        budget = float(args[i + 1])
        del args[i : i + 2]
    r = load(args[0])
    info = r["info"]
    if info.get("adapter"):
        a = info["adapter"]
        print(
            "adapter: {} {} {} ({}), {}".format(
                a.get("vendor"),
                a.get("architecture"),
                a.get("description") or "",
                "fallback" if a.get("isFallbackAdapter") else "real",
                info.get("chrome", ""),
            )
        )
    print(
        "device: {} ({}), {}, reps {}, {} rounds x {} frames".format(
            info["device"],
            info["driver"],
            "web" if info["web"] else "native",
            info["reps"],
            info["rounds"],
            info["meas"],
        )
    )
    timing = r["timing"]
    print(
        "{!s:<19} {!s:<9} {!s:>2} {!s:>3} {!s:>5} {!s:>6} {!s:>4} | {!s:>7} {!s:>7} {!s:>7} | stages (ms): capture [jfa], cascades c(top)..c0, output".format(
            "config", "texture", "C", "fix", "steps", "scene", "mode", "median", "min", "max"
        )
    )
    for cid, t in timing.items():
        if cid == "missing_frames":
            continue
        st = t["stages_ms"]
        casc = [st.get(f"c{c}") for c in range(t["C"] - 1, -1, -1)]
        stages = ""
        if "cap" in st:
            stages = "{:.3f}{} | {} | {:.3f}".format(
                st["cap"],
                (" {:.3f}".format(st["jfa"])) if "jfa" in st else "",
                " ".join(f"{v:.3f}" for v in casc if v is not None),
                st.get("out", float("nan")),
            )
        mark = ""
        if budget is not None:
            mark = " FIT" if t["total_ms"] <= budget else " over"
        print(
            "{!s:<19} {!s:<9} {:2d} {:3d} {:5d} {:6d} {:4d} | {:7.3f} {:7.3f} {:7.3f} | {!s}{!s}".format(
                cid,
                t["size"],
                t["C"],
                t["fix"],
                t["steps"],
                t["scene"],
                t.get("mode", 0),
                t["total_ms"],
                t["min_ms"],
                t["max_ms"],
                stages,
                mark,
            )
        )
    print("frames without timestamps: {}".format(timing.get("missing_frames")))
    q = r.get("quality") or {}
    if q:
        print()
        print(
            "{!s:<19} {!s:>7} {!s:>7} {!s:>7} {!s:>7} {!s:>7} | {!s}".format(
                "config",
                "bias",
                "nrmse",
                "p99over",
                "p01under",
                "leak",
                "emitter slope (cascade / reference), wall shadow (cascade / reference)",
            )
        )
        for cid, v in q.items():
            if "error" in v:
                print("{!s:<19} {!s}".format(cid, v["error"]))
                continue
            extra = ""
            if "slope_cascade" in v:
                extra = "slope {:.2f} / {:.2f}".format(v["slope_cascade"], v["slope_ref"])
            if "wall_leak" in v:
                extra = "shadow {:.4f} / {:.4f}".format(v["wall_shadow_cascade"], v["wall_shadow_ref"])
            leak = v.get("wall_leak")
            print(
                "{!s:<19} {:7.3f} {:7.3f} {:7.3f} {:7.3f} {!s:>7} | {!s}".format(
                    cid,
                    v["bias"],
                    v["nrmse"],
                    v["p99_over"],
                    v["p01_under"],
                    "-" if leak is None else f"{leak:.3f}",
                    extra,
                )
            )


main()
