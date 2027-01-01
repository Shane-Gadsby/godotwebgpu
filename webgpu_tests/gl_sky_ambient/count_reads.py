#!/usr/bin/env python3
"""Counts the radiance cube map reads of the Compatibility scene fragment shader, from its text (task 871).

The base pass of an opaque lit surface reads it once, for the sky reflection: sky ambient light comes from spherical
harmonics in the scene data block.
"""

import re
import subprocess
import sys

source = open(sys.argv[1], encoding="utf-8").read()
fragment = source.split("#[fragment]", 1)[1]
# The includes and the material code's placeholders are not needed to see the reads in main().
fragment = "\n".join(line for line in fragment.split("\n") if not re.match(r"\s*#(include|[A-Z_]{2,}\b)", line))
defines = ["BASE_PASS", "USE_RADIANCE_MAP", "DISABLE_REFLECTION_PROBE", "DISABLE_LIGHTMAP"]
text = subprocess.run(
    ["cpp", "-P", "-w"] + ["-D" + name for name in defines], input=fragment, capture_output=True, text=True, check=True
).stdout
reads = len(re.findall(r"texture\w*\(\s*radiance_map\b", text))
print(f"{'ok  ' if reads == 1 else 'FAIL'} radiance reads per lit pixel: {reads}")
sys.exit(0 if reads == 1 else 1)
