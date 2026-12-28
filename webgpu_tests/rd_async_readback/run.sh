#!/usr/bin/env bash
# Asynchronous readbacks in low processor mode with a still screen (board task 975): buffer_get_data_async(),
# texture_get_data_async(), texture_2d_get_async() and bake_render_uv2_async() must call back within a few main loop
# iterations, and nothing may be drawn. Also texture_clear() of storage-only textures to many colors, read back (1152). Opens windows on a hidden display; needs a real GPU. Under a minute each.
#
#   run.sh [path to the editor binary]          Forward+, Forward Mobile and Compatibility, natively
#   run.sh --web [path to the editor binary]    Forward+ in a web export, system Chrome on the real GPU
#
# The editor defaults to the one in bin/ of this tree. --web exports with the nothreads dlink release template in bin/
# (WEB_TEMPLATE overrides it) and needs node and Playwright (scene_smoketest/node_modules).
set -u
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
web=0
[ "${1:-}" = "--web" ] && { web=1; shift; }
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/config" "$work/data" "$work/cache" "$work/export"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
cp -r "$here/project" "$work/project"

if [ "$web" = 1 ]; then
	template="${WEB_TEMPLATE:-$root/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
	[ -f "$template" ] || { echo "no web template at $template"; exit 2; }
	sed -i "s#@TEMPLATE@#$(realpath "$template")#" "$work/project/export_presets.cfg"
	# Not --headless, so the export-time shader baker runs as it does for a user.
	"$godot" --headless --path "$work/project" --import > "$work/export.log" 2>&1
	timeout 600 xvfb-run -a -s "-screen 0 1920x1080x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-driver vulkan --export-release Web "$work/export/index.html" >> "$work/export.log" 2>&1
	[ -f "$work/export/index.html" ] || { echo "FAIL: export"; grep ERROR "$work/export.log" | head -20; exit 1; }
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" node "$here/run_web.mjs" "$work/export"
	exit $?
fi

status=0
for method in forward_plus mobile gl_compatibility; do
	driver=vulkan
	[ "$method" = gl_compatibility ] && driver=opengl3
	timeout 180 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$method" --rendering-driver "$driver" > "$work/$method.log" 2>&1
	if ! grep -q "^done $method, 0 failures$" "$work/$method.log" \
			|| grep -q "^ERROR\|^SCRIPT ERROR\|SHADER ERROR" "$work/$method.log"; then
		echo "FAIL: $method"
		grep "^ok\|^FAIL\|^done\|ERROR" "$work/$method.log" | sort | uniq -c | head -20
		status=1
	else
		echo "ok: $method"
		grep "^ok " "$work/$method.log"
	fi
done
exit $status
