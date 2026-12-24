#!/usr/bin/env python3
"""calls_summary.py <result.json>... [--budget-kb N]: the WebGPU calls of the frames after _ready (webcalls.mjs), per frame.

Frame 0 is the rest of _ready, frame 1 the first draw, 2 and 3+ the next ones (3+ summed). Columns: calls, bytes written
(writeBuffer + writeTexture) or created (createBuffer), JS time inside the calls (a wrapped run: read it as a ratio).
--budget-kb N exits 1 when the first draw (frame 1) writes more than N KB through queue.writeBuffer: the test of task 793
(the first draw used to write every staged byte twice).
"""

import collections
import json
import sys

args = sys.argv[1:]
budget = None
if "--budget-kb" in args:
    idx = args.index("--budget-kb")
    budget = float(args[idx + 1])
    del args[idx : idx + 2]
rc = 0
for path in args:
    ev = json.load(open(path))["ev"]
    by: dict[tuple[int, str], list[float]] = collections.defaultdict(lambda: [0, 0, 0.0])
    for e in ev:
        if e["n"] in ("BOOT", "RAF_START", "RAF_END"):
            continue
        f = -1 if e["f"] is None else min(e["f"], 3)
        info = e.get("i") or {}
        b = by[(f, e["n"])]
        b[0] += 1
        b[1] += (
            info.get("bytes", 0)
            if e["n"] in ("writeBuffer", "writeTexture")
            else (info.get("size", 0) if e["n"] == "createBuffer" else 0)
        )
        b[2] += e["d"]
    print(path)
    for k in sorted(by):
        if k[1] in (
            "writeBuffer",
            "writeTexture",
            "createBuffer",
            "createShaderModule",
            "createRenderPipeline",
            "createComputePipeline",
            "createTexture",
            "submit",
        ):
            print(f"  frame {k[0]:2d} {k[1]:<22} {int(by[k][0]):4d} calls {int(by[k][1]):9d} bytes {by[k][2]:7.2f} ms")
    kb = by[(1, "writeBuffer")][1] / 1024.0
    if budget is not None:
        ok = kb <= budget
        print("  first draw writeBuffer {:.0f} KB, budget {:.0f} KB: {}".format(kb, budget, "PASS" if ok else "FAIL"))
        rc |= 0 if ok else 1
sys.exit(rc)
