#!/usr/bin/env python3
# mypy: ignore-errors
"""mem2.py <dump>: live bytes grouped by the outermost matching phase (first match in ROOTS order)."""

import bisect
import os
import pickle
import re
import sys
from collections import Counter

F = os.path.dirname(os.path.abspath(__file__))
addrs, names = pickle.load(open(F + "/syms.pickle", "rb"))


def short(n):
    n = re.sub(r"\[abi:[^\]]*\]", "", n).replace("(anonymous namespace)::", "").replace("HtmlUI::", "")
    i = n.find("(")
    if i > 0:
        n = n[:i]
    return n[:100]


cache = {}


def sym(x):
    if x in cache:
        return cache[x]
    v = int(x, 16)
    if v > 0x40000000:
        r = "[lib]"
    else:
        i = bisect.bisect_right(addrs, v - 1) - 1
        r = short(names[i]) if i >= 0 else "?"
    cache[x] = r
    return r


ROOTS = [
    "register_sheet",
    "rebuild_index",
    "get_inline_set",
    "StyleEngine::Impl::compute_style",
    "StyleEngine::update",
    "StyleEngine::set_sheets",
    "StyleEngine::StyleEngine",
    "StyleSheetParser",
    "css_parse",
    "LayoutEngine::layout",
    "build_display_list",
    "CanvasPainter",
    "HtmlParser",
    "Dom::",
    "HtmlView::load_html",
    "HtmlView::add_stylesheet",
    "FormControls",
    "HtmlView::_update",
    "ClassDB::creator<HtmlView>",
    "HtmlView::",
    "TextServer",
    "RendererCanvas",
    "RenderingDevice",
    "Control::",
    "Label::",
    "Button::",
    "StyleBox",
    "Theme",
    "Node::",
    "Object::",
    "GDScript",
]
tot = 0
by = Counter()
cnt = Counter()
for line in open(sys.argv[1]):
    if line.startswith("#"):
        continue
    p = line.split()
    size = int(p[0])
    st = [sym(x) for x in p[1:]]
    tot += size
    k = "(other) " + (st[0] if st else "?")
    for r in ROOTS:
        if any(r in f for f in st):
            k = r
            break
    by[k] += size
    cnt[k] += 1
print(f"{sys.argv[1].split('.')[-1]}: live {tot / 1024:.1f} KiB")
for k, v in by.most_common(int(sys.argv[2]) if len(sys.argv) > 2 else 22):
    print(f"{v / 1024:9.1f} KiB {100.0 * v / tot:5.1f}% {cnt[k]:7d}  {k}")
