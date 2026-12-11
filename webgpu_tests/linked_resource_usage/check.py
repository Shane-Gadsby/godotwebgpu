"""The linked-resource indicator (the chain-link icon in an inspector's resource slot) crop of every shot in a folder.
Usage: check.py <folder>. Exit 1 when the icon is not where it should be."""

import sys

from PIL import Image

folder = sys.argv[1]
BOX = (1640, 195, 1910, 240)


def crop(name):
    return Image.open(f"{folder}/{name}.png").convert("RGB").crop(BOX).tobytes()


linked = crop("shot_shared")
unique = crop("shot_unique")
checks = [
    ("a mesh shared by two nodes shows the link icon, a unique one does not", linked != unique),
    ("removing the other user clears the link icon", crop("shot_afterremove") == unique),
    ("undo (the node comes back) shows it again", crop("undo_u0_start") == linked and crop("undo_u2_undone") == linked),
    ("with the other user removed (undo history) it is gone", crop("undo_u1_removed") == unique),
]
bad = 0
for name, ok in checks:
    print(("PASS " if ok else "FAIL ") + name)
    bad += not ok
sys.exit(1 if bad else 0)
