import json
import sys

d = open(sys.argv[1], "rb").read()


def leb(i):
    r = 0
    s = 0
    while True:
        b = d[i]
        i += 1
        r |= (b & 0x7F) << s
        s += 7
        if not b & 0x80:
            return r, i


i = 8
secs: dict[int, list[tuple[int, int]]] = {}
while i < len(d):
    sid = d[i]
    i += 1
    sz, i = leb(i)
    secs.setdefault(sid, []).append((i, sz))
    i += sz
# imports count (functions)
nimp = 0
for s, sz in secs.get(2, []):
    j = s
    n, j = leb(j)
    for _ in range(n):
        ln, j = leb(j)
        j += ln
        ln, j = leb(j)
        j += ln
        k = d[j]
        j += 1
        if k == 0:
            nimp += 1
            _, j = leb(j)
        elif k == 1:
            j += 1
            f = d[j]
            j += 1
            _, j = leb(j)
        elif k == 2:
            f = d[j]
            j += 1
            _, j = leb(j)
        elif k == 3:
            j += 2
        else:
            _, j = leb(j)
        if k == 1 or k == 2:
            if f & 1:
                _, j = leb(j)
# code section
s, sz = secs[10][0]
j = s
n, j = leb(j)
sizes = []
for _ in range(n):
    ln, j = leb(j)
    sizes.append(ln)
    j += ln
# names
names = {}
for s, sz in secs.get(0, []):
    j = s
    ln, j = leb(j)
    if d[j : j + ln] != b"name":
        continue
    j += ln
    end = s + sz
    while j < end:
        sub = d[j]
        j += 1
        ss, j = leb(j)
        e = j + ss
        if sub == 1:
            c, j = leb(j)
            for _ in range(c):
                idx, j = leb(j)
                ln, j = leb(j)
                names[idx] = d[j : j + ln].decode("utf8", "replace")
                j += ln
        j = e
print("funcs", n, "imports", nimp, "named", len(names), file=sys.stderr)
out = [(sizes[k], names.get(nimp + k, f"f{nimp + k}")) for k in range(n)]
json.dump(out, open(sys.argv[2], "w"))
