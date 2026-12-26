#!/usr/bin/env bash
# Compatibility renderer (tasks 968, 971): shadows of materials that write POSITION, DEPTH or POINT_SIZE, and of each cull mode, match Forward+, from a
# sun and a spot: POSITION and POINT_SIZE cast what is drawn, DEPTH casts the plain mesh unless the face is not back culled. A lit
# caster face is not striped with its own shadow (tasks 955, 976). Reads pixels.
#
#   run.sh [--binary <godot>] [--web <web_webgl template zip>] [--method <rendering method>] [--out <dir>]
#
# --web also exports the project with a WebGL 2 template and runs it in system Chrome. --method forward_plus draws the same
# scene with Vulkan, which passes the same checks.
# Needs the real card, under Xvfb, a few seconds.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
method=gl_compatibility
out=""
web=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--method) shift; method="$1" ;;
	--out) shift; out="$1" ;;
	--web) shift; web="$(realpath "$1")" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ -n "$out" ] || out="$(mktemp -d)"
mkdir -p "$out/shots"
out="$(realpath "$out")"
project="$out/project"
rm -rf "$project"
cp -r "$here/project" "$project"
export XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
driver=opengl3
[ "$method" = gl_compatibility ] || driver=vulkan
failed=0
log="$out/native.log"
xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method "$method" \
		--rendering-driver "$driver" -- "--shots=$out/shots" >"$log" 2>&1 || true
grep -E "^(check|RESULT|ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
grep -q "^RESULT PASS" "$log" || failed=1
if grep -qE "^(SCRIPT )?ERROR" "$log"; then
	echo "errors in $log"
	failed=1
fi
if [ -n "$web" ]; then
	echo "== web (WebGL 2)"
	# Chrome under xvfb takes the card by itself.
	unset __GLX_VENDOR_LIBRARY_NAME __NV_PRIME_RENDER_OFFLOAD
	xvfb-run -a -s "-screen 0 1280x720x24" node "$here/../shadow_pass_cap/run_web.mjs" --editor "$binary" --template "$web" --project "$project" --out "$out/web" || failed=1
fi
exit $failed
