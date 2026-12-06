#!/usr/bin/env python3
"""Compares a shader pack's cache entries with reference.txt (see run.sh). WRITE_REFERENCE=1 rewrites it."""

import hashlib
import os
import struct
import sys

PACK_REL_FILEBASE = 1 << 1


def pack_entries(path):
    """{path: sha256} of every file in a Godot 4 .pck (format v3/v4, unencrypted)."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"GDPC":
        sys.exit(f"FAIL -- {path} is not a .pck")
    (version,) = struct.unpack_from("<I", data, 4)
    if version < 3:
        sys.exit(f"FAIL -- {path} is pack format {version}, this reads 3 and later")
    flags, files_base, dir_offset = struct.unpack_from("<IQQ", data, 20)
    base = files_base if flags & PACK_REL_FILEBASE else 0
    (count,) = struct.unpack_from("<I", data, dir_offset)
    offset = dir_offset + 4
    entries = {}
    for _ in range(count):
        (length,) = struct.unpack_from("<I", data, offset)
        offset += 4
        name = data[offset : offset + length].rstrip(b"\0").decode()
        offset += length
        file_offset, size = struct.unpack_from("<QQ", data, offset)
        offset += 16 + 16 + 4  # offset, size, md5, flags
        entries[name] = hashlib.sha256(data[base + file_offset : base + file_offset + size]).hexdigest()
    return entries


def main():
    pack, reference, toolchain = sys.argv[1:4]
    current = pack_entries(pack)
    if os.environ.get("WRITE_REFERENCE") == "1":
        with open(reference, "w", encoding="utf-8", newline="\n") as f:
            f.write(f"# {toolchain}\n")
            for name in sorted(current):
                f.write(f"{current[name]}  {name}\n")
        print(f"WROTE -- {reference}: {len(current)} entries for {toolchain}")
        return 0

    stored = {}
    with open(reference, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            digest, name = line.rstrip("\n").split("  ", 1)
            stored[name] = digest
    shared = sorted(set(stored) & set(current))
    differing = [name for name in shared if stored[name] != current[name]]
    if differing:
        print(f"FAIL -- {len(differing)} of {len(shared)} cache keys hold different bytes than the reference:")
        for name in differing[:10]:
            print(f"  {name}")
        print("The bake changed while its keys did not: a file that shapes baked shaders is missing from")
        print("servers/rendering/shader_toolchain.py's INPUTS. Add it (rebuild, then WRITE_REFERENCE=1).")
        return 1
    if not shared:
        print(f"STALE -- no cache key in common with the reference ({len(stored)} entries); the shader toolchain or")
        print("the fixture changed. Refresh it: WRITE_REFERENCE=1 webgpu_tests/bake_key/run.sh, and commit it.")
        return 3
    print(
        f"PASS -- {len(shared)} cache keys shared with the reference, all with the same bytes"
        f" ({len(current) - len(shared)} new, {len(stored) - len(shared)} gone)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
