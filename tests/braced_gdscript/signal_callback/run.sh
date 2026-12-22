#!/usr/bin/env bash
# Connecting a signal from the Node dock creates the callback in the script's own form: braces in a .gdb file (and the
# existing-function search reads braced files), indentation in a .gd one. Emits the request the Connect dialog sends, in a
# windowed editor under Xvfb, on a scratch copy (~15 s).
# Usage: tests/braced_gdscript/signal_callback/run.sh [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${1:-$HERE/../../../bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache" PULSE_SINK=claude_silent
"$EDITOR" --headless -e --path "$WORK/project" --quit >/dev/null 2>&1 || true # Import once.
out="$(timeout 180 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" -e --path "$WORK/project" 2>&1 || true)"
grep -A30 "^extends Node" <<<"$out" | head -40 || true
grep "GDBSIG" <<<"$out"
grep -q "GDBSIG DONE fails=0" <<<"$out"
