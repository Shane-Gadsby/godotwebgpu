#!/usr/bin/env bash
# Web user:// persistence (board task 931): exports project/ with the single-threaded WebGL 2 template in bin/, then
# run.mjs checks, in Chrome and Firefox, that a large save is copied to IndexedDB without a long task, that it survives
# a reload, and that a page left or a browser killed in the middle keeps the whole old file or the whole new one.
# Needs the editor and bin/godot.web.template_release.wasm32.nothreads.webgl.zip built from this tree (~3 min).
# EDITOR_BIN and TEMPLATE override them. Usage: run.sh [chrome|firefox]... (default: both).
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/web_userfs_sync"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE (webgpu=no opengl3=yes threads=no)" >&2; exit 1; }
rm -rf "$TIER/export" && mkdir -p "$TIER/export/project" "$TIER/export/web"
cp "$TIER"/project/* "$TIER/export/project/"
sed "s|@TEMPLATE@|$TEMPLATE|" "$TIER/export_presets.cfg.in" > "$TIER/export/project/export_presets.cfg"
export XDG_CONFIG_HOME="$TIER/export/xdg/c" XDG_DATA_HOME="$TIER/export/xdg/d" XDG_CACHE_HOME="$TIER/export/xdg/k"
"$EDITOR" --headless --path "$TIER/export/project" --import >/dev/null 2>&1 || true
"$EDITOR" --headless --path "$TIER/export/project" --export-release Web "$TIER/export/web/index.html" >"$TIER/export/export.log" 2>&1
[[ -f "$TIER/export/web/index.wasm" ]] || { echo "export failed, see $TIER/export/export.log" >&2; exit 1; }
# The browsers keep their own config folders.
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME
export PULSE_SINK=claude_silent
[[ $# -gt 0 ]] || set -- chrome firefox
status=0
for browser in "$@"; do
	xvfb-run -a -s "-screen 0 1280x720x24" env -u WAYLAND_DISPLAY node "$TIER/run.mjs" "$TIER/export/web" "$browser" || status=1
done
exit $status
