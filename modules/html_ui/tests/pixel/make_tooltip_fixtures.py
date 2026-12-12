"""Writes the tooltip tail fixtures (fixtures/tooltip_tail_*.html) and the Chrome twins of the ones Chrome cannot do on its own
(fixtures/chrome_twins/<name>.html). Run it after changing the CSS below; the output is committed.

A tooltip is an absolutely positioned box with `container-type: anchored`, placed over a button (#b) by position-area and the
try fallbacks flip-block, right, left. Its tail is the ::after turned 45 degrees (the same CSS as the context menu example's
theme.css). Chrome 159 has `@container anchored(fallback: ...)`, which is how the tail follows a flip there, and
no way to aim a pseudo-element at the anchor, so `anchor(center, 50%)` falls back to the middle of the tooltip:
  - for a tooltip centred on its anchor (above, below, beside) that is the same place, and Chrome's shot is the reference as it is;
  - for a tooltip shifted along the edge, the Chrome twin writes the offset out as a length (the anchor's middle in the tooltip's
    own coordinates), which is what `anchor(center)` is, so the twin is a picture of what the engine must draw.
The engine matches both `anchored(fallback: ...)` and `anchored(-godot-side: ...)`; the pairs below set the same declarations."""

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


def page(name, button, size):
    x, y, w, h = button
    return (
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>%s</title><style>\n%s#b{left:%dpx;top:%dpx;width:%dpx;height:%dpx}\n.tip{width:%dpx;height:%dpx}\n</style></head>\n"
        "<body><div id=\"b\"></div><div class=\"tip\"></div></body></html>\n" % (name, CSS, x, y, w, h, size[0], size[1])
    )


def main():
    os.makedirs(os.path.join(HERE, "fixtures", "chrome_twins"), exist_ok=True)
    for name, (button, size, literal) in FIXTURES.items():
        html = page(name, button, size)
        with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
            f.write(html)
        if literal is not None:
            with open(os.path.join(HERE, "fixtures", "chrome_twins", name + ".html"), "w") as f:
                f.write(html.replace("anchor(center, 50%)", "%dpx" % literal))


if __name__ == "__main__":
    main()
