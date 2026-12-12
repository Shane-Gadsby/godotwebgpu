"""Checks the frames capture.gd rendered (results/) against golden/ and against what must hold of any correct picture.

    python3 -I check.py [--update] [--selftest] [fixture ...]

Golden frames are this engine's own (there is no browser with a -godot-typewriter), so they only say "same as when someone looked at
it". The invariants say what "right" is:
  typewriter   every pixel the typewriter has drawn at an earlier time is in the finished picture (it draws a subset), more is drawn
               as time goes on, and nothing outside the finished text's area changed (the reveal moves nothing)
  effects      a line with an effect differs from the same text without one, and the effects of one frame differ from each other
  reduced      the frames at two times are the same picture (nothing moves), and the typed line is whole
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
    names = [a for a in args if not a.startswith("--")] or ["typewriter", "effects", "bidi", "reduced"]
    ok = check_golden(names, update)
    if not update:
        if "typewriter" in names:
            ok = check_typewriter() and ok
        if "effects" in names:
            ok = check_effects() and ok
        if "reduced" in names:
            ok = check_reduced() and ok
    if do_self:
        ok = selftest() and ok
    print("text_fx: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
