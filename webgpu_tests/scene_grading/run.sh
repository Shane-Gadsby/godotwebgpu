#!/usr/bin/env bash
# Environment's scene grading (board task 1109): the colour grade in scene-linear light before the tone curve, on a chart
# of known colours, every control for the whole range and for shadows, midtones and highlights, against a numpy reference
# (model.py), in Forward+, Forward Mobile and Compatibility, and once with HDR output (peak 4). A neutral grade must be
# bit for bit the frame without one. A control run leaves the grade out and must fail. Runs on its own Xvfb.
#
#   ./run.sh [editor binary] [out dir]
#
# BEFORE=<an editor built without scene grading> also compares the ungraded frames with that build's, bit for bit.
# Exit 0 when every check passes.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
if [[ -z "${SG_IN_XVFB:-}" ]]; then
	SG_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
mkdir -p "$OUT"
rm -rf "$OUT/project"
cp -r "$HERE/project" "$OUT/project"
python3 "$HERE/model.py" gen "$OUT/project"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
status=0
render() { # editor, name, peak, extra user args, engine args...
	local editor="$1" name="$2" peak="$3" user="$4"
	shift 4
	rm -f "$OUT/$name.bin"
	GODOT_FORCE_OUTPUT_MAX_VALUE=$peak timeout 600 "$editor" --path "$OUT/project" "$@" --resolution 240x120 -- "--out=$OUT/$name.bin" $user >"$OUT/$name.log" 2>&1
	grep -q "^SG DONE" "$OUT/$name.log" || { echo "-- $name did not finish"; head -20 "$OUT/$name.log"; status=1; return 1; }
	if grep -E "SHADER ERROR|^ERROR" "$OUT/$name.log" | head -5 | grep .; then status=1; fi
}
check() { # name, args...
	local name="$1"
	shift
	echo "== $name"
	python3 "$HERE/model.py" check "$OUT/project/cases.json" "$OUT/$name.bin" "$@" >"$OUT/$name.check" || status=1
	grep -E "FAIL|checked" "$OUT/$name.check"
}
for method in forward_plus mobile compatibility; do
	driver=vulkan
	rm_name=$method
	if [[ $method == compatibility ]]; then driver=opengl3; rm_name=gl_compatibility; fi
	render "$EDITOR" $method 1 "" --rendering-driver $driver --rendering-method $rm_name || continue
	if [[ $method == compatibility ]]; then check $method --compatibility; else check $method; fi
	echo "== $method neutral"
	python3 "$HERE/model.py" same "$OUT/project/cases.json" "$OUT/$method.bin" "$OUT/$method.bin" off:neutral off:disabled_keeps_values || status=1
	if [[ -n "${BEFORE:-}" ]]; then
		echo "== $method against the build before"
		render "$BEFORE" ${method}_before 1 "--no-grade" --rendering-driver $driver --rendering-method $rm_name &&
			python3 "$HERE/model.py" same "$OUT/project/cases.json" "$OUT/$method.bin" "$OUT/${method}_before.bin" off custom_rec709_ungraded custom_acescg_ungraded || status=1
	fi
done
render "$EDITOR" forward_plus_hdr 4 "" --rendering-driver vulkan --rendering-method forward_plus && check forward_plus_hdr --peak 4
render "$EDITOR" control 1 "--no-grade" --rendering-driver vulkan --rendering-method forward_plus && {
	echo "== control: without the grade (must fail)"
	python3 "$HERE/model.py" check "$OUT/project/cases.json" "$OUT/control.bin" --expect-fail >"$OUT/control.check" || status=1
	tail -1 "$OUT/control.check"
}
[[ $status == 0 ]] && echo "SCENE_GRADING OK" || echo "SCENE_GRADING FAILED ($OUT)"
exit $status
