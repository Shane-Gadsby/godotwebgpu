#!/usr/bin/env bash
# -godot-stylebox and -godot-material on the three renderers a game can pick (pb proc godot-native-window; run gpu-preflight first).
#
#   resources_check.sh [--binary <godot>] [forward_plus mobile gl_compatibility]
#
# Each renderer is a real window on a hidden display (Vulkan for Forward+ and Mobile, OpenGL for Compatibility, where Xvfb gives the
# software GL), picture read back and tested by resources_check.gd. Pictures land in results/resources/<renderer>.png.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
renderers=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	forward_plus | mobile | gl_compatibility) renderers+=("$1") ;;
	*) echo "unknown argument $1" >&2; exit 64 ;;
	esac
	shift
done
[ ${#renderers[@]} -eq 0 ] && renderers=(forward_plus mobile gl_compatibility)
mkdir -p "$here/results/resources"
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
[ -x "$silent" ] || silent=""
status=0
for r in "${renderers[@]}"; do
	driver=vulkan
	[ "$r" = gl_compatibility ] && driver=opengl3
	RESOURCES_CHECK_OUT="$here/results/resources" $silent xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$here" \
		--rendering-method "$r" --rendering-driver "$driver" --resolution 400x300 -s res://resources_check.gd 2>&1 \
		| grep -E "^  |^resources_check:|SHADER ERROR|ERROR: |Vulkan|OpenGL" | grep -v leaked
	[ "${PIPESTATUS[0]}" -eq 0 ] || status=1
done
exit $status
