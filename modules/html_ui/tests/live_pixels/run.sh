#!/usr/bin/env bash
# A page changed by a script every frame against the same page made in its last state, pixel for pixel, on Vulkan Forward+, Vulkan Forward Mobile and OpenGL (Compatibility)
# (windowed under Xvfb, about a minute). OUT=<folder> keeps the two pictures of a failing seed.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility ...]   (all three by default; task 619 added mobile)
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
shift || true
methods=("$@")
[ ${#methods[@]} -eq 0 ] && methods=(forward_plus mobile gl_compatibility)
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$(mktemp)"
	PULSE_SINK=claude_silent xvfb-run -a -s "-screen 0 1024x768x24" timeout 400 "$binary" --path "$here" --rendering-driver "$driver" \
		--rendering-method "$m" --resolution 800x480 --disable-vsync -s res://live.gd >"$log" 2>&1
	code=$?
	echo "== $m (exit $code)"
	grep -E "^live:|^Vulkan|^OpenGL|SHADER ERROR|^ERROR|SCRIPT ERROR|at: " "$log" | head -30
	grep -q "^live: PASS" "$log" && [ $code -eq 0 ] && ! grep -qE "SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" || status=1
	rm -f "$log"
done
exit $status
