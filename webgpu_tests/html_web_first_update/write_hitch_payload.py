#!/usr/bin/env python3
"""write_hitch_payload.py <dir>...: task 927. Each dir holds the glyph cache files of one run (write_hitch.mjs with
HITCH_DUMP, or a native user:// folder). Joins each cache's packed bytes, from a single file or from its parts, unpacks
them with the zstd tool and prints their size and SHA-256, so two builds' caches can be compared byte for byte."""

import glob
import hashlib
import os
import struct
import subprocess
import sys


def payload(path):
    data = open(path, "rb").read()
    magic, raw, key_len = struct.unpack_from("<III", data)
    body = data[12 + key_len :]
    if magic == 0x32434748:  # "HGC2": generation, count, sizes
        generation, count = struct.unpack_from("<II", body)
        sizes = struct.unpack_from("<%dI" % count, body, 8)
        packed = b""
        for i, size in enumerate(sizes):
            part = open("%s.%x-%d.msdfcache" % (path[: -len(".msdfcache")], generation, i), "rb").read()
            assert len(part) == size, "short part"
            packed += part
    else:
        assert magic == 0x31434748, "not a glyph cache"
        sizes, packed = (), body
    out = subprocess.run(["zstd", "-dc"], input=packed, capture_output=True, check=True).stdout
    assert len(out) == raw, "wrong unpacked size"
    return data[12 : 12 + key_len], out, len(data) + sum(sizes), sizes


for d in sys.argv[1:]:
    for f in sorted(glob.glob(os.path.join(d, "*.msdfcache"))):
        if os.path.basename(f).count(".") > 1:
            continue  # a part
        key, out, stored, sizes = payload(f)
        print(
            "%s %s unpacked %d sha256 %s stored %d parts %d largest %d"
            % (
                d,
                os.path.basename(f).split("-", 1)[1],
                len(out),
                hashlib.sha256(out).hexdigest()[:16],
                stored,
                len(sizes),
                max(sizes, default=stored),
            )
        )
