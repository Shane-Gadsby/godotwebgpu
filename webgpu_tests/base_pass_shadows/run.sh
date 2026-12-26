#!/usr/bin/env bash
# Compatibility renderer, task 845: every shadowed light is lit in the one base pass. 200 objects under 1, 2, 4 and 8 shadowed
# omni and spot lamps and a sun: draw calls (one per object, plus the depth pre-pass) and pictures against Forward+'s. The
# case with a material of many textures runs out of texture units, so some lamps keep an additive pass.
#
#   run.sh [--binary <godot>] [--web <web_webgl template zip>] [--out <dir>]
#
# Needs the real card, under Xvfb, under a minute. --web also exports with a WebGL 2 template and runs in system Chrome.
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
export XDG_CONFIG_HOME="$out/config" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
failed=0
# run <name> <method> <driver> <cases>. A new data folder each time: a kept shader cache would hide the compiles.
run() {
	local name="$1" method="$2" driver="$3" cases="$4" log="$out/$1.log"
	mkdir -p "$out/$name"
	rm -rf "$out/$name/data"
	XDG_DATA_HOME="$out/$name/data" xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy \
			--rendering-method "$method" --rendering-driver "$driver" -- "--cases=$cases" "--out=$out/$name" --textures=27 >"$log" 2>&1 || true
	echo "== $name"
	grep -E "^(case|DONE|ERROR|SCRIPT ERROR)|Using Device" "$log" || true
	grep -q "^DONE" "$log" || failed=1
	if grep -qE "^(SCRIPT )?ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
}
# draws <log> <case> <eq|gt> <count>
draws() {
	local got
	got="$(sed -n "s/^case $2: draws \([0-9]*\) .*/\1/p" "$out/$1.log")"
	if [ -n "$got" ] && { { [ "$3" = eq ] && [ "$got" -eq "$4" ]; } || { [ "$3" = gt ] && [ "$got" -gt "$4" ]; }; }; then
		echo "check $1 $2 draws: ok ($got)"
	else
		echo "check $1 $2 draws: BAD (${got:-none}, wanted $3 $4)"
		failed=1
	fi
}
"$binary" --headless --path "$project" --import >/dev/null 2>&1

cases=1s,2s,4s,8s,4,4st
run compatibility gl_compatibility opengl3 $cases
run forward_plus forward_plus vulkan $cases,8p
# With a sun, its 200 shadow casters are counted too.
for case in 1s 2s 4s 8s; do draws compatibility $case eq 400; done
draws compatibility 4 eq 200
# Desktop GL has 32 texture units: 27 textures leave room for two of the four lamps.
draws compatibility 4st gt 400
# Above the default cap of four lamps an object's further ones are unshadowed, which Forward+ does not do.
python3 "$here/compare.py" "$out/compatibility" "$out/forward_plus" 1s 2s 4s 4 4st+ || failed=1
printf '[rendering]\nlimits/opengl/max_shadowed_lights_per_object=8\n' >"$project/override.cfg"
run cap8 gl_compatibility opengl3 8s,8p
draws cap8 8s eq 400
draws cap8 8p eq 200
python3 "$here/compare.py" "$out/cap8" "$out/forward_plus" 8s 8p || failed=1
rm "$project/override.cfg"
if [ -n "$web" ]; then
	echo "== web (WebGL 2)"
	xvfb-run -a -s "-screen 0 1280x720x24" node "$here/run_web.mjs" --editor "$binary" --template "$web" --project "$project" --out "$out/web" || failed=1
	python3 "$here/compare.py" "$out/web" "$out/forward_plus" 1s 2s 4s 4 4st || failed=1
fi
[ $failed -eq 0 ] && echo "RESULT PASS" || echo "RESULT FAIL"
exit $failed
