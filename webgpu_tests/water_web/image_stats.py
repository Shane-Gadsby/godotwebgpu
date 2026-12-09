#!/usr/bin/env python3
"""Image numbers for the water_web checks (no numpy: Pillow only).

image_stats.py mean <png>            prints "R G B" of the mean colour, 0-255
image_stats.py diff <png> <png>      prints the mean absolute per-channel difference, 0-255
"""

import sys

from PIL import Image, ImageChops, ImageStat


def load(path):
    return Image.open(path).convert("RGB")


def main():
    mode = sys.argv[1]
    if mode == "mean":
        print(" ".join(f"{v:.2f}" for v in ImageStat.Stat(load(sys.argv[2])).mean))
    elif mode == "diff":
        a, b = load(sys.argv[2]), load(sys.argv[3])
        if a.size != b.size:
            b = b.resize(a.size)
        print("%.2f" % (sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) / 3.0))
    else:
        sys.exit("usage: image_stats.py mean|diff ...")


main()
