#!/usr/bin/env bash
# What a WebGL 2 export says about itself (board task 840): exports ./project from a WebGL 2 template and runs run_web.mjs
# in real-GPU Chrome on a hidden display (~1 min). Run `pb proc browser-gpu` first.
#
#   run_web.sh <webgl template zip> <work dir> [editor binary] [run_web.mjs options]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"
W="${2:?work dir}"
shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_web.mjs" --site "$W/site" "$@"
