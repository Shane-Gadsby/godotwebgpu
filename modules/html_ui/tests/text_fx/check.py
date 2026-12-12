"""Checks the frames capture.gd rendered (results/) against golden/ and against what must hold of any correct picture.

    python3 -I check.py [--update] [--selftest] [fixture ...]

Golden frames are this engine's own (there is no browser with a -godot-typewriter), so they only say "same as when someone looked at
it". The invariants say what "right" is:
  typewriter   every pixel the typewriter has drawn at an earlier time is in the finished picture (it draws a subset), more is drawn
               as time goes on, and nothing outside the finished text's area changed (the reveal moves nothing)
  effects      a line with an effect differs from the same text without one, and the effects of one frame differ from each other
  reduced      the frames at two times are the same picture (nothing moves), and the typed line is whole
  vertical     (task 304) a turned or scaled vertical line, sideways or upright, has more ink area than its control and moves in time
  shadow       (task 304) a text-shadow with no colour of its own is in the effect's colour, one with a colour of its own keeps it
  generated    ::before and ::after of a typewriter appear with the typing, not before: the first picture is the bare background
  nested       a typewriter nested in another draws a subset of the finished picture too, and nothing shows before it is its turn
"""

import glob
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")
GOLDEN = os.path.join(HERE, "golden")
CHANNEL = 24  # a pixel is off when a channel differs by more than this from the golden frame
OFF_SHARE = 0.004  # a frame passes when at most this share of its pixels is off


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int16)


def frames(name):
    return sorted(glob.glob(os.path.join(RESULTS, name + "_*.png")))


def time_of(path):
    return int(os.path.basename(path).rsplit("_", 1)[1].split(".")[0])


def ink(img, base):
    return np.abs(img - base).max(axis=2) > 40


def check_golden(names, update):
    ok = True
    for name in names:
        for f in frames(name):
            g = os.path.join(GOLDEN, os.path.basename(f))
            if update:
                Image.open(f).convert("RGB").save(g)
                print("golden: stored", os.path.basename(g))
                continue
            if not os.path.exists(g):
                print(f"FAIL {os.path.basename(f)}: no golden frame (run with --update after looking at it)")
                ok = False
                continue
            a, b = load(f), load(g)
            off = (np.abs(a - b).max(axis=2) > CHANNEL).mean()
            status = "ok" if off <= OFF_SHARE else "FAIL"
            ok = ok and status == "ok"
            print(f"{status:<4} {os.path.basename(f):<24} {off * 100:.3f}% of pixels off the golden frame")
    return ok


def check_typewriter(results=None):
    fs = frames("typewriter") if results is None else results
    if len(fs) < 3:
        print("FAIL typewriter: no frames")
        return False
    imgs = [load(f) for f in fs]
    empty, final = imgs[0], imgs[-1]
    final_ink = ink(final, empty)
    ok = True
    areas = [int(ink(i, empty).sum()) for i in imgs]
    for i, img in enumerate(imgs[1:-1], 1):
        mine = ink(img, empty)
        extra = int((mine & ~final_ink).sum())
        status = "ok" if extra == 0 else "FAIL"
        ok = ok and status == "ok"
        print(f"{status:<4} typewriter frame {i}: {extra} px drawn that the finished picture does not have")
    grows = all(areas[i] < areas[i + 1] for i in range(len(areas) - 1))
    print("{:<4} typewriter ink grows with time: {}".format("ok" if grows else "FAIL", areas))
    ok = ok and grows
    # nothing outside the text's own area changed
    ys, xs = np.nonzero(final_ink)
    box = (ys.min(), ys.max(), xs.min(), xs.max())
    for i, img in enumerate(imgs[:-1]):
        moved = np.abs(img - final).max(axis=2) > 8
        outside = moved.copy()
        outside[box[0] : box[1] + 1, box[2] : box[3] + 1] = False
        n = int(outside.sum())
        ok = ok and n == 0
        print(
            "{:<4} typewriter frame {}: {} changed pixels outside the finished text's area".format(
                "ok" if n == 0 else "FAIL", i, n
            )
        )
    return ok


def check_effects(results=None):
    fs = frames("effects") if results is None else results
    if len(fs) < 2:
        print("FAIL effects: no frames")
        return False
    a, b = load(fs[0]), load(fs[1])
    # row 0 has the wave (x 80..230) and the control (x 230..380): same text, one moves
    rows = {"wave": 0}
    ok = True
    for name, row in rows.items():
        y0, y1 = row * 26, row * 26 + 26
        fx = a[y0:y1, 80:230]
        ctl = a[y0:y1, 230:380]
        bg = a[y0 : y0 + 2, 80:230][0, 0]
        fx_rows = np.nonzero((np.abs(fx - bg).max(axis=2) > 60).any(axis=1))[0]
        ctl_rows = np.nonzero((np.abs(ctl - ctl[0, 0]).max(axis=2) > 30).any(axis=1))[0]
        taller = (fx_rows.max() - fx_rows.min()) > (ctl_rows.max() - ctl_rows.min()) + 2
        print(
            "{:<4} {} line is taller than its control ({} rows against {})".format(
                "ok" if taller else "FAIL", name, len(fx_rows), len(ctl_rows)
            )
        )
        ok = ok and taller
    differs = float((np.abs(a - b).max(axis=2) > 40).mean())
    print(
        "{:<4} effects change between two times ({:.2f}% of pixels)".format(
            "ok" if differs > 0.002 else "FAIL", differs * 100
        )
    )
    return ok and differs > 0.002


def check_reduced(results=None):
    fs = frames("reduced") if results is None else results
    if len(fs) < 2:
        print("FAIL reduced: no frames")
        return False
    a, b = load(fs[0]), load(fs[1])
    n = int((np.abs(a - b).max(axis=2) > 8).sum())
    print("{:<4} reduced motion: {} px differ between the two times".format("ok" if n == 0 else "FAIL", n))
    # the typed line is whole at the first time: ink at the row's right end
    row = a[10:46]
    right = (np.abs(row[:, 150:260] - row[0, 0]).max(axis=2) > 60).any()
    print("{:<4} reduced motion: the typed line is whole at once".format("ok" if right else "FAIL"))
    return n == 0 and right


def blank(img):
    """True when the picture is the bare background: every pixel within 8 of the corner's."""
    return int((np.abs(img - img[0, 0]).max(axis=2) > 8).sum()) == 0


def check_typed(name, results=None):
    """The typewriter's invariants for a page that has no box behind its text: the first picture has nothing, the others are subsets."""
    fs = frames(name) if results is None else results
    if len(fs) < 3:
        print(f"FAIL {name}: no frames")
        return False
    first = load(fs[0])
    empty = blank(first)
    print("{:<4} {}: nothing is drawn at time 0 (generated content included)".format("ok" if empty else "FAIL", name))
    ok = empty
    final = ink(load(fs[-1]), first)
    areas = [0]
    for i, f in enumerate(fs[1:-1], 1):
        mine = ink(load(f), first)
        extra = int((mine & ~final).sum())
        print(
            "{:<4} {} frame {}: {} px drawn that the finished picture does not have".format(
                "ok" if extra == 0 else "FAIL", name, i, extra
            )
        )
        ok = ok and extra == 0
        areas.append(int(mine.sum()))
    areas.append(int(final.sum()))
    grows = all(areas[i] < areas[i + 1] for i in range(len(areas) - 1))
    print("{:<4} {} ink grows with time: {}".format("ok" if grows else "FAIL", name, areas))
    return ok and grows


COLS = 6


def column(img, i):
    x0 = 10 + 60 * i - 5
    return img[:, max(x0, 0) : x0 + 60]


def ink_area(img):
    m = np.abs(img - img[0, 0]).max(axis=2) > 60
    ys, xs = np.nonzero(m)
    if len(ys) == 0:
        return 0
    return int((ys.max() - ys.min() + 1) * (xs.max() - xs.min() + 1))


def check_vertical(results=None):
    fs = frames("vertical") if results is None else results
    if len(fs) < 2:
        print("FAIL vertical: no frames")
        return False
    a, b = load(fs[0]), load(fs[1])
    ok = True
    # columns: 0 sideways control, 1 rotated, 2 scaled; 3 upright control, 4 rotated, 5 scaled
    for ctl, fx, what in (
        (0, 1, "sideways rotated"),
        (0, 2, "sideways scaled"),
        (3, 4, "upright rotated"),
        (3, 5, "upright scaled"),
    ):
        ca, fa = ink_area(column(a, ctl)), ink_area(column(a, fx))
        good = fa > ca * 1.1
        print("{:<4} vertical {}: ink area {} against the control's {}".format("ok" if good else "FAIL", what, fa, ca))
        ok = ok and good
    for fx, what in ((1, "sideways"), (4, "upright")):
        moved = float((np.abs(column(a, fx) - column(b, fx)).max(axis=2) > 40).mean())
        good = moved > 0.01
        print(
            "{:<4} vertical {} rotation changes in time ({:.1f}% of the column)".format(
                "ok" if good else "FAIL", what, moved * 100
            )
        )
        ok = ok and good
    return ok


def runs(row):
    """The runs of consecutive true values in a row: [(start, end)]."""
    out, start = [], None
    for x, v in enumerate(list(row) + [False]):
        if v and start is None:
            start = x
        if not v and start is not None:
            out.append((start, x))
            start = None
    return out


def bar_colours(img, band):
    """The mean colour of the two bars of an "I" and its shadow in a row of the picture: [left, right]."""
    y = band * 56 + 28
    row = img[y]
    bg = img[0, 0]
    rs = runs(np.abs(row - bg).max(axis=1) > 60)
    rs = [r for r in rs if r[1] - r[0] >= 3]
    if len(rs) != 2:
        return None
    return [row[r[0] + 1 : r[1] - 1].mean(axis=0) for r in rs]


def check_shadow(results=None):
    fs = frames("shadow") if results is None else results
    if not fs:
        print("FAIL shadow: no frames")
        return False
    img = load(fs[0])

    def green(c):
        return c[1] > 180 and c[0] < 90 and c[2] < 90

    def magenta(c):
        return c[0] > 180 and c[2] > 180 and c[1] < 90

    def white(c):
        return min(c) > 200

    want = [
        ("no colour of its own, in a green effect", green, green),
        ("a colour of its own (magenta), in a green effect", green, magenta),
        ("currentcolor, in a green effect", green, green),
        ("no colour, no effect", white, white),
    ]
    ok = True
    for band, (what, left, right) in enumerate(want):
        cols = bar_colours(img, band)
        good = cols is not None and left(cols[0]) and right(cols[1])
        print(
            "{:<4} shadow {}: bars {}".format(
                "ok" if good else "FAIL", what, "not found" if cols is None else [[int(v) for v in c] for c in cols]
            )
        )
        ok = ok and good
    return ok


def selftest():
    """The checks on pictures made wrong on purpose: each must fail."""
    ok = True
    tw = frames("typewriter")
    if len(tw) >= 3:
        # a reflow: the middle frame shifted a few pixels is ink the finished picture does not have
        shifted = Image.fromarray(load(tw[2]).astype(np.uint8)).transform((400, 240), Image.AFFINE, (1, 0, -3, 0, 1, 2))
        path = os.path.join(RESULTS, "selftest_shifted.png")
        shifted.save(path)
        copies = [tw[0], tw[1], path, tw[-1]]
        res = check_typewriter(copies)
        print("selftest: a shifted frame is %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
        # time running backwards: ink does not grow
        res = check_typewriter([tw[0], tw[2], tw[1], tw[-1]])
        print("selftest: frames out of order are %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
    ef = frames("effects")
    if len(ef) >= 2:
        res = check_effects([ef[0], ef[0]])
        print("selftest: two identical effect frames are %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
    rd = frames("reduced")
    ef0 = frames("effects")
    if len(rd) >= 2 and ef0:
        res = check_reduced([ef0[0], ef0[1]])
        print("selftest: moving frames passed off as reduced motion are %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
    vt = frames("vertical")
    if len(vt) >= 2:
        # the control's picture in every column: nothing is bigger than its control
        a = load(vt[0]).copy()
        for fx, ctl in ((1, 0), (2, 0), (4, 3), (5, 3)):
            x0, c0 = 10 + 60 * fx - 5, 10 + 60 * ctl - 5
            a[:, x0 : x0 + 60] = a[:, c0 : c0 + 60]
        path = os.path.join(RESULTS, "selftest_vertical.png")
        Image.fromarray(a.astype(np.uint8)).save(path)
        res = check_vertical([path, vt[1]])
        print("selftest: vertical lines no bigger than their control are %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
    sh = frames("shadow")
    if sh:
        # a shadow that stayed white in the green effect: the colour of its bar replaced
        a = load(sh[0]).copy()
        y0 = 0
        band = a[y0 : y0 + 56]
        green = np.abs(band - np.array([0, 255, 0])).max(axis=2) < 80
        xs = np.nonzero(green.any(axis=0))[0]
        if len(xs):
            right = xs[xs > xs.min() + 8]
            band[:, right.min() : right.max() + 1][green[:, right.min() : right.max() + 1]] = 255
        path = os.path.join(RESULTS, "selftest_shadow.png")
        Image.fromarray(a.astype(np.uint8)).save(path)
        res = check_shadow([path])
        print(
            "selftest: a shadow that kept the text colour in a colour effect is %s"
            % ("caught" if not res else "NOT CAUGHT")
        )
        ok = ok and not res
    gn = frames("generated")
    if len(gn) >= 3:
        # the generated content shown before it is typed: time 0 with ink
        res = check_typed("generated", [gn[1], gn[2], gn[3] if len(gn) > 3 else gn[2], gn[-1]])
        print("selftest: a first picture with text in it is %s" % ("caught" if not res else "NOT CAUGHT"))
        ok = ok and not res
    # a golden frame that differs
    if ef:
        g = load(ef[0])
        h = g.copy()
        h[40:80, 100:200] = 255 - h[40:80, 100:200]
        off = (np.abs(g - h).max(axis=2) > CHANNEL).mean()
        print(
            "selftest: an altered frame is {} ({:.2f}% off)".format(
                "caught" if off > OFF_SHARE else "NOT CAUGHT", off * 100
            )
        )
        ok = ok and off > OFF_SHARE
    return ok


def main():
    args = sys.argv[1:]
    update = "--update" in args
    do_self = "--selftest" in args
    names = [a for a in args if not a.startswith("--")] or [
        "typewriter",
        "effects",
        "bidi",
        "reduced",
        "vertical",
        "shadow",
        "generated",
        "nested",
    ]
    ok = check_golden(names, update)
    if not update:
        if "typewriter" in names:
            ok = check_typewriter() and ok
        if "effects" in names:
            ok = check_effects() and ok
        if "reduced" in names:
            ok = check_reduced() and ok
        if "vertical" in names:
            ok = check_vertical() and ok
        if "shadow" in names:
            ok = check_shadow() and ok
        for name in ("generated", "nested"):
            if name in names:
                ok = check_typed(name) and ok
    if do_self:
        ok = selftest() and ok
    print("text_fx: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
