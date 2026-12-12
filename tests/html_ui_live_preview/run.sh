#!/usr/bin/env bash
# The UI screen's live preview and picking in a windowed editor under Xvfb (task 279): clicks the preview, moves the caret,
# types into the source and a style sheet, and checks the window's layout with the Styles pane open. Runs on a scratch copy.
# EDITOR_BIN overrides the editor. SHOTS=<dir> saves a screenshot at each step, VIDEO=<file.mp4> records the run (slower typing).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS"
export LP_SHOTS="${SHOTS:-}" LP_SLOW="${VIDEO:+1}" LP_VIDEO="${VIDEO:-}"
xvfb-run -a -s "-screen 0 1600x1000x24" "$HERE/inner.sh" "$EDITOR" "$WORK"
exit $?
