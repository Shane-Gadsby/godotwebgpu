#!/usr/bin/env bash
# The HTML Source dock is a full code editor (task 404), in a windowed editor under Xvfb with real key events: Duplicate Selection,
# the find bar, Go to Line, the Edit menu, keys that must stay with the code, one status bar, the word wrap setting, undo per file and
# one unsaved copy with the script editor's tab. Runs on a scratch copy. EDITOR_BIN overrides the editor. SHOTS=<dir> saves screenshots.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/project/.godot/editor"
# The script editor starts with the page in a tab, for the shared buffer check.
printf '[ScriptEditor]\nopen_scripts=["res://page.html"]\nselected_script="res://page.html"\n' > "$WORK/project/.godot/editor/editor_layout.cfg"
mkdir -p "$WORK/xdg"/{c,d,h}
export XDG_CONFIG_HOME="$WORK/xdg/c" XDG_DATA_HOME="$WORK/xdg/d" XDG_CACHE_HOME="$WORK/xdg/h"
unset WAYLAND_DISPLAY
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS"
export LP_SHOTS="${SHOTS:-}"
xvfb-run -a -s "-screen 0 1600x1000x24" bash -c "timeout 240 '$EDITOR' --editor --path '$WORK/project' --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 2>&1 | grep -E '\[LP-TEST\]|SCRIPT ERROR|ERROR:'; exit \${PIPESTATUS[0]}"
CODE=$?
exit "$CODE"
