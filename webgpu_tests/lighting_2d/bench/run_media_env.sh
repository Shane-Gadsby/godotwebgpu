#!/usr/bin/env bash
# Interleaved A/B of the phase 6 lighting environment's cost on a machine with a GPU (the media server, board task 543): an engine
# without it (BASE, a tree before phase 6) against one with it (NEW), Forward+ on Vulkan and Compatibility on OpenGL, under Xvfb, no audio.
#   BASE=<editor> NEW=<editor> REPS=3 ./run_media_env.sh [out.txt]
# Rows are "lights shadow occluders normal texture_scale selection oi environment" (see main.gd). The base engine has no environment node,
# so its rows ignore the last argument and are the control for NEW's "none" and "off" rows.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
BASE="${BASE:?}"; NEW="${NEW:?}"; REPS="${REPS:-3}"; OUT="${1:-/dev/stdout}"
# Compatibility under Xvfb is Mesa's software rasteriser (llvmpipe: Xvfb has no GLX for the card), so its times are a CPU's, not a
# GPU's (board task 562). GL=zink runs it on the real card instead, through Mesa's OpenGL-on-Vulkan layer.
GLENV=(); [[ "${GL:-}" == zink ]] && GLENV=(LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink)
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export XDG_CONFIG_HOME="$W/c" XDG_DATA_HOME="$W/d" XDG_CACHE_HOME="$W/k"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE" "$W/proj"; rm -f "$W/proj/run_media.sh" "$W/proj/run_media_env.sh"
for e in "$BASE" "$NEW"; do "$e" --headless --path "$W/proj" --import > /dev/null 2>&1; done
# 15 shadow lights of texture_scale 2 (a 512 px footprint) and 60 occluders over 510 sprites.
ROWS=(
	"15 1 60 0 2 1 0 none"
	"15 1 60 0 2 1 0 off"
	"15 1 60 0 2 1 0 offv"
	"15 1 60 0 2 1 0 ao"
	"15 1 60 0 2 1 0 beam"
	"15 1 60 0 2 1 0 dust"
	"15 1 60 0 2 1 0 both"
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
			case "$row" in *" none"|*" off"|*" offv") run base "$BASE" $r $row;; esac
			run new "$NEW" $r $row
		done
	done
done
