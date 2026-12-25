#!/usr/bin/env bash
# 2D polygons on WebGL 2 (task 899): a polygon costs 4 GL calls (vertex array, two uniform arrays, draw), and draws the
# same pixels as a mesh with the same vertices, which takes the per-attribute path. Exports ./project from a WebGL 2
# template and loads it in real-GPU Chrome on a hidden display (~1 min). Fails on a template from before task 899.
#   webgpu_tests/gl_polygons/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@"
