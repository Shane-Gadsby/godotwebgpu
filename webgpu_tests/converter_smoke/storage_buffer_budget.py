#!/usr/bin/env python3
"""Storage buffers a fragment stage binds, over every engine variant (webgpu_notes/TASKS.md §4.132, upstream #126326).

    python3 webgpu_tests/converter_smoke/storage_buffer_budget.py <smoke run dir>/wgsl [--max N]

WebGPU counts storage buffers per shader stage against maxStorageBuffersPerShaderStage, which engine.js requests at the
adapter's own maximum (16 on Chrome with an RTX 4080 or a Mali-G615, 64 in Firefox) and which the spec defaults to 8.
Pipeline creation fails outright over it, so a change that adds a storage buffer to a fragment stage (the push constant
emulation buffer, 3/120, is one the moment a fragment shader reads `draw_call`) has to be weighed against it. The
ubershader colour variants already read `draw_call`, so the tightest stage is the lightmap ubershader's 10; fails
above --max (default 10) so a change that raises the maximum is a decision, not an accident.
"""

import argparse
import collections
import re
import sys
from pathlib import Path

STORAGE_RE = re.compile(r"var<storage[^>]*>\s*(\w+)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wgsl_dir")
    ap.add_argument("--max", type=int, default=10)
    args = ap.parse_args()
    files = sorted(Path(args.wgsl_dir).glob("*_frag.wgsl"))
    if not files:
        print(f"FAIL -- no fragment variants in {args.wgsl_dir}")
        return 1
    counts = {f.name: len(STORAGE_RE.findall(f.read_text())) for f in files}
    histogram = collections.Counter(counts.values())
    print("fragment variants by storage buffers bound: " + ", ".join(f"{n}: {c}" for n, c in sorted(histogram.items())))
    worst = max(counts.values())
    names = [n.split(".glsl_")[-1].removesuffix("_frag.wgsl") for n, c in counts.items() if c == worst]
    print(f"tightest: {worst} storage buffers ({len(names)} variants, e.g. {names[0]})")
    if worst > args.max:
        print(f"FAIL -- over the {args.max} --max asks for")
        return 1
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
