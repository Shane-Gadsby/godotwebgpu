#!/usr/bin/env bash
# A transparent HtmlView3D on the GPU, pixel for pixel (task 770): the empty part of the panel is the sky, the mipmapped copy shows the same page as the
# viewport's own texture, and a redraw writes over what the copy held. Vulkan Forward+, Vulkan Forward Mobile and OpenGL (Compatibility), windowed under
# Xvfb, about 20 s each. OUT=<folder> keeps the pictures.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility ...]   (all three by default)
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
shift || true
methods=("$@")
[ ${#methods[@]} -eq 0 ] && methods=(forward_plus mobile gl_compatibility)
cfg="$(mktemp -d)"
trap 'rm -rf "$cfg"' EXIT
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$(mktemp)"
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 200 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$m" \
		--resolution 800x300 --disable-vsync -s res://view3d.gd >"$log" 2>&1
	code=$?
	echo "== $m (exit $code)"
	grep -E "^view3d:|^Vulkan|^OpenGL|SHADER ERROR|^ERROR|SCRIPT ERROR|at: " "$log" | head -30
	grep -q "^view3d: PASS" "$log" && [ $code -eq 0 ] && ! grep -qE "SHADER ERROR|SCRIPT ERROR|^ERROR" "$log" || status=1
	rm -f "$log"
done
exit $status
