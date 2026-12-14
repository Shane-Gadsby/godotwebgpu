#!/usr/bin/env python3
"""Seed corpus for the html_ui fuzz targets, made from the parity fixtures.

    python3 modules/html_ui/tests/fuzz/make_seeds.py [out_dir]

Each fixture becomes one input in the form the targets read: the page, 0x1F, the text of its <style> blocks, 0x1F, and a few bytes
of edits (a viewport size, then edit opcodes; the same bytes every run, from the fixture's name). The default out_dir is
tests/fuzz/corpus/seed, which is git-ignored.
"""

import hashlib
import pathlib
import re
import sys

here = pathlib.Path(__file__).resolve().parent
fixtures = here.parent / "parity" / "fixtures"
out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else here / "corpus" / "seed"
out.mkdir(parents=True, exist_ok=True)

style_re = re.compile(rb"<style[^>]*>(.*?)</style>", re.S | re.I)
count = 0
for path in sorted(fixtures.glob("*.html")):
    html = path.read_bytes()
    css = b"\n".join(style_re.findall(html))
    # Edit bytes: 48 pseudo-random but fixed ones.
    ops = hashlib.sha256(path.name.encode()).digest() + hashlib.sha256(path.name.encode() + b"2").digest()[:16]
    (out / path.stem).write_bytes(html + b"\x1f" + css + b"\x1f" + ops)
    count += 1
print(f"{count} seeds in {out}")
