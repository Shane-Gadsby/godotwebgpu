#!/usr/bin/env bash
# Saving tidies scripts in tabs that were never shown without errors ("Index p_gutter = -1 is out of bounds", one per line of
# the script): such a tab, restored from the last session, is validated before it has set itself up. Running the game saves the
# same way. Headless, ~15 s. EDITOR_BIN overrides the editor.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
cp -r "$(dirname "$0")/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
# The scripts are tabs from the last session: such a tab sets itself up only when it is first shown.
mkdir -p "$WORK/project/.godot/editor"
printf '[ScriptEditor]\n\nopen_scripts=["res://first.gd", "res://second.gd"]\nselected_script="res://first.gd"\nopen_help=[]\n' >"$WORK/project/.godot/editor/editor_layout.cfg"
timeout 120 "$EDITOR" --headless --editor --path "$WORK/project" >"$WORK/log" 2>&1 || true
grep -F "[TAB-RELOAD]" "$WORK/log" || true
if ! grep -qF "[TAB-RELOAD] open scripts: 2" "$WORK/log" || ! grep -qF "[TAB-RELOAD] done" "$WORK/log"; then
	echo "FAIL: the check did not run"
	tail -n 20 "$WORK/log"
	exit 1
fi
if grep -E "p_gutter|not reloaded|not tidied|SCRIPT ERROR" "$WORK/log" | sort | uniq -c | grep .; then
	echo "FAIL: errors while reloading and saving scripts whose tabs were never shown"
	exit 1
fi
echo "PASS"
