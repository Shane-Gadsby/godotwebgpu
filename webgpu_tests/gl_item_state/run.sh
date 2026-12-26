#!/usr/bin/env bash
# What a canvas item costs on WebGL 2 by its state: a Polygon2D (a mesh command) sets its draw data as two uniform arrays
# rather than eight attributes (task 951), and rects whose modulate differs share a batch (task 952). The pictures are the
# same as through the per-attribute path and with every rect a batch of its own. Exports ./project from a WebGL 2 template
# and loads it in real-GPU Chrome on a hidden display (~1 min). Fails on a template from before those tasks.
#   webgpu_tests/gl_item_state/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@"
