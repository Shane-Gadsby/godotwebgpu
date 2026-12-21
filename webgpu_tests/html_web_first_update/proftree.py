import json
import sys

p = json.load(open(sys.argv[1]))
root = sys.argv[2]
depth = int(sys.argv[3])
thr = float(sys.argv[4])
nodes = {n["id"]: n for n in p["nodes"]}
t = {n: 0.0 for n in nodes}
for s, dt in zip(p["samples"], p["timeDeltas"]):
    t[s] += dt / 1000.0
incl: dict[int, int] = {}


def calc(i):
    v = t[i] + sum(calc(c) for c in nodes[i].get("children", []))
    incl[i] = v
    return v


calc(p["nodes"][0]["id"])


def nm(i):
    return nodes[i]["callFrame"]["functionName"] or "(anon)"


def find(i, acc):
    if nm(i).startswith(root):
        acc.append(i)
    else:
        for c in nodes[i].get("children", []):
            find(c, acc)


acc: list[int] = []
find(p["nodes"][0]["id"], acc)


# merge same-name children across all roots
def merged(ids):
    m = {}
    for i in ids:
        for c in nodes[i].get("children", []):
            m.setdefault(nm(c), []).append(c)
    return m


def show(ids, d, ind):
    m = merged(ids)
    items = sorted(((sum(incl[i] for i in v), k, v) for k, v in m.items()), reverse=True)
    for v, k, ln in items:
        if v < thr:
            break
        selfv = sum(t[i] for i in ln)
        print("{}{:7.1f} (self {:5.1f}) {}".format("  " * ind, v, selfv, k[:110]))
        if d > 1:
            show(ln, d - 1, ind + 1)


print("root", root, sum(incl[i] for i in acc))
show(acc, depth, 0)
