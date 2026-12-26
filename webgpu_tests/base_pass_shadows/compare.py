# Holds the Compatibility pictures of ./project against Forward+'s, case by case: mean and share of pixels far off.
#   compare.py <compatibility dir> <forward+ dir> <case> ...
# A case given as <case>+ has lights past the texture unit limit, which keep additive passes: those are added after gamma
# encoding, so it may be brighter than Forward+ but no light may be missing, that is, nowhere much darker.
# A case given as <case>= is held closely: one lamp's shadow missing from it still passes the limits above.
import sys

from PIL import Image, ImageChops, ImageStat

MEAN = 4.0  # Mean difference of a channel, out of 255.
FAR = 24  # A pixel is far off past this difference in a channel,
SHARE = 8.0  # and no more than this percentage of them may be: shadow edges, which the two filter differently.
# For a <case>=: 4st matches at 0.41 and 0.00%, and with any one lamp's shadow off differs by 1.13 and 0.35% or more.
CLOSE_MEAN = 0.8
CLOSE_SHARE = 0.1

failed = False
got_dir, want_dir = sys.argv[1:3]
for case in sys.argv[3:]:
    brighter = case.endswith("+")
    close = case.endswith("=")
    case = case.rstrip("+=")
    got = Image.open(f"{got_dir}/{case}.png").convert("RGB")
    want = Image.open(f"{want_dir}/{case}.png").convert("RGB")
    diff = ImageChops.difference(got, want)
    mean = sum(ImageStat.Stat(diff).mean) / 3.0
    r, g, b = diff.split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
    share = 100.0 * sum(worst.histogram()[FAR + 1 :]) / (worst.width * worst.height)
    if brighter:
        diff = ImageChops.subtract(want, got)  # How much darker than Forward+.
        mean = sum(ImageStat.Stat(diff).mean) / 3.0
        r, g, b = diff.split()
        worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
        share = 100.0 * sum(worst.histogram()[FAR + 1 :]) / (worst.width * worst.height)
    ok = mean <= (CLOSE_MEAN if close else MEAN) and share <= (CLOSE_SHARE if close else SHARE)
    failed = failed or not ok
    print(
        "check {} picture: {} (mean {:.2f} of 255, {:.2f}% of pixels far off)".format(
            case, "ok" if ok else "BAD", mean, share
        )
    )
sys.exit(1 if failed else 0)
