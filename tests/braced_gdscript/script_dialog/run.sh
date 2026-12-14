#!/usr/bin/env bash
# The New Script dialog lists GDScript and Braced GDScript as separate languages: each proposes its extension, a typed
# .gdb path selects Braced GDScript, and Create writes a braced file. Drives the real dialog in a windowed editor under
# Xvfb (~15 s). SHOTS_DIR=<dir> also saves screenshots (needs ImageMagick's import).
# Usage: tests/braced_gdscript/script_dialog/run.sh [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${1:-$HERE/../../../bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache" PULSE_SINK=claude_silent
out="$(timeout 180 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" -e --path "$WORK/project" 2>&1 || true)"
grep "GDBDLG" <<<"$out"
grep -q "GDBDLG DONE fails=0" <<<"$out"
