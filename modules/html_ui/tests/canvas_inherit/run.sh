#!/usr/bin/env bash
# What a Control's own CanvasItem settings do to a page (board task 643): the view's material (and a parent's with use_parent_material), light
# mask and visibility layer must reach the canvas items the painter makes. Pixel check in a window under Xvfb, about 10 s a renderer.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility ...]   (all three by default)
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
shift || true
methods=("$@")
[ ${#methods[@]} -eq 0 ] && methods=(forward_plus mobile gl_compatibility)
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$here/main.gd" "$work/"
printf 'config_version=5\n[application]\nconfig/name="canvas_inherit"\n[display]\nwindow/size/viewport_width=400\nwindow/size/viewport_height=200\n' > "$work/project.godot"
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$work/log_$m"
	PULSE_SINK=claude_silent timeout 120 xvfb-run -a -s "-screen 0 800x600x24" "$binary" --path "$work" --rendering-driver "$driver" \
		--rendering-method "$m" --audio-driver Dummy --disable-vsync -s res://main.gd >"$log" 2>&1
	code=$?
	echo "== $m (exit $code)"
	grep -E "^canvas_inherit:|SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" | head -40
	grep -q "^canvas_inherit: PASS" "$log" && [ $code -eq 0 ] && ! grep -qE "SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" || status=1
done
exit $status
