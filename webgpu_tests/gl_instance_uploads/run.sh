#!/usr/bin/env bash
# What the Compatibility renderer uploads for MultiMeshes and particles (task 879): exports ./project from a WebGL 2
# template and, in real-GPU Chrome on a hidden display, counts the bytes uploaded a frame and checks the pictures. ~2 min.
# Arguments after the editor go to run.mjs.
#   webgpu_tests/gl_instance_uploads/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only|--shots <dir>|--compare <dir>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" "$@"
