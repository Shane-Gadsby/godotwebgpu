#!/usr/bin/env python3
"""Writes the dashed and dotted border fixtures (task 256): one-sided lines of every width 1..8 and several lengths (so the fitted
dash gaps, the proportional two-dash case, solid lines too short for dashes, the forced end dots of thin dotted lines and round
dots all appear), horizontal and vertical, and boxes with all four sides. Chrome 159 is the reference (pixel run)."""

import os

HERE = os.path.dirname(os.path.abspath(__file__))
HEAD = "<!doctype html><html><head><style>body{margin:0;background:#fff}div{position:absolute;box-sizing:content-box}</style></head><body>\n"


def write(name, divs):
    with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
        f.write(HEAD + "\n".join(divs) + "\n</body></html>\n")


# One border side on boxes whose own length is the length of the line.
def lines(vertical, lengths):
    divs = []
    y = 4
    for style in ("dashed", "dotted"):
        for w in range(1, 9):
            x = 4
            for n in lengths:
                if vertical:
                    divs.append(f'<div style="left:{y}px;top:{x}px;height:{n}px;border-left:{w}px {style} #000"></div>')
                else:
                    divs.append(f'<div style="left:{x}px;top:{y}px;width:{n}px;border-top:{w}px {style} #000"></div>')
                x += n + 8
            y += w + 6
    return divs


write("border_dash_h", lines(False, [28, 47, 61, 93, 121]))
write("border_dash_v", lines(True, [9, 17, 26, 40, 61, 75]))


# Boxes with all four sides: the corners (both lines start in them), fractional positions, mixed widths and colours.
def boxes():
    divs = []
    specs = []
    for style in ("dashed", "dotted"):
        for w in (1, 2, 3, 4, 6):
            specs.append((style, f"{w}px", "#000", 40 + 3 * w, 26 + w))
    for i, (style, bw, col, wd, ht) in enumerate(specs):
        cx = 6.3 + (i % 5) * 76.6
        cy = 6.4 + (i // 5) * 50.3
        divs.append(f'<div style="left:{cx}px;top:{cy}px;width:{wd}px;height:{ht}px;border:{bw} {style} {col}"></div>')
    # mixed widths and colours per side
    mixed = [
        "border-width:2px 6px 3px 1px;border-style:dashed;border-color:#000",
        "border-width:3px 3px 3px 3px;border-style:dashed;border-color:#c00 #0a0 #00c #000",
        "border-width:5px 2px 4px 3px;border-style:dotted;border-color:#000",
        "border-width:4px;border-style:dotted dashed solid dashed;border-color:#000 #c00 #0a0 #00c",
        "border-width:1px 4px 1px 4px;border-style:dashed dotted;border-color:#444",
    ]
    for i, m in enumerate(mixed):
        cx = 6.7 + i * 76.6
        cy = 6.6 + 2 * 50.3
        divs.append(f'<div style="left:{cx}px;top:{cy}px;width:{50 + i * 3}px;height:{30 + i}px;{m}"></div>')
    return divs


write("border_dash_box", boxes())


# Rounded boxes: one pattern runs round the whole centre line.
def rounded():
    divs = []
    i = 0
    for style in ("dashed", "dotted"):
        for w in (1, 2, 3, 4, 6):
            cx = 6.3 + (i % 5) * 76.6
            cy = 6.4 + (i // 5) * 44.3
            divs.append(
                f'<div style="left:{cx}px;top:{cy}px;width:{40 + 3 * w}px;height:{20 + w}px;border:{w}px {style} #000;border-radius:{10 + 2 * w}px"></div>'
            )
            i += 1
    shapes = [
        "width:50px;height:50px;border:3px dashed #000;border-radius:50%",
        "width:50px;height:50px;border:6px dotted #000;border-radius:50%",
        "width:60px;height:40px;border:3px dashed #000;border-radius:30px 8px 20px 0",
        "width:44px;height:40px;border:3px dashed #000;border-radius:30px/10px",
        "width:50px;height:36px;border:4px dotted #000;border-radius:10px 0 0 0",
    ]
    for j, sh in enumerate(shapes):
        cx = 6.5 + j * 76.6
        cy = 100.5
        divs.append(f'<div style="left:{cx}px;top:{cy}px;{sh}"></div>')
    return divs


write("border_dash_round", rounded())


# Circles of several sizes: one pattern round the whole centre line, its length (and so the fitted gap) read as Blink reads it.
def circles(style):
    divs = []
    y = 4
    for w in (2, 3, 4, 6):
        x = 4
        for d in (16, 22, 30, 40, 56, 64):
            divs.append(
                f'<div style="left:{x}px;top:{y}px;width:{d}px;height:{d}px;border:{w}px {style} #000;border-radius:50%;box-sizing:border-box"></div>'
            )
            x += d + 6
        y += 70
    return divs


write("border_dash_circles", circles("dashed"))
write("border_dash_circles_dotted", circles("dotted"))
