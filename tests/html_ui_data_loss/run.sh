#!/usr/bin/env bash
# The UI screen loses no work (task 618), in a windowed editor under Xvfb with the real undo history and the real Save: undo keeps what
# was typed in the Source view, a Styles step keeps a change another program made to the file, Save writes typing at once, and a change
# of the same lines in both places asks. Runs on a scratch copy. EDITOR_BIN overrides the editor. SHOTS=<dir> saves a screenshot per step.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/xdg"/{c,d,h}
export XDG_CONFIG_HOME="$WORK/xdg/c" XDG_DATA_HOME="$WORK/xdg/d" XDG_CACHE_HOME="$WORK/xdg/h"
unset WAYLAND_DISPLAY
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS"
export LP_SHOTS="${SHOTS:-}"
xvfb-run -a -s "-screen 0 1600x1000x24" bash -c "timeout 240 '$EDITOR' --editor --path '$WORK/project' --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 2>&1 | grep -E '\[LP-TEST\]|SCRIPT ERROR|ERROR:'; exit \${PIPESTATUS[0]}"
CODE=$?
exit "$CODE"
