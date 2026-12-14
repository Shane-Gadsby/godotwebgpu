"""Writes the classic scrollbar fixtures (fixtures/sb_*.html): Chrome's own bar, with its arrow buttons, at rest and in each state.
Run it after changing the layouts below; the output is committed.

A fixture named sb_* is shot by Chrome without --hide-scrollbars and drawn by the engine with HtmlView.scrollbar_style = Classic.
A `<meta name="pixel-actions">` says what to do to the page before the picture, one step per `;`:
    scroll <selector> <x> <y>    the element's scroll position
    move <x> <y>                 the pointer moves there
    down | up                    the left button
    wait <ms>
    tick <ms>                    a wait on the animation clock (task 344): the animations the last `up` started are held at exactly <ms>
Both halves read it (chrome_shot.mjs with Playwright's mouse, shot.gd with events pushed into the window)."""

import os

HERE = os.path.dirname(os.path.abspath(__file__))

CSS = """html{color-scheme:SCHEME;background:BG}
body{margin:0}
.b{position:absolute;overflow:scroll;width:100px;height:100px}
.in{width:300px;height:300px;background:linear-gradient(135deg,#9bc,#cb9)}
.v{overflow-x:hidden;height:140px}.v .in{width:50px;height:500px}
.h{overflow-y:hidden;width:140px}.h .in{height:50px;width:500px}
.t{scrollbar-width:thin}
.big .in{width:30000px;height:30000px}"""


def page(scheme, boxes, actions):
    css = CSS.replace("SCHEME", scheme).replace("BG", "#202124" if scheme == "dark" else "#fff")
    body = "\n".join(
        f'<div class="b {c}" id="{i}" style="left:{x}px;top:{y}px"><div class="in"></div></div>'
        for (i, c, x, y) in boxes
    )
    return f'<!doctype html><html><head><meta name="pixel-actions" content="{actions}"><style>\n{css}\n</style></head><body>\n{body}\n</body></html>\n'


REST = [
    ("a", "", 10, 10),
    ("b", "", 130, 10),
    ("c", "", 250, 10),
    ("d", "v", 10, 130),
    ("e", "h", 130, 130),
    ("f", "t", 290, 130),
]
REST_ACTIONS = "scroll #b 50 50; scroll #c 200 200; scroll #d 0 150; scroll #e 150 0; scroll #f 80 80"
# Two identical boxes scrolled to the middle; the pointer works on the first. A press holds the pointer down while the shot is taken,
# and a held button scrolls on (after 0.25 s, 800 px a second) at a rate the two halves do not share to the millisecond: the first box
# of a press fixture has 30000 px of content, so the thumb stays in the same pixel whenever the shot is taken.
PAIR = [("a", "", 10, 10), ("b", "", 130, 10), ("f", "t", 250, 10)]
PAIR_ACTIONS = "scroll #a 50 50; scroll #b 50 50; scroll #f 50 50; "
BIG = [("a", "big", 10, 10), ("b", "", 130, 10), ("f", "t", 250, 10)]
BIG_ACTIONS = "scroll #a 15420 15420; scroll #b 50 50; scroll #f 50 50; "
STATES = {
    "hover_up": "move 102 17",
    "press_up": "move 102 17; down; wait 200",
    "hover_down": "move 102 87",
    "press_down": "move 102 87; down; wait 200",
    "hover_thumb": "move 102 44",
    "press_thumb": "move 102 52; down",
    "hover_track": "move 102 70",
    "hover_left": "move 17 102",
    "press_left": "move 17 102; down; wait 200",
    "hover_right": "move 87 102",
    "hover_thin_down": "move 345 95",
    "hover_disabled": "scroll #a 0 0; move 102 17",
}
DARK = ["hover_up", "press_down", "hover_thumb", "hover_right"]


def write(name, text):
    with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
        f.write(text)


def main():
    write("sb_arrows_rest", page("light", REST, REST_ACTIONS))
    write("sb_arrows_rest_dark", page("dark", REST, REST_ACTIONS))
    for k, a in STATES.items():
        boxes, pre = (BIG, BIG_ACTIONS) if k.startswith("press") else (PAIR, PAIR_ACTIONS)
        write("sb_arrows_" + k, page("light", boxes, pre + a))
    for k in DARK:
        boxes, pre = (BIG, BIG_ACTIONS) if k.startswith("press") else (PAIR, PAIR_ACTIONS)
        write("sb_arrows_dark_" + k, page("dark", boxes, pre + STATES[k]))


SHORT = [14, 17, 20, 23, 26, 29, 30, 31, 33, 36, 40, 44, 50, 60]
# Bars too short for a whole button each (task 346): the vertical table starts at 8, the horizontal one at 14.
TINY = [3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14]


def short_page(thin, scheme="light", lengths=None):
    """Bars shorter than two buttons, and just longer: a column of vertical bars of each length in SHORT above a column of horizontal
    ones (the box is the bar's length; Chrome halves the buttons between the two, and below the thumb's room draws none)."""
    cls = " t" if thin else ""
    lengths = lengths or SHORT
    boxes, actions = [], []
    for i, n in enumerate(lengths):
        boxes.append((f"v{i}", "sv" + cls, 8 + i * 27, 8))
        actions.append(f"scroll #v{i} 0 100")
        boxes.append((f"h{i}", "sh" + cls, 8 + (i % 7) * 54, 90 + (i // 7) * 40))
        actions.append(f"scroll #h{i} 100 0")
    css = CSS.replace("SCHEME", scheme).replace("BG", "#202124" if scheme == "dark" else "#fff")
    css += ".sv{overflow-x:hidden;width:20px}.sv .in{width:5px;height:600px}.sh{overflow-y:hidden;height:20px}.sh .in{height:5px;width:600px}"
    sizes = "".join(f"#v{i}{{height:{n}px}}#h{i}{{width:{n}px}}" for i, n in enumerate(lengths))
    body = "\n".join(
        f'<div class="b {c}" id="{i}" style="left:{x}px;top:{y}px"><div class="in"></div></div>'
        for (i, c, x, y) in boxes
    )
    return f'<!doctype html><html><head><meta name="pixel-actions" content="{"; ".join(actions)}"><style>\n{css}\n{sizes}\n</style></head><body>\n{body}\n</body></html>\n'


def write_short():
    write("sb_short_bars", short_page(False))
    write("sb_short_bars_thin", short_page(True))
    write("sb_tiny_bars", short_page(False, lengths=TINY))
    write("sb_tiny_bars_thin", short_page(True, lengths=TINY))


COLOURS = [
    ("hover_thumb", "#ff0000", "#ffeeee", "move 102 44"),
    ("hover_up", "#808080", "#ff0000", "move 102 17"),
    ("press_down", "#2060d0", "#e0e8ff", "move 102 87; down; wait 200"),
    ("hover_down_dark", "#ffffff", "#000000", "move 102 87"),
]


def write_colours():
    """scrollbar-color: the box the pointer works on carries the pair; the other two show the pair's resting colours and a different pair."""
    for name, thumb, track, action in COLOURS:
        boxes, pre = (BIG, BIG_ACTIONS) if name.startswith("press") else (PAIR, PAIR_ACTIONS)
        text = page("light", boxes, pre + action)
        text = text.replace(
            "</style>", f"#a,#b{{scrollbar-color:{thumb} {track}}}#f{{scrollbar-color:{track} {thumb}}}\n</style>", 1
        )
        write("sb_color_" + name, text)


write_colours()
write_short()
main()
