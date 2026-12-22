#!/usr/bin/env bash
# Clicks on the controls at both ends of the animation timeline (add track, length, loop) in a windowed editor under Xvfb: the markers are
# drawn over them and must not take their clicks. Runs on a scratch copy, ~20 s.
# EDITOR_BIN overrides the editor. SHOTS=<dir> saves a screenshot at each step.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
# The editor's own settings stay out of the run, and the run out of them.
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE/project" "$WORK/project"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS" && SHOTS="$(cd "$SHOTS" && pwd)"
export TIMELINE_SHOTS="${SHOTS:-}"
timeout 300 xvfb-run -a -s "-screen 0 1600x1000x24" "$EDITOR" --editor --path "$WORK/project" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 2>&1 | grep -E "\[TIMELINE-TEST\]|SCRIPT ERROR|ERROR:"
exit "${PIPESTATUS[0]}"
