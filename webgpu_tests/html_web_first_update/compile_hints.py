#!/usr/bin/env python3
"""compile_hints.py: the spike behind board task 792 (V8 compilation hints for the first update's functions).

  compile_hints.py list <min runs> <log>...        function indices the browser compiled after the bench's BOOTED line, in at least <min runs> logs
  compile_hints.py inject <in.wasm> <list.json> <out.wasm> [code|elem]
                                                   writes the custom section metadata.code.compilation_priority (compilation priority 0) for those
                                                   functions in front of the code section

The logs are the ones trace_full.sh writes (--trace-wasm-compilation-times). A function number there is an index in the function index space
(imports first), which is the index the section takes. Chrome 159 reads the section only with --js-flags=--wasm-compilation-hints (off by default).
V8's layout, found by trying (the proposal text and V8's decoder differ from a branch-hints-like layout): section = count, then per function
funcidx, byte offset (always 0), hint length, hint bytes (compilation priority, optionally optimization priority). No per-function vector.
"""

import collections
import json
import re
import sys


def leb(n):
    o = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            o.append(b | 0x80)
        else:
            o.append(b)
            return bytes(o)


def rleb(d, i):
    r = s = 0
    while True:
        b = d[i]
        i += 1
        r |= (b & 0x7F) << s
        s += 7
        if not b & 0x80:
            return r, i


def listing(minruns, logs):
    cnt = collections.Counter()
    for f in logs:
        seen = set()
        after = False
        for ln in open(f, errors="replace"):
            if "BOOTED " in ln:
                after = True
            elif after:
                m = re.search(r"Compiled function 0x[0-9a-f]+#(\d+) using Liftoff", ln)
                if m:
                    seen.add(int(m.group(1)))
        cnt.update(seen)
    return sorted(i for i, c in cnt.items() if c >= minruns)


def inject(src, lst, dst, optprio=None, before="code"):
    d = open(src, "rb").read()
    i = 8
    while True:
        sid = d[i]
        sz, j = rleb(d, i + 1)
        if sid == (10 if before == "code" else 9):
            break
        i = j + sz
    val = leb(0) + (leb(optprio) if optprio is not None else b"")
    body = leb(len(lst)) + b"".join(leb(f) + leb(0) + leb(len(val)) + val for f in lst)
    name = b"metadata.code.compilation_priority"
    content = leb(len(name)) + name + body
    sec = bytes([0]) + leb(len(content)) + content
    open(dst, "wb").write(d[:i] + sec + d[i:])
    return len(sec)


if __name__ == "__main__":
    a = sys.argv
    if a[1] == "list":
        r = listing(int(a[2]), a[3:])
        print(json.dumps(r))
    elif a[1] == "inject":
        n = inject(a[2], json.load(open(a[3])), a[4], None, a[5] if len(a) > 5 else "code")
        print("section bytes", n)
