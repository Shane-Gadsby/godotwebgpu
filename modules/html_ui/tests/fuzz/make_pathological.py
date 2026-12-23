#!/usr/bin/env python3
"""Hand-made worst cases for corpus/regression: deep and wide pages, selector chains, nested blocks. Run once; the files are committed.

python3 modules/html_ui/tests/fuzz/make_pathological.py
"""

import pathlib

out = pathlib.Path(__file__).resolve().parent / "corpus" / "regression"
out.mkdir(parents=True, exist_ok=True)
SEP = b"\x1f"
OPS = bytes([60, 60, 3, 7, 8, 11, 2, 9, 5, 1, 4, 12, 13, 0, 8, 10])  # a viewport, then a spread of edits


def write(name, html="", css="", ops=OPS):
    (out / name).write_bytes(html.encode() + SEP + css.encode() + SEP + ops)


write("deep_divs_3000", "<body>" + "<div>" * 3000 + "text")
write("deep_formatting_2000", "<body>" + "<b><i><u>" * 700 + "text" + "<p>" * 50)
write("deep_flex_600", "<body>" + "<div style='display:flex'>" * 600 + "x", "div{padding:1px}")
write("deep_tables_400", "<body>" + "<table><tr><td>" * 400 + "x")
write("deep_inline_blocks_800", "<body>" + "<span style='display:inline-block'>" * 800 + "x")
write("wide_siblings_6000", "<body>" + "<i>x</i>" * 6000, "i:nth-child(2n+1) + i ~ i{color:red}")
write("many_attributes", "<div " + " ".join(f"a{i}=v{i}" for i in range(1500)) + ">x</div>", "[a1499]{color:red}")
write(
    "descendant_chain_vs_deep_tree",
    "<body>" + "<div>" * 220 + "<i>leaf</i>" + "</div>" * 220,
    "div div div div div div div div div div div div b{color:red} div div div div div div div div i{color:blue}",
)
write("css_nested_blocks_3000", "<p>x</p>", "a{" * 3000 + "color:red;" + "}" * 3000 + "p{width:5px}")
write("css_nested_is_300", "<p>x</p>", ":is(" * 300 + "p" + ")" * 300 + "{color:red}")
write("css_nested_media_500", "<p>x</p>", "@media screen{" * 500 + "p{color:red}" + "}" * 500)
write("css_many_rules_8000", "<p class=c7999>x</p>", "".join(f".c{i}{{color:#{i % 4096:03x}}}" for i in range(8000)))
write(
    "css_huge_numbers",
    "<p style='width:1e777777777px;margin:-1e999999999px;font-size:9e99999px;line-height:1e400'>x</p>",
    "p{padding:123456789012345678901234567890px;flex:1e400 1e-400}",
)
write("css_calc_nest_400", "<p>x</p>", "p{width:" + "calc(" * 400 + "1px" + ")" * 400 + "}")
write("css_var_chain", "<p>x</p>", ":root{--a:var(--b);--b:var(--a);--c:var(--c)} p{width:var(--a);height:var(--c)}")
write(
    "css_animation_storm",
    "<body>" + "<div class=a></div>" * 1500,
    "@keyframes k{from{width:1px;opacity:0}to{width:99px;opacity:1}} .a{animation:k 1s infinite alternate;transition:all 1s}",
    bytes([80, 80]) + bytes([8, 5] * 20),
)
write("font_size_billion", "<p style='font-size:1000000000px'>text</p><p style='font-size:1e30px'>x</p>")
write(
    "grid_huge_tracks",
    "<div class=g><i>a</i><b>b</b></div>",
    ".g{display:grid;grid-template-columns:repeat(99999,1fr);grid-template-rows:repeat(99999,10px)} i{grid-column:1/99999;grid-row:9e9}",
)
write(
    "absolute_cycle",
    "<div class=a><div class=b></div></div>",
    ".a{position:absolute;width:50%;height:calc(100% - 9999px)} .b{position:absolute;left:-9999999px;top:9999999px;width:200%}",
)
# Task 613: one line of CSS that took the game down.
write(
    "css_nth_int_edge",
    "<ul><li>a</li><li>b</li></ul>",
    "li:nth-child(-n-2147483647){color:red} li:nth-last-child(n+2147483647){color:red} li:nth-of-type(99999999999n-99999999999){color:red}",
)
write("grid_line_65536", "<div style='display:grid'><i style='grid-row:65536;grid-column:65536'>x</i><b>y</b></div>")
write(
    "grid_repeat_totals",
    "<div class=g><i>a</i></div>",
    ".g{display:inline-grid;grid-template-columns:" + "repeat(10000,1px) " * 40 + "}",
)
write("table_colspan_totals", "<table><tr>" + "<td colspan=1000>x</td>" * 200 + "</tr></table>")
write(
    "css_paren_nest_30000",
    "<p>x</p>",
    "@media "
    + "(" * 30000
    + "min-width:1px"
    + ")" * 30000
    + "{p{color:red}} @supports "
    + "(" * 30000
    + "display:block"
    + ")" * 30000
    + "{p{width:1px}}",
)
write(
    "css_var_chain_5000",
    "<p>x</p>",
    ":root{" + "".join(f"--a{i}:var(--a{i + 1});" for i in range(5000)) + "--a5000:4px} p{width:var(--a0)}",
)
write(
    "css_var_bomb",
    "<p>x</p>",
    ":root{--l0:1px 1px 1px 1px 1px 1px 1px 1px 1px 1px;"
    + "".join(f"--l{i}:" + " ".join([f"var(--l{i - 1})"] * 10) + ";" for i in range(1, 7))
    + "} p{margin:var(--l6)}",
)
print(f"{len(list(out.iterdir()))} files in {out}")
