#!/usr/bin/env bash
# Ambient occlusion in the Compatibility renderer (board task 870): it darkens ambient light only, every setting changes
# the picture, and it holds with MSAA and glow. Opens a window on a hidden display; about a minute.
#
#   run.sh [editor binary] [rendering method] [directory for the pictures]
# The method defaults to gl_compatibility; forward_plus and mobile print the same numbers to compare with (no checks).
# An editor built before the change fails the "ambient only" checks and most settings, which is how they were seen to fail.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
method="${2:-gl_compatibility}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/project" "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
printf '[rendering]\nanti_aliasing/quality/msaa_3d=0\n' > "$work/project/project.godot"
cp "$here/ssao.gd" "$work/project/"
pictures="${3:-}"
if [ -n "$pictures" ]; then
	mkdir -p "$pictures"
	pictures="$(realpath "$pictures")"
fi
driver=()
[ "$method" = gl_compatibility ] && driver=(--rendering-driver opengl3)
timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$godot" --path "$work/project" --audio-driver Dummy \
	--rendering-method "$method" "${driver[@]}" --script res://ssao.gd -- "$pictures" 2>&1 | tee "$work/log" | grep -v '^$'
grep -q "^gl_ssao: passed" "$work/log"
