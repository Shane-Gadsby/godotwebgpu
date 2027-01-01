# Holds the Compatibility pictures of ./project against Forward+'s, case by case: mean and share of pixels far off.
#   compare.py <got dir> <forward+ dir> <case> ...
# Every case has its own limits (LIMITS), under what the picture differs by with any one of its shadows missing.
# A case given as <case>+ has lights past the texture unit limit, which keep additive passes: those are added after gamma
# encoding, so it may be brighter than Forward+ but no light may be missing, that is, nowhere much darker. A missing shadow
# only makes it brighter, so run.sh's draw count is what catches that.
# <case><<other> holds no picture against Forward+: both are the got dir's, and <case> has to be darker than <other> on
# at least DARKER percent of the pixels, which is the sun's shadow (task 1032).
# <case>!<<other>: <case> is <other> with a shadow, so no pixel of it may be brighter: light and shadow summed after the
# encode came out brighter where the light fell (task 860).
import sys

from PIL import Image, ImageChops, ImageStat

FAR = 24  # A pixel is far off past this difference in a channel.
# Mean difference of a channel out of 255, and percentage of far off pixels. Beside each: as it matches, and the least
# it differs by with one shadow off (task 1032). Shadow edges are what the two filter differently.
LIMITS = {
    "0s": (0.5, 0.5),  # 0.05, 0.07%; 6.64, 7.56%.
    "0sv": (0.8, 0.8),
    "1s": (1.6, 2.5),  # 0.79, 1.20%; 4.80, 8.34%.
    "2s": (1.0, 1.0),  # 0.50, 0.33%; 2.36, 4.23%.
    "4s": (0.8, 0.4),  # 0.49, 0.10%; 1.38, 0.90%.
    "4": (1.2, 1.2),  # 0.63, 0.41%; 2.37, 4.14%.
    "4st": (0.8, 0.4),  # 0.46, 0.10%; 1.33, 0.89%.
    "8s": (0.85, 0.4),  # 0.67, 0.11%; 1.06, 0.12%: the mean is what catches these.
    "8p": (2.4, 2.0),  # 1.94, 1.26%; 2.96, 3.02%.
    # Shadow to opacity (task 1038): as it matches, and with the floor's alpha taken from before its lights (112 and up) or,
    # 1sa, from the first pass's light alone (30). A lamp's falloff leaves the floor faintly red, which Compatibility
    # blends encoded and Forward+ linear.
    "0sa": (1.0, 1.5),  # 0.42, 0.83%.
    "1a": (7.0, 13.0),  # 5.17, 10.74%.
    "1sa": (1.0, 1.5),  # 0.49, 0.82%.
    "1atr": (7.0, 13.0),  # 5.17, 10.74%.
}
# For a <case>+: 4st with two lamps in passes of their own.
MEAN = 4.0
SHARE = 8.0
DARKER = 4.0  # The sun's shadow darkens 7.56% of the pixels.
BRIGHTER = 3  # Of 255: what a pixel may gain by the shadow flag, and the share of pixels that may gain more.
BRIGHTER_SHARE = 0.1


def measure(diff):
    r, g, b = diff.split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
    share = 100.0 * sum(worst.histogram()[FAR + 1 :]) / (worst.width * worst.height)
    return sum(ImageStat.Stat(diff).mean) / 3.0, share


def load(path):
    return Image.open(path).convert("RGB")


failed = False
got_dir, want_dir = sys.argv[1:3]
for case in sys.argv[3:]:
    if "!<" in case:
        dark, light = case.split("!<")
        r, g, b = ImageChops.subtract(load(f"{got_dir}/{dark}.png"), load(f"{got_dir}/{light}.png")).split()
        worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
        brighter_share = 100.0 * sum(worst.histogram()[BRIGHTER + 1 :]) / (worst.width * worst.height)
        ok = brighter_share <= BRIGHTER_SHARE
        failed = failed or not ok
        print(
            "check {} no brighter than {}: {} ({:.2f}% of pixels brighter)".format(
                dark, light, "ok" if ok else "BAD", brighter_share
            )
        )
        continue
    if "<" in case:
        dark, light = case.split("<")
        share = measure(ImageChops.subtract(load(f"{got_dir}/{light}.png"), load(f"{got_dir}/{dark}.png")))[1]
        ok = share >= DARKER
        failed = failed or not ok
        print("check {} shadow: {} ({:.2f}% of pixels darker)".format(dark, "ok" if ok else "BAD", share))
        continue
    brighter = case.endswith("+")
    case = case.rstrip("+")
    got = load(f"{got_dir}/{case}.png")
    want = load(f"{want_dir}/{case}.png")
    # With additive passes only how much darker than Forward+ counts.
    mean, share = measure(ImageChops.subtract(want, got) if brighter else ImageChops.difference(got, want))
    max_mean, max_share = (MEAN, SHARE) if brighter else LIMITS[case]
    ok = mean <= max_mean and share <= max_share
    failed = failed or not ok
    print(
        "check {} picture: {} (mean {:.2f} of 255, {:.2f}% of pixels far off)".format(
            case, "ok" if ok else "BAD", mean, share
        )
    )
sys.exit(1 if failed else 0)
