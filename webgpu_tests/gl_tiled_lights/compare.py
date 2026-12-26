# Compares two pictures of one scene: the mean and the share of pixels that differ by more than TOLERANCE levels.
# python3 compare.py <label> <picture> <reference> [--differs]
import sys

from PIL import Image, ImageChops

TOLERANCE = 6
label, a, b = sys.argv[1:4]
difference = ImageChops.difference(Image.open(a).convert("RGB"), Image.open(b).convert("RGB"))
pixels = [max(p) for p in difference.getdata()]
mean = sum(pixels) / len(pixels)
share = sum(p > TOLERANCE for p in pixels) / len(pixels)
same = mean < 1.0 and share < 0.01
want = "--differs" not in sys.argv
print(
    f"{'ok  ' if same == want else 'FAIL'} {label}: mean {mean:.2f} levels, {share * 100:.2f}% of pixels past {TOLERANCE}, max {max(pixels)}"
)
sys.exit(same != want)
