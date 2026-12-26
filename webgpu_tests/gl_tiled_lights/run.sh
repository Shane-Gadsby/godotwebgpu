#!/usr/bin/env bash
# More than 15 lights on a 2D item in the Compatibility renderer (task 918): with rendering/2d/lighting/tiled_lights on,
# 16, 32 and 64 lights over the items of ./project give the same picture on OpenGL 3 as on Forward+, and 12 lights the same
# picture with the setting on as off. With a WebGL 2 template it also draws them in real-GPU Chrome on a hidden display,
# against Forward+, and checks that tiled lights add no draw.
#   webgpu_tests/gl_tiled_lights/run.sh <work dir> [editor binary] [webgl template zip]
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
W="${1:?work dir}"
GODOT="${2:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${3:-}"
mkdir -p "$W/native" "$W/xdg"
W="$(realpath "$W")"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
timeout 120 "$GODOT" --headless --path "$W/project" --import >"$W/native/import.log" 2>&1
failed=0

native() { # <name> <method> <driver> <user args>...
	local name="$1" method="$2" driver="$3"
	shift 3
	rm -f "$W/native/$name.png"
	timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$W/project" --rendering-method "$method" \
		--rendering-driver "$driver" --audio-driver Dummy --resolution 640x360 --verbose -- shot="$W/native/$name.png" "$@" >"$W/native/$name.log" 2>&1
	grep -E "^(SCRIPT |SHADER )?ERROR" "$W/native/$name.log" | head -5
	grep -qE "^(SCRIPT |SHADER )?ERROR" "$W/native/$name.log" && failed=1
}
compare() { python3 -I "$HERE/compare.py" "$@" || failed=1; }

for lights in 12 16 32 64; do
	native "forward_plus_$lights" forward_plus vulkan lights=$lights tiled=1
	native "compat_$lights" gl_compatibility opengl3 lights=$lights tiled=1
	native "compat_off_$lights" gl_compatibility opengl3 lights=$lights tiled=0
	compare "$lights lights, OpenGL 3 against Forward+" "$W/native/compat_$lights.png" "$W/native/forward_plus_$lights.png"
	grep -h "\[TILED\]" "$W/native/compat_$lights.log" "$W/native/compat_off_$lights.log" "$W/native/forward_plus_$lights.log"
done
compare "12 lights, tiled lights on against off" "$W/native/compat_12.png" "$W/native/compat_off_12.png"
for lights in 16 32 64; do
	compare "$lights lights, the setting off drops some" "$W/native/compat_off_$lights.png" "$W/native/forward_plus_$lights.png" --differs
done

if [[ -n "$TEMPLATE" ]]; then
	PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$GODOT" | tail -1 || exit 1
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W/web" || failed=1
	for lights in 16 32 64; do
		compare "$lights lights, WebGL 2 against Forward+" "$W/web/lights_${lights}_tiled_1.png" "$W/native/forward_plus_$lights.png"
	done
fi
exit $failed
