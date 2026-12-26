#!/usr/bin/env python3
"""Compares two result.json files of the fixture: the probes read from cascade 0 and the lit pixels of the consume runs.

    parity.py <reference result.json> <result.json> [--what LABEL]

A run the reference has probes for and the other lacks them in fails: GI that did not run there is not parity.
"""

import argparse
import json
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("reference")
    ap.add_argument("result")
    ap.add_argument("--what", default="against the reference")
    args = ap.parse_args()
    ref, res = (json.load(open(p)) for p in (args.reference, args.result))
    worst = total = 0.0
    n = missing = 0
    worst_px = 0.0
    npx = 0
    for run, want in ref.items():
        if run.startswith("_"):
            continue
        got = res.get(run, {})
        # The colour runs (HDR 2D, task 920) must have light in them, or they compare nothing.
        if run.endswith("color") and want.get("samples") and max(max(a[2:5]) for a in want["samples"]) < 0.01:
            missing += 1
            continue
        if want.get("samples"):
            if len(got.get("samples", [])) != len(want["samples"]):
                missing += 1
                continue
            for a, b in zip(want["samples"], got["samples"]):
                for c in (2, 3, 4):
                    if abs(a[c]) > 1e-3:
                        d = abs(a[c] - b[c]) / abs(a[c])
                        total += d
                        n += 1
                        worst = max(worst, d)
        if run.startswith("consume_"):
            for (a, _), (b, _) in zip(want.get("pixels", []), got.get("pixels", [])):
                for c in (2, 3, 4):
                    worst_px = max(worst_px, abs(a[c] - b[c]))
                    npx += 1
    mean = total / max(n, 1)
    ok = n > 0 and missing == 0 and mean <= 0.03
    print(
        f"{'PASS' if ok else 'FAIL'} {args.what}: {n} probe channels, {missing} runs without probes, mean difference "
        f"{mean * 100:.2f} %, largest {worst * 100:.1f} % (limit 3 % on the mean)"
    )
    ok_px = npx > 0 and worst_px <= 3.0 / 255.0
    print(
        f"{'PASS' if ok_px else 'FAIL'} {args.what}, pixels: {npx} channels of the consume receivers, largest difference "
        f"{worst_px * 255:.1f} of 255 (limit 3)"
    )
    return 0 if ok and ok_px else 1


if __name__ == "__main__":
    sys.exit(main())
