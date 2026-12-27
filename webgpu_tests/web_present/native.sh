#!/usr/bin/env bash
# The direct-to-screen viewport natively, in Compatibility (task 941): what the X server has after the swap must be the same
# picture as the ordinary path's, the right way up. Hidden display, ~1 min. Draws with whatever GL the display offers.
#   webgpu_tests/web_present/native.sh <work dir> [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(realpath -m "${1:?work dir}")"
GODOT="${2:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
rm -rf "$W"
mkdir -p "$W/xdg/data" "$W/xdg/config" "$W/xdg/cache"
cp -r "$HERE/project" "$W/project"
export XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache"
for mode in normal2d direct2d normal3d direct3d normalrect directrect normalresizerect; do
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 120 "$GODOT" --path "$W/project" --audio-driver Dummy \
		--rendering-driver opengl3 --display-driver x11 -- "mode=$mode" "shot=$W/$mode.png" >"$W/$mode.log" 2>&1
	[[ -f "$W/$mode.png" ]] || { echo "FAIL $mode: no screenshot, see $W/$mode.log"; exit 1; }
done
node "$HERE/compare.mjs" "$W"
