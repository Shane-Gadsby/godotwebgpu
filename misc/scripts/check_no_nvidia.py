#!/usr/bin/env python3
"""Fail if anything headed for a release holds NVIDIA's code or was built with DLSS (scons dlss=yes).

NVIDIA's licence does not let this fork hand its libraries on, and DLSS is only for people's own games
(webgpu_notes/TASKS.md 2.70). Give it the files a release is made of: archives (zip, tpz, tar, nested as deep as
they go), folders or binaries. It fails on:
  - a file named after one of NVIDIA's libraries (libnvidia-ngx*, nvsdk_ngx*, nvngx*, _nvngx*), the DLL a MinGW build
    wraps NVIDIA's static library in (godot_dlss_ngx.*) or the licence text a DLSS export ships (NVIDIA-DLSS-LICENSE.txt);
  - a DLSS export template by name (linux_release.x86_64.dlss, windows_release_x86_64.dlss.exe and the like);
  - an executable or library holding the string "NVSDK_NGX", which every dlss=yes binary does (NGX's loader and the
    driver's own error messages) and no other one;
  - nothing to look at, so that a wrong path cannot pass.

Usage: python3 misc/scripts/check_no_nvidia.py <file or folder>...
"""

import io
import os
import re
import sys
import tarfile
import zipfile

NVIDIA_NAME = re.compile(
    r"^(libnvidia-ngx|libnvsdk_ngx|nvsdk_ngx|_?nvngx|(lib)?godot_dlss_ngx|nvidia-dlss-license)", re.IGNORECASE
)
DLSS_TEMPLATE_NAME = re.compile(r"^(godot\.)?(linux(bsd)?|windows)[._].*\.dlss([._]console)?(\.exe)?$", re.IGNORECASE)
MARKER = b"NVSDK_NGX"
# ELF, PE, static library, Mach-O (thin and universal), WebAssembly.
BINARY_MAGIC = (
    b"\x7fELF",
    b"MZ",
    b"!<arch>",
    b"\xcf\xfa\xed\xfe",
    b"\xce\xfa\xed\xfe",
    b"\xca\xfe\xba\xbe",
    b"\x00asm",
)
CHUNK = 1 << 22

problems: list[str] = []
scanned = 0


def has_marker(stream, head: bytes) -> bool:
    tail = head
    while True:
        if MARKER in tail:
            return True
        chunk = stream.read(CHUNK)
        if not chunk:
            return False
        tail = tail[-len(MARKER) :] + chunk


def check(name: str, where: str, opener) -> None:
    """One file. `opener()` gives a fresh binary stream of it."""
    global scanned
    scanned += 1
    base = os.path.basename(name.rstrip("/"))
    if NVIDIA_NAME.match(base):
        problems.append(f"{where}: an NVIDIA library")
    if DLSS_TEMPLATE_NAME.match(base):
        problems.append(f"{where}: a DLSS export template")
    with opener() as stream:
        head = stream.read(512)
        if head.startswith(BINARY_MAGIC):
            if has_marker(stream, head):
                problems.append(f"{where}: built with DLSS (holds {MARKER.decode()})")
            return
    if head.startswith(b"PK\x03\x04"):
        with opener() as stream:
            data = stream if stream.seekable() else io.BytesIO(stream.read())
            with zipfile.ZipFile(data) as archive:
                for info in archive.infolist():
                    if not info.is_dir():
                        check(info.filename, f"{where}!{info.filename}", lambda e=info: archive.open(e))
    elif head[257:262] == b"ustar" or base.endswith((".tar.gz", ".tgz", ".tar.xz", ".tar.bz2")):
        with opener() as stream:
            with tarfile.open(fileobj=io.BytesIO(stream.read())) as archive:
                for entry in archive.getmembers():
                    # A link's target is scanned under its own name.
                    if entry.isfile():
                        check(entry.name, f"{where}!{entry.name}", lambda e=entry: archive.extractfile(e))
                    elif NVIDIA_NAME.match(os.path.basename(entry.name)):
                        problems.append(f"{where}!{entry.name}: an NVIDIA library (link)")


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    for path in sys.argv[1:]:
        if os.path.isdir(path):
            for root, _, files in os.walk(path):
                for file in files:
                    full = os.path.join(root, file)
                    if os.path.isfile(full):
                        check(file, full, lambda f=full: open(f, "rb"))
                    elif NVIDIA_NAME.match(file):
                        problems.append(f"{full}: an NVIDIA library (broken link)")
        elif os.path.isfile(path):
            check(path, path, lambda f=path: open(f, "rb"))
        else:
            problems.append(f"{path}: no such file")
    if scanned == 0:
        problems.append("nothing was scanned")
    for problem in problems:
        print(f"check_no_nvidia: {problem}", file=sys.stderr)
    if problems:
        print(
            "check_no_nvidia: FAILED. NVIDIA's libraries and DLSS builds are never part of a release.", file=sys.stderr
        )
        return 1
    print(f"check_no_nvidia: OK ({scanned} files, nothing of NVIDIA's)")
    return 0


sys.exit(main())
