#!/usr/bin/env bash
# 2D lighting pixel tests, natively (board tasks 538 and 537, webgpu_site/LIGHTING_2D_DESIGN.md): project/main.gd renders every
# run of the fixture (point lights, shadows, normal maps, blend modes, a directional light, more lights than an item can draw,
# the Lighten blend) and check.py compares the images with refs/<renderer>/, with each other, and the lights-dropped count.
# Compatibility's shadow runs must also match refs/forward_plus to within 3 levels (--parity, task 1013).
#
#   run_native.sh [editor binary]     RENDERERS="forward_plus mobile compatibility" (default: all three), ONLY=run,run narrows it,
#                                     OUT=<scratch folder>, MUTATE=1 also proves each check can fail, RECORD=1 writes the
#                                     renders into refs/ instead of checking them (do that only with an editor whose renders
#                                     you mean to keep, and read them first)
#
# Opens windows: run it under xvfb-run -a -s "-screen 0 1280x720x24" (it does that itself without a DISPLAY), never on the
# user's desktop. Exit 0 when every check passes.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
	exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
mkdir -p "$OUT/config" "$OUT/data" "$OUT/cache"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
rm -rf "$OUT/project" && cp -r "$HERE/project" "$OUT/project"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
status=0
for renderer in ${RENDERERS:-forward_plus mobile compatibility}; do
	driver=vulkan
	method=$renderer
	if [[ "$renderer" == compatibility ]]; then
		driver=opengl3
		method=gl_compatibility
	fi
	echo "== $renderer"
	dir="$OUT/$renderer"
	rm -rf "$dir"
	"$EDITOR" --path "$OUT/project" --rendering-driver "$driver" --rendering-method "$method" --resolution 640x360 --audio-driver Dummy \
		-- --out "$dir" ${ONLY:+--only "$ONLY"} >"$OUT/$renderer.log" 2>&1
	if [[ ! -f "$dir/stats.json" ]]; then
		echo "FAIL $renderer: the fixture wrote no stats.json (see $OUT/$renderer.log)"
		status=1
		continue
	fi
	if [[ -n "${RECORD:-}" ]]; then
		mkdir -p "$HERE/refs/$renderer"
		cp "$dir"/*.png "$HERE/refs/$renderer/"
		echo "recorded $(ls "$dir"/*.png | wc -l) images into refs/$renderer"
		continue
	fi
	parity=()
	[[ "$renderer" == compatibility ]] && parity=(--parity "$HERE/refs/forward_plus")
	python3 -I "$HERE/check.py" "$dir" --refs "$HERE/refs/$renderer" "${parity[@]}" ${ONLY:+--only "$ONLY"} || status=1
	# The warning for lights dropped past the per-item limit is printed once, however many frames drop some.
	warned=$(grep -c "2D lighting: a canvas item" "$OUT/$renderer.log" || true)
	if [[ -z "${ONLY:-}" ]]; then
		if [[ "$warned" == 1 ]]; then echo "PASS dropped-light warning: printed once"; else echo "FAIL dropped-light warning: printed $warned times (want 1)"; status=1; fi
	fi
	if [[ -z "${ONLY:-}" ]]; then
		# Tiled lights (task 546): the Compatibility renderer says once that it has none, the others say once that a full tile drops lights.
		if [[ "$renderer" == compatibility ]]; then
			unsupported=$(grep -c "tiled_lights is on, but the Compatibility renderer" "$OUT/$renderer.log" || true)
			if [[ "$unsupported" == 1 ]]; then echo "PASS tiled lights warning: printed once"; else echo "FAIL tiled lights warning: printed $unsupported times (want 1)"; status=1; fi
		else
			tile_warned=$(grep -c "2D lighting: a screen tile" "$OUT/$renderer.log" || true)
			if [[ "$tile_warned" == 1 ]]; then echo "PASS tile-overflow warning: printed once"; else echo "FAIL tile-overflow warning: printed $tile_warned times (want 1)"; status=1; fi
		fi
	fi
	if [[ -n "${MUTATE:-}" && -z "${ONLY:-}" ]]; then
		for kind in ref order cap directional lighten stats single_mix ao punch nearest subviewport beam shadow dust beam_shape beam_off beam_energy beam_energy_leak contact_width contact_fixed contact_leak contact_post contact_noise contact_steps contact_seam contact_directional emission_energy emission_texel emission_shader emission_tex emission_alpha emission_leak emission_lit tiled_scene tiled_mask tiled_z tiled_stats $([[ $renderer == compatibility ]] && echo tiled_compat || echo tiled_off tiled_drop tiled_nodrop tiled_cap); do
			python3 -I "$HERE/check.py" "$dir" --refs "$HERE/refs/$renderer" --mutate "$kind" | tail -1 || status=1
		done
		if [[ $renderer == compatibility ]]; then
			python3 -I "$HERE/check.py" "$dir" "${parity[@]}" --refs "$HERE/refs/$renderer" --mutate parity | tail -1 || status=1
		fi
	fi
done
echo "renders and logs in $OUT"
exit $status
