#!/usr/bin/env bash
# What WebGL 2 refuses, or a weak device lacks, on the Compatibility renderer (task 906): 2D shadows without linear float
# filtering, HDR 2D without float colour buffers, a particle heightfield, the user's 32-bit float textures with linear filtering (1010), a mesh with normals and no tangents, and materials
# with many textures on 16 texture units. Exports ./project from a WebGL 2 template and loads it in real-GPU Chrome (~3 min).
#   webgpu_tests/gl_limits/run.sh <webgl template zip> <work dir> [editor binary] [--only <restriction>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
W="$(realpath "$W")"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --shots "$W/logs" "$@"
