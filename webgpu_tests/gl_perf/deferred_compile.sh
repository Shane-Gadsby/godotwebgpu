#!/usr/bin/env bash
# What the deferred shader compile on WebGL 2 must keep: every program that is used still draws, a program that fails to compile
# still reports it at its first draw, and the status reads left the boot (--max-boot-reads). Exports the deferred_compile fixture
# from a WebGL 2 template, loads it in real-GPU Chrome on a hidden display, checks the picture and the console (~1 min).
#   webgpu_tests/gl_perf/deferred_compile.sh <webgl template zip> <work dir> [editor binary] [--max-boot-reads N]
# Run it under the gpu lock. It fails on a template without the deferred read (the boot reads line) and on one whose first bind never reads
# (every pixel line and the error line).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/deferred_compile" "$HERE/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/deferred_compile/run.mjs" --dir "$W/export/site" --out "$W/deferred" || exit 1
python3 -I "$HERE/deferred_compile/check.py" "$W/deferred" "$@"
