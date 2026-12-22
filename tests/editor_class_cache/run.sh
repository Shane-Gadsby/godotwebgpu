#!/usr/bin/env bash
# The editor's global class list against saves outside the editor (board task 424): .gdb class names at startup, a save
# caught half done by a scan, a safe write's rename gap, and a class renamed in a script nothing has loaded. Headless, ~15 s.
# EDITOR_BIN overrides the editor (it needs gdscript_braces=yes, the default).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
cp -r "$(dirname "$0")/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
# Open it once without the checks, so the second start reads the caches as an everyday start does.
sed -i 's|^enabled=.*|enabled=PackedStringArray()|' "$WORK/project/project.godot"
timeout 120 "$EDITOR" --headless --editor --quit --path "$WORK/project" >/dev/null 2>&1 || true
cp "$(dirname "$0")/project/project.godot" "$WORK/project/project.godot"
set +e
timeout 180 "$EDITOR" --headless --editor --path "$WORK/project" 2>&1 | grep -E "\[CLASS-CACHE\]"
status=${PIPESTATUS[0]}
set -e
exit "$status"
