"""compile_kb.py <prof folder> <tag>: the WebAssembly bytes Chrome compiled in the longest frame after Bench._ready (the first HtmlView
update), from profrun.mjs logs (its __boot writes a BOOTED line) made with --trace-wasm-compilation-times."""

import datetime
import glob
import re
import sys


def ts(s):
    return (
        datetime.datetime.strptime(s[:23], "%Y-%m-%dT%H:%M:%S.%f").replace(tzinfo=datetime.timezone.utc).timestamp()
        * 1000
    )


def parse(log):
    boot = None
    comp = []
    marks = []
    for ln in open(log, errors="replace"):
        m = re.search(r'"BOOTED (\d+)"', ln)
        if m:
            boot = float(m.group(1))
            continue
        m = re.search(r"(\S+Z) pw:browser .*MARKF (\d+) ([\d.]+)", ln)
        if m:
            marks.append((float(m.group(2)), float(m.group(3))))
            continue
        m = re.search(
            r"(\S+Z) pw:browser .*Compiled function \S+#(\d+) using (\w+), took (\d+) .s and (\d+) bytes; bodysize (\d+) codesize (\d+)",
            ln,
        )
        if m:
            comp.append((ts(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4)), int(m.group(6))))
    return boot, marks, comp


rows: dict[str, list[tuple[int, float, int, int]]] = {}
for f in sorted(glob.glob(sys.argv[1] + "/" + sys.argv[2] + "-*.log")):
    name = f.split("/")[-1][len(sys.argv[2]) + 1 :].rsplit("-", 1)[0]
    boot, marks, comp = parse(f)
    if boot is None:
        continue
    fr = [(a, d) for a, d in marks if a >= boot - 5]
    if not fr:
        continue
    a, d = max(fr, key=lambda x: x[1])  # the first HtmlView frame: the longest after boot
    w = [c for c in comp if a - 10 <= c[0] <= a + d + 30 and c[2] == "Liftoff"]
    allpost = [c for c in comp if boot - 2 <= c[0] <= boot + 1500 and c[2] == "Liftoff"]
    rows.setdefault(name, []).append((
        sum(c[4] for c in w) // 1024,
        d,
        round(a - boot),
        sum(c[4] for c in allpost) // 1024,
    ))
for n, v in rows.items():
    print(
        f"{n:14s} first-HtmlView-frame KB {[x[0] for x in v]}  ms {[x[1] for x in v]}  at+{[x[2] for x in v]}  KB-all-after-boot {[x[3] for x in v]}"
    )
