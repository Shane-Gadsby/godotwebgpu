#!/usr/bin/env bash
# Runs of 2D polygons on WebGL 2 (task 943): consecutive polygons of one texture and material are one draw, and draw the
# same pixels as each on its own. Exports ./project from a WebGL 2 template and loads it in real-GPU Chrome on a hidden
# display (~1 min). Fails on a template from before task 943.
#   webgpu_tests/gl_polygon_runs/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@"
