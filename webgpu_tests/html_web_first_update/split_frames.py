# ruff: noqa: UP031
"""split_frames.py <prof.json>...: splits the frames after Bench._ready of CPU profiles from trace_full.sh by category.

A = the rest of the frame that holds _ready (a scene built in _ready updates there), B1 = the first frame after it, B2..B12 = the next eleven.
Categories are matched leaf first (CATS below). Medians over the profiles; the V8 lazy compile (Liftoff) of each window comes from the .log beside
each profile and is inside the category times, not on top of them. TOPN=<n> lists more self-time functions, INCL=<n> the inclusive ones.
"""

import collections
import datetime
import json
import os
import re
import statistics
import sys

CATS = [  # (category, regex), leaf-first: the first stack frame from the leaf that matches decides
    ("V8 / native (program)", r"^\(program\)$"),
    ("GC", r"^\(garbage collector\)$"),
    ("idle", r"^\(idle\)$"),
    (
        "glyph raster (msdfgen, FreeType)",
        r"^(bool |void )?(msdfgen::|FT_|ft_|TextServerAdvanced::_generateMTSDF|TextServerAdvanced::_ensure_glyph|TextServerAdvanced::_font_draw_glyph|TextServerAdvanced::font_draw_glyph|TextServerAdvanced::_font_get_glyph|TextServerAdvanced::_font_render|Image::|tt_|cff_|af_|ps_|sfnt_|psh|FreeType|FT\w)",
    ),
    (
        "font load",
        r"(FontFile::|duplicate_font_file|FontResolver|TextServerAdvanced::_create_font|TextServerAdvanced::_font_set_data|TextServerAdvanced::_font_set_face|TextServerAdvanced::_font_|FontVariation|load_msdf|hb_face|hb_font|hb_blob|hb_ot_font|_load_fallback|get_fallback|load_font)",
    ),
    (
        "text shaping",
        r"(^hb_|^OT::|^_hb|TextServerAdvanced::_shape|TextServerAdvanced::_shaped_text|TextServerAdvanced::shaped_text|TextServerAdvanced::_invalidate|TextServerAdvanced::_bidi|::shape\(\)|TextServer::|TextParagraph|TextLine|icu|ubidi|u_|ubrk|uscript|ushape|_ZN4icu)",
    ),
    (
        "html parse (lexbor, DOM)",
        r"(^lxb|^lexbor|HtmlParser|HtmlUI::Dom::|HtmlDom|html_parse|parse_html|HtmlUI::.*Dom)",
    ),
    (
        "css parse",
        r"(CssParser|css_parse|selector_parse|parse_declaration|CssTokenizer|css_tokenize|parse_stylesheet|parse_rule|SelectorParser|css_expand_shorthand|parse_css)",
    ),
    (
        "style (cascade, computed)",
        r"(StyleEngine|compute_style|css_styles_equal|css_diff_styles|css_apply|css_inherit|selector_match|Selector|StyleResult|ComputedStyle|css_ascii_eq|cascade|expand_declaration)",
    ),
    (
        "layout",
        r"(LayoutEngine|FlowCtx|InlineBuilder|layout_|LayoutTree|BoxTree|box_tree|FlexLayout|GridLayout|MulticolState|ParagraphCache|inline_layout|AnchorLayout)",
    ),
    ("display list build", r"(build_display_list|HtmlUI::Builder|display_list|DisplayList)"),
    ("paint (CanvasPainter, canvas item recording)", r"(CanvasPainter|HtmlUI::.*paint|HtmlUI::Painter|msdf_twin)"),
    (
        "canvas render (RendererCanvas*)",
        r"(RendererCanvasCull|RendererCanvasRender|RendererViewport|RendererCompositor|CanvasShaderData|RendererRD::|RendererSceneCull|RendererSceneRender|RenderForwardClustered|RenderSceneBuffers)",
    ),
    (
        "shader load (ShaderRD cache, first canvas material)",
        r"(ShaderRD|CanvasShaderData|shader_set_code|get_shared_shader_rid|wgsl_text_scan|ShaderBake|MaterialStorage|material_set_param|shader_)",
    ),
    (
        "WebGPU / RenderingDevice (queue, buffers, pipelines)",
        r"(RenderingDevice|wgpu|_wgpu|ProcessCommands|wasm-to-js|writeBuffer|ShaderRD|wgsl|ShaderBake|RDShader|spirv|MultiUmaBuffer)",
    ),
    ("HtmlView / html_ui view glue (HtmlView::, push, scene)", r"(^HtmlView::|HtmlScreenStack|HtmlComponent)"),
    ("GDScript (kit/game scripts)", r"^(GDScript|Callable|Variant::)"),
]

CC = [(c, re.compile(r)) for c, r in CATS]


def run(path, nfr=12):
    p = json.load(open(path))
    nodes = {n["id"]: n for n in p["nodes"]}
    par = {}
    for n in p["nodes"]:
        for c in n.get("children", []):
            par[c] = n["id"]

    def nm(i):
        return nodes[i]["callFrame"]["functionName"] or "(anon)"

    cache = {}

    def cat(i):
        n = nm(i)
        if n in cache:
            return cache[n]
        for c, r in CC:
            if r.search(n):
                cache[n] = c
                return c
        cache[n] = None
        return None

    def leaf_cat(i):
        j = i
        while j is not None:
            c = cat(j)
            if c:
                return c
            j = par.get(j)
        return "other"

    T = []
    t = 0
    for dt in p["timeDeltas"]:
        t += dt
        T.append(t / 1000)
    ancestors_cache = {}

    def ancestors(i):
        if i in ancestors_cache:
            return ancestors_cache[i]
        r = []
        j = i
        while j is not None:
            r.append(j)
            j = par.get(j)
        ancestors_cache[i] = r
        return r

    fr_c = {}

    def frame_of(i):
        if i in fr_c:
            return fr_c[i]
        v = None
        for j in ancestors(i):
            n = nm(j)
            if n.startswith("__frame"):
                v = int(n[7:])
                break
        fr_c[i] = v
        return v

    boot_t = None
    bf = None
    for s_, tt in zip(p["samples"], T):
        if any(nm(j) == "__bootmarker" for j in ancestors(s_)):
            boot_t = tt
            bf = frame_of(s_)
            break
    if boot_t is None:
        return None
    if bf is None:
        for s_, tt in zip(p["samples"], T):
            if tt >= boot_t and frame_of(s_) is not None:
                bf = frame_of(s_)
                break
    iv = {}
    for k, s_ in enumerate(p["samples"]):
        f = frame_of(s_)
        if f is None:
            continue
        a, b = iv.get(f, (T[k], T[k]))
        iv[f] = (min(a, T[k]), max(b, T[k]))
    GI = [("A", boot_t, iv[bf][1])] + [
        ("B%d" % i, iv[bf + i][0], iv[bf + i][1]) for i in range(1, nfr + 1) if bf + i in iv
    ]
    groups = collections.defaultdict(lambda: collections.defaultdict(float))
    selfc = collections.defaultdict(collections.Counter)
    inc = collections.defaultdict(collections.Counter)
    for k, s_ in enumerate(p["samples"]):
        dt = p["timeDeltas"][k] / 1000
        tt = T[k]
        f = frame_of(s_)
        g = None
        if f is not None:
            if f == bf:
                g = "A" if tt >= boot_t else None
            elif bf < f <= bf + nfr:
                g = "B%d" % (f - bf)
        else:
            for gn, a, b in GI:
                if a <= tt <= b:
                    g = gn
                    break
        if g is None:
            continue
        c = leaf_cat(s_)
        groups[g][c] += dt
        if nm(s_) != "(idle)":
            selfc[g][nm(s_)] += dt
        seen = set()
        for j in ancestors(s_):
            n = nm(j)
            if n not in seen:
                seen.add(n)
                inc[g][n] += dt
    # compile
    comp_by = {}
    logf = path[:-5] + ".log"
    if os.path.exists(logf):

        def ts(x):
            return (
                datetime.datetime
                .strptime(x[:23], "%Y-%m-%dT%H:%M:%S.%f")
                .replace(tzinfo=datetime.timezone.utc)
                .timestamp()
                * 1000
            )

        marks = {}
        booted = None
        comp = []
        for ln in open(logf, errors="replace"):
            m = re.search(r"MARKF (\d+) ([\d.]+) __frame(\d+)", ln)
            if m:
                marks[int(m.group(3))] = (float(m.group(1)), float(m.group(2)))
                continue
            m = re.search(r"BOOTED (\d+)", ln)
            if m:
                booted = float(m.group(1))
                continue
            m = re.search(
                r"^(\S+Z) pw:browser \[pid=\d+\]\[out\] Compiled function (\S+)#(\d+) using (\w+), took (\d+) .s and (\d+) bytes; bodysize (\d+)",
                ln,
            )
            if m:
                comp.append((ts(m.group(1)), m.group(2), int(m.group(3)), m.group(4), int(m.group(5)), int(m.group(7))))
        wins = [("A", booted, marks[bf][0] + marks[bf][1])] + [
            ("B%d" % i, marks[bf + i][0], marks[bf + i][0] + marks[bf + i][1])
            for i in range(1, nfr + 1)
            if bf + i in marks
        ]
        for g, a, b in wins:
            w = [c for c in comp if a - 5 <= c[0] <= b + 15 and c[3] == "Liftoff"]
            comp_by[g] = (sum(c[4] for c in w) / 1000, sum(c[5] for c in w) / 1024, len(w))
    return groups, comp_by, selfc, inc


def merge(groups, which):
    d = collections.defaultdict(float)
    for g, v in groups.items():
        if which(g):
            for c, x in v.items():
                d[c] += x
    return d


if __name__ == "__main__":
    files = sys.argv[1:]
    runs = [r for r in (run(f) for f in files) if r]
    print(len(runs), "runs")
    sets = [
        ("A (boot frame after _ready)", lambda g: g == "A"),
        ("B1 (first frame)", lambda g: g == "B1"),
        ("B2..B12", lambda g: g.startswith("B") and g != "B1"),
    ]
    allc = [c for c, _ in CATS] + ["other"]
    tab = {}
    for name, w in sets:
        cols = [merge(r[0], w) for r in runs]
        tab[name] = {c: statistics.median([d.get(c, 0) for d in cols]) for c in allc}
    print("%-52s" % "category (ms, median of runs)", *["%14s" % n[:14] for n, _ in sets], "%8s" % "sum")
    for c in allc:
        if c in ("idle",):
            continue
        row = [tab[n][c] for n, _ in sets]
        if sum(row) < 0.05:
            continue
        print("%-52s" % c, *[f"{v:14.1f}" for v in row], f"{sum(row):8.1f}")
    tots = [sum(v for c, v in tab[n].items() if c != "idle") for n, _ in sets]
    print("%-52s" % "TOTAL", *[f"{v:14.1f}" for v in tots], f"{sum(tots):8.1f}")
    cm = []
    for name, w in sets:
        vals = []
        for r in runs:
            ms = kb = n = 0
            for g, (a, b, c) in r[1].items():
                if w(g):
                    ms += a
                    kb += b
                    n += c
            vals.append((ms, kb, n))
        cm.append((
            statistics.median(v[0] for v in vals),
            statistics.median(v[1] for v in vals),
            statistics.median(v[2] for v in vals),
        ))
    print("%-52s" % "of which V8 lazy compile ms (inside the above)", *[f"{c[0]:14.1f}" for c in cm])
    print("%-52s" % "  compiled KB / functions", *["%14s" % ("%d/%d" % (c[1], c[2])) for c in cm])
    # top self functions over A+B1..B12 (sum over runs, median approximated by mean)
    tops: collections.Counter[str] = collections.Counter()
    for r in runs:
        for g, c in r[2].items():
            for k, v in c.items():
                tops[k] += v / len(runs)
    print("top self-time functions (mean over runs, all windows):")
    for k, v in tops.most_common(int(os.environ.get("TOPN", "14"))):
        print(f"  {v:6.2f} {k[:120]}")
    if os.environ.get("INCL"):
        incs: collections.Counter[str] = collections.Counter()
        for r in runs:
            for g, c in r[3].items():
                for k, v in c.items():
                    incs[k] += v / len(runs)
        print("top inclusive:")
        for k, v in incs.most_common(int(os.environ["INCL"])):
            print(f"  {v:6.2f} {k[:120]}")
