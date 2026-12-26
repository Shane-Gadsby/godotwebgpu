#!/usr/bin/env bash
# RenderingServer.bake_render_uv2() in Forward+ and Forward Mobile on materials that no frame has drawn yet (board
# task 972). Opens windows on a hidden display; needs a real Vulkan device. Under a minute.
#
#   run.sh [path to the editor binary]     default: the editor binary in bin/ of this tree
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/project" "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
printf '[rendering]\n' > "$work/project/project.godot"
cp "$here/bake.gd" "$work/project/"

status=0
for method in forward_plus mobile; do
	timeout 180 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$method" --rendering-driver vulkan --script res://bake.gd > "$work/$method.log" 2>&1
	if ! grep -q "^done $method, 0 failures$" "$work/$method.log" || grep -q "^ERROR\|^SCRIPT ERROR\|SHADER ERROR" "$work/$method.log"; then
		echo "FAIL: $method"
		grep "^FAIL\|^done\|ERROR" "$work/$method.log" | sort | uniq -c | head -20
		status=1
	else
		echo "ok: $method"
	fi
done
exit $status
