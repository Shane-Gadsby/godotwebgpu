#!/usr/bin/env bash
# A canvas batch's own texture keeps the item's filter when the material reads it through a uniform too (board task 825, the GLES3
# renderer). Pixel check in a window under Xvfb, about 10 s a renderer.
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
printf 'config_version=5\n[application]\nconfig/name="gl_batch_texture"\n[display]\nwindow/size/viewport_width=400\nwindow/size/viewport_height=200\n' > "$work/project.godot"
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$work/log_$m"
	PULSE_SINK=claude_silent timeout 120 xvfb-run -a -s "-screen 0 800x600x24" "$binary" --path "$work" --rendering-driver "$driver" \
		--rendering-method "$m" --audio-driver Dummy --disable-vsync -s res://main.gd >"$log" 2>&1
	code=$?
	echo "== $m (exit $code)"
	grep -E "^gl_batch_texture:|SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" | head -40
	grep -q "^gl_batch_texture: PASS" "$log" && [ $code -eq 0 ] && ! grep -qE "SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" || status=1
done
exit $status
