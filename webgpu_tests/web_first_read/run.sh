#!/usr/bin/env bash
# The first read of the root viewport's texture in a WebGL 2 export (run.mjs): exports ./project from a WebGL 2 template and
# loads it in real-GPU Chrome on a hidden display (~30 s). Run `pb proc browser-gpu` first.
#   webgpu_tests/web_first_read/run.sh <webgl template zip> <work dir> [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../lib/silent.sh"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; EDITOR="${3:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site"
