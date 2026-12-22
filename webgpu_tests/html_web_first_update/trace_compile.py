import collections
import datetime
import json
import os
import re
import sys

log = sys.argv[1]

sizes = json.load(open(os.environ["SIZES"]))  # wasmsizes.py output run through c++filt (see README)
NIMP = int(os.environ.get("NIMP", "369"))


def name(idx):
    k = idx - NIMP
    return sizes[k][1] if 0 <= k < len(sizes) else f"import{idx}"


def ts(s):
    return (
        datetime.datetime.strptime(s[:23], "%Y-%m-%dT%H:%M:%S.%f").replace(tzinfo=datetime.timezone.utc).timestamp()
        * 1000
    )


marks = []
comp = []
for ln in open(log, errors="replace"):
    m = re.search(r"(\S+Z) pw:browser .*MARKF (\d+) ([\d.]+)", ln)
    if m:
        marks.append((float(m.group(2)), float(m.group(3))))
        continue
    m = re.search(
        r"(\S+Z) pw:browser \[pid=\d+\]\[out\] Compiled function \S+#(\d+) using (\w+), took (\d+) .s and (\d+) bytes; bodysize (\d+) codesize (\d+)",
        ln,
    )
    if m:
        comp.append((ts(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4)), int(m.group(6)), int(m.group(7))))
print("marks", marks)
# use frames: each mark start a (wall ms), d. Compile lines timestamps are arrival times; window = [a-5, a+d+25]
tot = 0
for a, d in marks:
    w = [c for c in comp if a - 10 <= c[0] <= a + d + 30 and c[2] == "Liftoff"]
    t = sum(c[3] for c in w) / 1000
    by = sum(c[4] for c in w)
    print(f"frame start {a % 100000:.0f} d={d:.1f} : {len(w)} Liftoff funcs, {t:.1f} ms compile, {by // 1024} KB body")
    if d > 20 or True:
        if d > 12:
            for c in sorted(w, key=lambda c: -c[3])[:25]:
                print(f"   {c[3]:6d} us body {c[4]:6d}  {name(c[1])[:110]}")
            # group by class
            g: collections.Counter[str] = collections.Counter()
            for c in w:
                g[re.sub(r"[(<].*", "", name(c[1]))[:60]] += c[3]

# group report for the Nth frame (argument 2)
if len(sys.argv) > 2:
    k = int(sys.argv[2])
    a, d = marks[k]
    w = [c for c in comp if a - 10 <= c[0] <= a + d + 30 and c[2] == "Liftoff"]
    g = collections.Counter()
    gb: collections.Counter[str] = collections.Counter()
    gn: collections.Counter[str] = collections.Counter()

    def grp(n):
        if n.startswith("HtmlUI") or n.startswith("Html") or "HtmlUI" in n[:60]:
            return "html_ui"
        if n.startswith("lxb") or n.startswith("lexbor"):
            return "lexbor"
        if n.startswith("hb_") or n.startswith("OT::") or n.startswith("_hb"):
            return "harfbuzz"
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)::", n)
        return m.group(1) if m else re.sub(r"[(<].*", "", n)[:40]

    for c in w:
        n = name(c[1])
        x = grp(n)
        g[x] += c[3]
        gb[x] += c[4]
        gn[x] += 1
    print("--- groups, frame", k)
    for x, v in g.most_common(25):
        print(f"{v / 1000:8.1f} ms {gb[x] // 1024:7d} KB {gn[x]:5d} f  {x}")
