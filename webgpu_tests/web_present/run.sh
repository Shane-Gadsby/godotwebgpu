#!/usr/bin/env bash
# The WebGL 2 export's presentation (run.mjs): exports ./project from a WebGL 2 template and loads it in real-GPU Chrome on a hidden display
# (~1 min). Arguments after the editor go to run.mjs (--browser firefox, --counts-only, --mutate). Run `pb proc browser-gpu` first.
#   webgpu_tests/web_present/run.sh <webgl template zip> <work dir> [editor binary] [run.mjs options]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" "$@"
