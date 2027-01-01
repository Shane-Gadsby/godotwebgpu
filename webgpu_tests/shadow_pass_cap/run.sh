#!/usr/bin/env bash
# Compatibility renderer shadow passes (task 846): a cap on shadowed lamps per object (the nearest keep their shadow), no pass for a
# sun whose cull mask leaves the object out or for a faded shadow, and the nearest lamps kept past max_renderable_lights. Counts draw
# calls and reads pixels.
#
#   run.sh [--binary <godot>] [--web <web_webgl template zip>] [--out <dir>]
#
# --web also exports the project with a WebGL 2 template and runs the default cases in system Chrome.
# Needs the real card, under Xvfb, a few seconds.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out=""
web=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	--web) shift; web="$(realpath "$1")" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ -n "$out" ] || out="$(mktemp -d)"
mkdir -p "$out"
out="$(realpath "$out")"
project="$out/project"
rm -rf "$project"
cp -r "$here/project" "$project"
export XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
failed=0
# run <name> <cases> [setting=value ...]; the settings are rendering/limits/opengl/*.
run() {
	local name="$1" cases="$2" log="$out/$1.log"
	shift 2
	rm -f "$project/override.cfg"
	if [ $# -gt 0 ]; then
		{
			echo "[rendering]"
			for setting in "$@"; do echo "limits/opengl/$setting"; done
		} >"$project/override.cfg"
	fi
	xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method gl_compatibility \
			--rendering-driver opengl3 -- "--cases=$cases" >"$log" 2>&1 || true
	echo "== $name"
	grep -E "^(check|RESULT|ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
	grep -q "^RESULT PASS" "$log" || failed=1
	if grep -qE "^(SCRIPT )?ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
}
run default floor,sun_mask,shadow_fade
run cap1 floor,nearest_shadow max_shadowed_lights_per_object=1
run two_lights nearest_lights max_renderable_lights=2
if [ -n "$web" ]; then
	echo "== web (WebGL 2)"
	rm -f "$project/override.cfg"
	xvfb-run -a -s "-screen 0 1280x720x24" node "$here/run_web.mjs" --editor "$binary" --template "$web" --project "$project" --out "$out/web" || failed=1
fi
exit $failed
