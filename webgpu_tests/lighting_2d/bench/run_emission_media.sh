#!/usr/bin/env bash
# Interleaved A/B of phase 5's emission cost on a machine with a GPU (the media server, board task 542): an engine without it (BASE, a
# tree before phase 5) against one with it (NEW), Forward+ on Vulkan and Compatibility on OpenGL, under Xvfb, no audio.
#   BASE=<editor> NEW=<editor> REPS=3 ./run_emission_media.sh [out.txt]
# Rows are "lights shadow occluders normal texture_scale selection oi emission" (see main.gd): 510 sprites under 15 lights, as a plain
# CanvasTexture (emit_none: the control), with an emission map (emit_map: one more texture tap per pixel) and with a shader that writes
# EMISSION (emit_shader). The base engine has no emission, so it runs emit_none only: that row against NEW's emit_none is what the
# new branch and binding cost items without emission (should be nothing), and emit_map / emit_shader against emit_none is what
# using it costs. NOT MEASURED when this file was written: the media-gpu lock was on hold (board task 542).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
BASE="${BASE:?}"; NEW="${NEW:?}"; REPS="${REPS:-3}"; OUT="${1:-/dev/stdout}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export XDG_CONFIG_HOME="$W/c" XDG_DATA_HOME="$W/d" XDG_CACHE_HOME="$W/k"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE" "$W/proj"; rm -f "$W/proj"/run_*.sh
for e in "$BASE" "$NEW"; do "$e" --headless --path "$W/proj" --import > /dev/null 2>&1; done
ROWS=(
	"15 1 60 0 2 1 0 emit_none"
	"15 1 60 0 2 1 0 emit_map"
	"15 1 60 0 2 1 0 emit_shader"
	"15 1 60 1 2 1 0 emit_none"
	"15 1 60 1 2 1 0 emit_map"
)
run() { # label editor renderer row...
	local label="$1" ed="$2" r="$3"; shift 3
	local drv=vulkan meth=forward_plus
	[[ "$r" == compat ]] && { drv=opengl3; meth=gl_compatibility; }
	local line
	line="$(xvfb-run -a -s "-screen 0 1920x1080x24" "$ed" --path "$W/proj" --rendering-driver $drv --rendering-method $meth --audio-driver Dummy -- "$@" 2>&1 | grep '^RESULT' | head -1)"
	echo "$label $r | $* | ${line:-NO RESULT}" >> "$OUT"
}
for rep in $(seq "$REPS"); do
	for r in fplus compat; do
		for row in "${ROWS[@]}"; do
			case "$row" in *" emit_none") run base "$BASE" $r $row;; esac
			run new "$NEW" $r $row
		done
	done
done
