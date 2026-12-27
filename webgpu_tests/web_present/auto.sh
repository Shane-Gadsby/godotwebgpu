#!/usr/bin/env bash
# rendering/gl_compatibility/direct_to_screen natively (task 856): each autoX must look like normalX (the setting off), and
# only where nothing needs the viewport's texture may it take less texture memory. Hidden display, ~2 min.
#   webgpu_tests/web_present/auto.sh <work dir> [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(realpath -m "${1:?work dir}")"
GODOT="${2:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
rm -rf "$W"
mkdir -p "$W/xdg/data" "$W/xdg/config" "$W/xdg/cache"
cp -r "$HERE/project" "$W/project"
export XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache"
for key in 2d await read screen group 3d transparent hdr resize; do
	for kind in normal auto; do
		mode=$kind$key
		# "read" and "await" take the viewport's own picture, which the ordinary path's window shot stands for.
		[[ $kind == normal && ($key == read || $key == await) ]] && continue
		xvfb-run -a -s "-screen 0 1280x720x24" timeout 120 "$GODOT" --path "$W/project" --audio-driver Dummy \
			--rendering-driver opengl3 --display-driver x11 -- "mode=$mode" "shot=$W/$mode.png" >"$W/$mode.log" 2>&1
		[[ -f "$W/$mode.png" ]] || { echo "FAIL $mode: no screenshot, see $W/$mode.log"; exit 1; }
		grep -E "^(ERROR|SCRIPT ERROR)" "$W/$mode.log" && echo "FAIL $mode: see $W/$mode.log" && exit 1
	done
done
node "$HERE/auto.mjs" "$W"
