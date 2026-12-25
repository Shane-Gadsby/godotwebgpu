#!/usr/bin/env bash
# The size of a web export's canvas (run.mjs): the html/canvas_max_pixel_ratio and canvas_max_pixels ceilings, no DOM reads
# on a frame in which nothing about the size changed, and one reallocation per resize. Exports ./project from a WebGL 2
# template and loads it in real-GPU Chrome on a hidden display (~1 min). Run `pb proc browser-gpu` first.
#   webgpu_tests/web_canvas_size/run.sh <webgl template zip> <work dir> [editor binary] [run.mjs options]
# --counts-only prints the sizes and counts and checks nothing (for a template without the change).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"

# name, html/canvas_resize_policy, further preset lines
build() {
	PROJECT_DIR="$HERE/project" RESIZE_POLICY="$2" EXTRA_OPTS="$3" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/$1" "$EDITOR" | tail -1
}
build auto 2 "" || exit 1
build none 2 $'html/canvas_max_pixel_ratio=0.0\nhtml/canvas_max_pixels=0' || exit 1
build own 2 $'html/canvas_max_pixel_ratio=1.25\nhtml/canvas_max_pixels=0' || exit 1
build project 1 "" || exit 1
xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run.mjs" --dir "$W" "$@"
