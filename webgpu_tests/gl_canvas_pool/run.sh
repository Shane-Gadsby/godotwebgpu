#!/usr/bin/env bash
# The memory of the Compatibility renderer's 2D instance data pool (task 903): it starts small, extra canvases and viewports add
# nothing, it grows when a frame draws more (without changing the picture) and is given back after a long idle. Runs ./project
# natively on a hidden display and, given a WebGL 2 template, in real-GPU Chrome (~1 min). Arguments after the work dir go to
# run.mjs; --counts-only prints without checking (for a build without the change).
#   webgpu_tests/gl_canvas_pool/run.sh <webgl template zip | -> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip, or - for native only}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W/xdg"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache" \
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 300 "$EDITOR" --path "$W/project" --rendering-method gl_compatibility \
	--audio-driver Dummy --disable-vsync >"$W/native.log" 2>&1
fail=0
node "$HERE/run.mjs" --log "$W/native.log" "$@" || fail=1
# Again with buffers that stop growing at 128 instances, so every canvas is spread over many: the same pictures.
printf '[rendering]\n\ngl_compatibility/item_buffer_size=128\n' >"$W/project/override.cfg"
XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache" \
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 300 "$EDITOR" --path "$W/project" --rendering-method gl_compatibility \
	--audio-driver Dummy --disable-vsync >"$W/small.log" 2>&1
if [[ "$(grep -o '^POOL .*_picture.*' "$W/small.log")" == "$(grep -o '^POOL .*_picture.*' "$W/native.log")" ]] &&
	grep -q '^POOL done' "$W/small.log" && ! grep -q ERROR "$W/small.log"; then
	echo "PASS native: the same pictures with item_buffer_size 128"
else
	echo "FAIL native: item_buffer_size 128, see $W/small.log"
	fail=1
fi
if [[ "$TEMPLATE" != "-" ]]; then
	PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" "$@" || fail=1
fi
exit $fail
