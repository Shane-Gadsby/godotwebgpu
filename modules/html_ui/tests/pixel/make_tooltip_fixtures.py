"""Writes the tooltip tail fixtures (fixtures/tooltip_tail_*.html) and the Chrome twins of the ones Chrome cannot do on its own
(fixtures/chrome_twins/<name>.html). Run it after changing the CSS below; the output is committed.

A tooltip is an absolutely positioned box with `container-type: anchored`, placed over a button (#b) by position-area and the
try fallbacks flip-block, right, left. Its tail is the ::after turned 45 degrees (the same CSS as the context menu example's
theme.css). Chrome 159 has `@container anchored(fallback: ...)`, which is how the tail follows a flip there, and
no way to aim a pseudo-element at the anchor, so `anchor(center, 50%)` falls back to the middle of the tooltip:
  - for a tooltip centred on its anchor (above, below, beside) that is the same place, and Chrome's shot is the reference as it is;
  - for a tooltip shifted along the edge, the Chrome twin writes the offset out as a length (the anchor's middle in the tooltip's
    own coordinates), which is what `anchor(center)` is, so the twin is a picture of what the engine must draw.
The engine matches both `anchored(fallback: ...)` and `anchored(-godot-side: ...)`; the pairs below set the same declarations.

Corner placements (`tooltip_tail_corner_*`, task 241): the tooltip sits diagonally from the anchor (`position-area: top left`...). The engine puts
the tail on the edge the tooltip is nearer to the anchor on (the vertical one on a tie) and `anchor(center)` is outside that edge, so the clamp
holds the tail at the corner end of it. Chrome has no such query, so its twin states the edge outright.

Vertical writing modes (`tooltip_tail_vertical_*`): the page is `writing-mode: vertical-rl` and the engine's recipe is written in logical terms
(`-godot-side: block-start | block-end | inline-start | inline-end`, `inset-block-*`, `inset-inline-*`, the tail centred by negative margins
instead of a translate, so one recipe serves every writing mode). Chrome's twin writes the physical edge, which is the picture to match."""

import os

HERE = os.path.dirname(os.path.abspath(__file__))

CSS = """html{overflow:hidden;background:#eef0f6}
body{margin:0}
#b{position:absolute;box-sizing:border-box;background:#9fb2ff;border:2px solid #5468d4;border-radius:6px;anchor-name:--b}
.tip{--tail:12px;--radius:8px;--fill:#1d2230;--line:#7480ad;position:absolute;box-sizing:border-box;inset:auto;margin:12px;
	position-anchor:--b;position-area:top;position-try-fallbacks:flip-block,right,left;container-type:anchored;
	border:1px solid var(--line);border-radius:var(--radius);background:var(--fill);filter:drop-shadow(0 4px 6px rgba(0,0,0,.4))}
.tip::after{content:"";position:absolute;box-sizing:border-box;width:var(--tail);height:var(--tail);background:var(--fill);
	border:1px solid var(--line);border-color:transparent var(--line) var(--line) transparent;
	left:clamp(calc(var(--radius) + var(--tail)),anchor(center, 50%),calc(100% - var(--radius) - var(--tail)));top:calc(100% + 0.5px);
	transform:translate(-50%,-50%) rotate(45deg)}
@container anchored(fallback: flip-block){.tip::after{top:-0.5px;border-color:var(--line) transparent transparent var(--line)}}
@container anchored(-godot-side: bottom){.tip::after{top:-0.5px;border-color:var(--line) transparent transparent var(--line)}}
@container anchored(fallback: right){.tip::after{left:-0.5px;top:clamp(calc(var(--radius) + var(--tail)),anchor(center, 50%),calc(100% - var(--radius) - var(--tail)));border-color:transparent transparent var(--line) var(--line)}}
@container anchored(-godot-side: right){.tip::after{left:-0.5px;top:clamp(calc(var(--radius) + var(--tail)),anchor(center, 50%),calc(100% - var(--radius) - var(--tail)));border-color:transparent transparent var(--line) var(--line)}}
@container anchored(fallback: left){.tip::after{left:calc(100% + 0.5px);top:clamp(calc(var(--radius) + var(--tail)),anchor(center, 50%),calc(100% - var(--radius) - var(--tail)));border-color:var(--line) var(--line) transparent transparent}}
@container anchored(-godot-side: left){.tip::after{left:calc(100% + 0.5px);top:clamp(calc(var(--radius) + var(--tail)),anchor(center, 50%),calc(100% - var(--radius) - var(--tail)));border-color:var(--line) var(--line) transparent transparent}}
"""

# name: (button rect, tooltip size, literal tail offset for the Chrome twin or None when Chrome gets the same page)
FIXTURES = {
    "tooltip_tail_above": ((140, 150, 120, 30), (120, 40), None),
    "tooltip_tail_below": ((140, 20, 120, 30), (120, 40), None),
    "tooltip_tail_beside_right": ((20, 40, 60, 220), (120, 40), None),
    "tooltip_tail_beside_left": ((320, 40, 60, 220), (120, 40), None),
    "tooltip_tail_shifted_left": ((20, 150, 80, 30), (160, 40), 48),
    "tooltip_tail_shifted_below": ((20, 20, 80, 30), (160, 40), 48),
    "tooltip_tail_shifted_right": ((300, 150, 80, 30), (160, 40), 112),
    "tooltip_tail_shifted_beside": ((20, 150, 60, 140), (120, 220), 152),
}


# The tail's declarations for a tooltip that is on `side` of its anchor (the edge it sits on is the opposite one), the anchor's middle along
# that edge written as `at` (anchor(center, 50%) or a literal length).
def tail_physical(side, at):
    clamp = f"clamp(calc(var(--radius) + var(--tail)),{at},calc(100% - var(--radius) - var(--tail)))"
    if side == "top":
        return f"left:{clamp};top:calc(100% + 0.5px);border-color:transparent var(--line) var(--line) transparent"
    if side == "bottom":
        return f"left:{clamp};top:-0.5px;border-color:var(--line) transparent transparent var(--line)"
    if side == "left":
        return f"left:calc(100% + 0.5px);top:{clamp};border-color:var(--line) var(--line) transparent transparent"
    return f"left:-0.5px;top:{clamp};border-color:transparent transparent var(--line) var(--line)"


# The same in logical terms for `writing-mode: vertical-rl` (block-start is the right, inline-start the top). The tail is centred on the
# point the insets name with negative margins, which is the same whichever side the inset counts from.
def logical_css(at):
    clamp = f"clamp(calc(var(--radius) + var(--tail)),{at},calc(100% - var(--radius) - var(--tail)))"
    # Physical colours per logical side of vertical-rl: block-start = right, block-end = left, inline-start = top, inline-end = bottom.
    colours = {
        "block-start": "transparent transparent var(--line) var(--line)",
        "block-end": "var(--line) var(--line) transparent transparent",
        "inline-start": "transparent var(--line) var(--line) transparent",
        "inline-end": "var(--line) transparent transparent var(--line)",
    }
    along_block = f"inset-block-start:{clamp}"
    along_inline = f"inset-inline-start:{clamp}"
    out = f".tip::after{{margin:calc(var(--tail) / -2);transform:rotate(45deg);{along_inline};inset-block-start:calc(100% + 0.5px);border-color:{colours['block-start']}}}\n"
    out += f"@container anchored(-godot-side: block-end){{.tip::after{{inset-block-start:auto;inset-block-end:calc(100% + 0.5px);border-color:{colours['block-end']}}}}}\n"
    out += f"@container anchored(-godot-side: inline-start){{.tip::after{{inset-inline-start:calc(100% + 0.5px);{along_block};border-color:{colours['inline-start']}}}}}\n"
    out += f"@container anchored(-godot-side: inline-end){{.tip::after{{inset-inline-start:auto;inset-inline-end:calc(100% + 0.5px);{along_block};border-color:{colours['inline-end']}}}}}\n"
    return out


# name: (button rect, tooltip size, position-area, margin, mode, the side the tooltip ends on, the anchor's middle along the tail's edge in
# the tooltip's own coordinates, for the Chrome twin)
SPECIAL = {
    "tooltip_tail_corner_tie": ((200, 150, 100, 34), (120, 40), "top left", "12px", "", "top", 182),
    "tooltip_tail_corner_near_x": ((200, 150, 100, 34), (120, 70), "top left", "12px 4px 24px 12px", "", "left", 111),
    "tooltip_tail_corner_near_y": (
        (120, 150, 100, 34),
        (120, 40),
        "bottom right",
        "4px 12px 12px 24px",
        "",
        "bottom",
        -74,
    ),
    "tooltip_tail_corner_bottom_left": ((240, 100, 100, 34), (120, 40), "bottom left", "12px", "", "bottom", 182),
    "tooltip_tail_vertical_right": ((100, 130, 100, 34), (40, 100), "right", "12px", "vertical-rl", "right", 50),
    "tooltip_tail_vertical_flipped": ((320, 130, 60, 34), (40, 100), "right", "12px", "vertical-rl", "left", 50),
    "tooltip_tail_vertical_corner": (
        (100, 150, 100, 34),
        (40, 100),
        "top right",
        "12px 12px 24px 4px",
        "vertical-rl",
        "right",
        141,
    ),
}


def special_pages(name):
    button, size, area, margin, mode, side, literal = SPECIAL[name]
    x, y, w, h = button
    rules = f"#b{{left:{x}px;top:{y}px;width:{w}px;height:{h}px}}\n.tip{{width:{size[0]}px;height:{size[1]}px;position-area:{area};margin:{margin}"
    if mode:
        rules += ";position-try-fallbacks:flip-block"
    else:
        rules += ";position-try-fallbacks:none"
    rules += "}\n"
    head = f'<!DOCTYPE html><html><head><meta charset="utf-8"><title>{name}</title><style>\n'
    tail = '</style></head>\n<body><div id="b"></div><div class="tip"></div></body></html>\n'
    css = CSS
    if mode:
        css = css.replace("html{overflow:hidden;", f"html{{writing-mode:{mode};overflow:hidden;")
        # The engine's logical recipe replaces the physical one.
        base = css[: css.index(".tip::after{")]
        engine = (
            head
            + base
            + '.tip::after{content:"";position:absolute;box-sizing:border-box;width:var(--tail);height:var(--tail);background:var(--fill);border:1px solid var(--line)}\n'
            + logical_css("anchor(center, 50%)")
            + rules
            + tail
        )
    else:
        engine = head + css + rules + tail
    twin_css = css.replace("anchor(center, 50%)", f"{literal}px")
    twin = head + twin_css + rules + f".tip::after{{{tail_physical(side, f'{literal}px')}}}\n" + tail
    return engine, twin


def page(name, button, size):
    x, y, w, h = button
    head = f'<!DOCTYPE html><html><head><meta charset="utf-8"><title>{name}</title><style>\n'
    rules = f"#b{{left:{x}px;top:{y}px;width:{w}px;height:{h}px}}\n.tip{{width:{size[0]}px;height:{size[1]}px}}\n"
    return head + CSS + rules + '</style></head>\n<body><div id="b"></div><div class="tip"></div></body></html>\n'


def main():
    os.makedirs(os.path.join(HERE, "fixtures", "chrome_twins"), exist_ok=True)
    for name in SPECIAL:
        engine, twin = special_pages(name)
        with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
            f.write(engine)
        with open(os.path.join(HERE, "fixtures", "chrome_twins", name + ".html"), "w") as f:
            f.write(twin)
    for name, (button, size, literal) in FIXTURES.items():
        html = page(name, button, size)
        with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
            f.write(html)
        if literal is not None:
            with open(os.path.join(HERE, "fixtures", "chrome_twins", name + ".html"), "w") as f:
                f.write(html.replace("anchor(center, 50%)", f"{literal}px"))


if __name__ == "__main__":
    main()
