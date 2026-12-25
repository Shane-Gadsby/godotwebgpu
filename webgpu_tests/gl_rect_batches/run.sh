#!/usr/bin/env bash
# 2D rect batches on WebGL 2 (task 900): a batch sets its 8 instance attribute pointers and draws, without unbinding the
# vertex array, and the picture is the same whether neighbouring rects share a batch or not. Exports ./project from a
# WebGL 2 template and loads it in real-GPU Chrome on a hidden display (~1 min). Fails on a template from before task 900.
#   webgpu_tests/gl_rect_batches/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@"
