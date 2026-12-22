#!/usr/bin/env bash
# Cost of the 2D shadow filters (board task 541, webgpu_site/LIGHTING_2D_DESIGN.md phase 3) on a machine with a GPU (the media
# server): None, PCF5, PCF13 and Contact at 1, 8 and 15 shadowing lights that all reach every sprite (texture_scale 6, 60 occluders),
# interleaved and repeated, on Forward+ (Vulkan) and Compatibility (OpenGL), under Xvfb with no audio. One engine, the new one.
#   NEW=<editor> [BASE=<editor without the filter>] REPS=3 ./run_filters_media.sh [out.txt]
#   RENDERERS="fplus compat"  LIGHTS="1 8 15"  FILTERS="0 1 2 3"
# With BASE, the filters it has (0 to 2) also run on it, each after the new engine's, to show the shader's other paths cost the same.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
NEW="${NEW:?}"; REPS="${REPS:-3}"; OUT="${1:-/dev/stdout}"
# Compatibility under Xvfb is Mesa's software rasteriser (llvmpipe: Xvfb has no GLX for the card), so its times are a CPU's, not a
# GPU's (board task 562). GL=zink runs it on the real card instead, through Mesa's OpenGL-on-Vulkan layer.
GLENV=(); [[ "${GL:-}" == zink ]] && GLENV=(LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink)
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export XDG_CONFIG_HOME="$W/c" XDG_DATA_HOME="$W/d" XDG_CACHE_HOME="$W/k"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE" "$W/proj"; rm -f "$W/proj/run_media.sh" "$W/proj/run_filters_media.sh"
"$NEW" --headless --path "$W/proj" --import > /dev/null 2>&1
[[ -n "${BASE:-}" ]] && "$BASE" --headless --path "$W/proj" --import > /dev/null 2>&1
for rep in $(seq "$REPS"); do
	for r in ${RENDERERS:-fplus compat}; do
		drv=vulkan; meth=forward_plus
		[[ "$r" == compat ]] && { drv=opengl3; meth=gl_compatibility; }
		for n in ${LIGHTS:-1 8 15}; do
			for f in ${FILTERS:-0 1 2 3}; do
				for who in new base; do
					ed="$NEW"
					if [[ $who == base ]]; then
						[[ -n "${BASE:-}" && $f -le 2 ]] || continue
						ed="$BASE"
					fi
					line="$(xvfb-run -a -s "-screen 0 1920x1080x24" env "${GLENV[@]}" "$ed" --path "$W/proj" --rendering-driver $drv --rendering-method $meth --audio-driver Dummy -- $n 1 60 0 6 0 0 $f 12 2>&1 | grep '^RESULT' | head -1)"
					echo "$who $r | filter $f | ${line:-NO RESULT}" >> "$OUT"
				done
			done
		done
	done
done
