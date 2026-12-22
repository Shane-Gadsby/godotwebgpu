#!/usr/bin/env bash
# Interleaved A/B of the 2D light bench on a machine with a GPU (the media server): an engine without the 2D lighting work (BASE)
# against one with it (NEW), rows repeated and alternated, Forward+ on Vulkan and Compatibility on OpenGL, under Xvfb, no audio.
#   BASE=<editor> NEW=<editor> REPS=3 ./run_media.sh [out.txt]
# Rows are "lights shadow occluders normal texture_scale selection oi". The base engine ignores the two settings (it is "list order,
# order dependent"), so its rows are comparable with NEW's selection=1 oi=0 rows (the same pixels) and cost-compare with the others.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
BASE="${BASE:?}"; NEW="${NEW:?}"; REPS="${REPS:-3}"; OUT="${1:-/dev/stdout}"
# Compatibility under Xvfb is Mesa's software rasteriser (llvmpipe: Xvfb has no GLX for the card), so its times are a CPU's, not a
# GPU's (board task 562). GL=zink runs it on the real card instead, through Mesa's OpenGL-on-Vulkan layer.
GLENV=(); [[ "${GL:-}" == zink ]] && GLENV=(LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink)
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export XDG_CONFIG_HOME="$W/c" XDG_DATA_HOME="$W/d" XDG_CACHE_HOME="$W/k"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE" "$W/proj"; rm -f "$W/proj/run_media.sh"
for e in "$BASE" "$NEW"; do "$e" --headless --path "$W/proj" --import > /dev/null 2>&1; done
ROWS=(
	"0 0 0 0 1 1 0"
	"8 0 0 0 1 1 0"
	"15 1 60 0 1 1 0"
	"40 0 0 0 6 1 0"
	"40 0 0 0 6 0 0"
	"40 1 60 1 1 1 0"
	"15 0 0 1 1 1 0"
	"15 0 0 1 1 1 1"
)
run() { # label editor renderer row...
	local label="$1" ed="$2" r="$3"; shift 3
	local drv=vulkan meth=forward_plus
	[[ "$r" == compat ]] && { drv=opengl3; meth=gl_compatibility; }
	local line
	line="$(xvfb-run -a -s "-screen 0 1920x1080x24" env "${GLENV[@]}" "$ed" --path "$W/proj" --rendering-driver $drv --rendering-method $meth --audio-driver Dummy -- "$@" 2>&1 | grep '^RESULT' | head -1)"
	echo "$label $r | $* | ${line:-NO RESULT}" >> "$OUT"
}
for rep in $(seq "$REPS"); do
	for r in fplus compat; do
		for row in "${ROWS[@]}"; do
			run base "$BASE" $r $row
			run new "$NEW" $r $row
		done
	done
done
