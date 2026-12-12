#!/usr/bin/env bash
# The UI screen's Layout pane in a windowed editor under Xvfb (task 282): the grid and flex overlays switched on and off from the pane,
# their settings, the box model's fields typed into, and the Changes tab. Prints "[LAYOUT-TEST] <check> PASS|FAIL" per check and exits
# with the number that failed. Runs on a scratch copy of project/.
#
#   run.sh [editor binary]     SHOTS=<dir> saves a screenshot at each step, VIDEO=<file.mp4> records the run (H.264, slower typing),
#                              SIZE=WxH sets the window (default 1600x1000), SHOW_SOURCE=1 keeps the code view open,
#                              BREAK=<step> skips a step (grid-click, box-enter, styles-step) to prove the checks after it can fail.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
source "$ROOT/webgpu_tests/lib/silent.sh"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS"
SIZE="${SIZE:-1600x1000}"
export LH_SHOTS="${SHOTS:-}" LH_SLOW="${VIDEO:+1}" LH_VIDEO="${VIDEO:-}" LH_SIZE="$SIZE" LH_BREAK="${BREAK:-}" LH_SHOW_SOURCE="${SHOW_SOURCE:-}"
xvfb-run -a -s "-screen 0 ${SIZE}x24" "$HERE/inner.sh" "$EDITOR" "$WORK"
exit $?
