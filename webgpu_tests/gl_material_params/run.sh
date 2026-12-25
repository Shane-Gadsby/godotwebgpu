#!/usr/bin/env bash
# Compatibility material and global shader parameters (board task 858), natively: project/main.gd changes each kind of parameter and
# reads the pixels back, fills the global storage past its first block, and then checks that a larger
# rendering/limits/global_shader_variables/buffer_size costs no memory while nothing uses it.
#
#   run.sh [editor binary]
#
# The bytes uploaded a frame are counted in a browser (run_web.mjs).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
	exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
work="$(mktemp -d)"
cp -r "$HERE/project" "$work/project"
mkdir -p "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
run() { timeout 180 "$EDITOR" --path "$work/project" --rendering-method gl_compatibility --rendering-driver opengl3 "$@"; }
run >"$work/log" 2>&1
status=$?
grep -E "^GLMAT|OpenGL API" "$work/log"
if ! grep -q "^GLMAT done, 0 failed" "$work/log"; then
	echo "pixel cases failed or did not finish (status $status); log: $work/log" >&2
	grep -m5 -A3 "ERROR" "$work/log" >&2
	exit 1
fi

memory() { # buffer_size
	printf '[rendering]\nlimits/global_shader_variables/buffer_size=%d\n' "$1" >"$work/project/override.cfg"
	run -- --memory 2>/dev/null | sed -n 's/^GLMAT memory static=\([0-9]*\) texture=\([0-9]*\)/\1 \2/p'
}
read -r static_small texture_small <<<"$(memory 1024)"
read -r static_default texture_default <<<"$(memory 65536)"
rm -f "$work/project/override.cfg"
static=$((static_default - static_small))
texture=$((texture_default - texture_small))
echo "GLMAT memory, buffer_size 65536 against 1024: static $static bytes, texture $texture bytes"
# 65,536 slots are 1 MiB of texture and 1.25 MiB of memory; the margin is what two runs differ by.
if [[ -z "$texture_default" ]] || ((texture > 4096 || static > 262144)); then
	echo "GLMAT memory FAIL: the unused global parameter storage is allocated" >&2
	exit 1
fi
echo "GLMAT memory PASS"
echo "log: $work/log"
