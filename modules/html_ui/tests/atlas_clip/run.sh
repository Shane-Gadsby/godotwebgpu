#!/usr/bin/env bash
# An AtlasTexture with filter_clip shows nothing of the sprites beside it, at whole and half pixels, on Vulkan Forward+ and OpenGL
# (windowed under Xvfb, about 20 s).
#
#   run.sh [<godot editor binary>] [forward_plus|gl_compatibility ...]
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
shift || true
methods=("$@")
[ ${#methods[@]} -eq 0 ] && methods=(forward_plus gl_compatibility)
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$(mktemp)"
	PULSE_SINK=claude_silent xvfb-run -a -s "-screen 0 1024x768x24" timeout 100 "$binary" --path "$here" --rendering-driver "$driver" \
		--rendering-method "$m" --resolution 800x480 --disable-vsync -s res://atlas_clip.gd >"$log" 2>&1
	code=$?
	echo "== $m (exit $code)"
	grep -E "^atlas_clip:|^Vulkan|^OpenGL|SHADER ERROR|^ERROR|SCRIPT ERROR|at: " "$log" | head -30
	grep -q "^atlas_clip: PASS" "$log" && [ $code -eq 0 ] && ! grep -qE "SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" || status=1
	rm -f "$log"
done
exit $status
