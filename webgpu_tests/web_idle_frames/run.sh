#!/usr/bin/env bash
# The WebGL 2 export skips drawing a frame which would show the last picture again (run.mjs): exports ./project from a WebGL 2
# template, once as it is and once with the setting off (the control), and loads both in real-GPU Chrome on a hidden display
# (~1 min). Arguments after the editor go to run.mjs. Run `pb proc browser-gpu` first.
#   webgpu_tests/web_idle_frames/run.sh <webgl template zip> <work dir> [editor binary] [run.mjs options]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
RESIZE_POLICY=2 PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/on" "$EDITOR" | tail -1 || exit 1
rm -rf "$W/project_off"
cp -r "$HERE/project" "$W/project_off"
printf '\ngl_compatibility/skip_unchanged_frames.web=false\n' >>"$W/project_off/project.godot"
RESIZE_POLICY=2 PROJECT_DIR="$W/project_off" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/off" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --on "$W/on/site" --off "$W/off/site" "$@"
