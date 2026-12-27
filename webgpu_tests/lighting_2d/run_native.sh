#!/usr/bin/env bash
# 2D lighting pixel tests, natively (board tasks 538 and 537, webgpu_site/LIGHTING_2D_DESIGN.md): project/main.gd renders every
# run of the fixture (point lights, shadows, normal maps, blend modes, a directional light, more lights than an item can draw,
# the Lighten blend) and check.py compares the images with refs/<renderer>/, with each other, and the lights-dropped count.
# particles/ is a second project: GPUParticles2D colliding with the SDF (task 1036).
# Compatibility's shadow runs must also match refs/forward_plus to within 3 levels (--parity, task 1013).
#
#   run_native.sh [editor binary]     RENDERERS="forward_plus mobile compatibility" (default: all three), ONLY=run,run narrows it,
#                                     OUT=<scratch folder>, MUTATE=1 also proves each check can fail, RECORD=1 writes the
#                                     renders into refs/ instead of checking them (do that only with an editor whose renders
#                                     you mean to keep, and read them first)
#
# Compatibility's references are the NVIDIA driver's (under Xvfb GLX is llvmpipe, which rounds otherwise), so with an NVIDIA
# card the Compatibility pass asks for it by the two offload variables, and it refuses a software rasteriser: llvmpipe's
# blending rounds by up to 4 levels, and two contact shadow runs place a step of the shadow map's aliasing a row apart (task
# 1036). The ambient occlusion runs do match on llvmpipe, and are also rendered on it, twice (task 1036):
# compatibility_software with the SDF in a half float texture, and compatibility_packed on OpenGL ES without
# EXT_color_buffer_float, where the SDF is packed into RGBA8. llvmpipe filters in 8 bits, as a weak GPU may, which puts rings
# in them if the packed SDF is filtered by the sampler.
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
rm -rf "$OUT/project" "$OUT/particles" && cp -r "$HERE/project" "$OUT/project" && cp -r "$HERE/particles" "$OUT/particles"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
"$EDITOR" --headless --path "$OUT/particles" --import >/dev/null 2>&1 || true
status=0
renderers="${RENDERERS:-forward_plus mobile compatibility}"
# Only with the whole fixture: ONLY narrows what is rendered already, and RECORD writes the references.
if [[ " $renderers " == *" compatibility "* && -z "${ONLY:-}${RECORD:-}" ]]; then
	renderers="$renderers compatibility_software compatibility_packed"
fi
SOFTWARE_RUNS=env_base,lit,ao_on,ao_lit,ao_zoom,ao_two,ao_two_removed,ao_subviewport,ao_hud,tiled_ao
for renderer in $renderers; do
	driver=vulkan
	method=$renderer
	if [[ "$renderer" == compatibility ]]; then
		driver=opengl3
		method=gl_compatibility
	fi
	only="${ONLY:-}"
	refs="$HERE/refs/$renderer"
	gl_env=()
	if [[ "$renderer" == compatibility ]] && nvidia-smi -L >/dev/null 2>&1; then
		gl_env=(env __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1)
	fi
	if [[ "$renderer" == compatibility_software || "$renderer" == compatibility_packed ]]; then
		driver=opengl3
		method=gl_compatibility
		only=$SOFTWARE_RUNS
		refs="$HERE/refs/compatibility"
		gl_env=(env __GLX_VENDOR_LIBRARY_NAME=mesa LIBGL_ALWAYS_SOFTWARE=1)
	fi
	if [[ "$renderer" == compatibility_packed ]]; then
		driver=opengl3_es
		gl_env+=(__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
			"MESA_EXTENSION_OVERRIDE=-GL_EXT_color_buffer_float -GL_EXT_color_buffer_half_float")
	fi
	echo "== $renderer"
	dir="$OUT/$renderer"
	rm -rf "$dir"
	"${gl_env[@]}" "$EDITOR" --path "$OUT/project" --rendering-driver "$driver" --rendering-method "$method" --resolution 640x360 --audio-driver Dummy \
		-- --out "$dir" ${only:+--only "$only"} >"$OUT/$renderer.log" 2>&1
	if [[ ! -f "$dir/stats.json" ]]; then
		echo "FAIL $renderer: the fixture wrote no stats.json (see $OUT/$renderer.log)"
		status=1
		continue
	fi
	software=$(grep -c -i -m1 "Using Device:.*\(llvmpipe\|softpipe\|swrast\)" "$OUT/$renderer.log" || true)
	if [[ "$renderer" == compatibility && "$software" != 0 ]]; then
		echo "FAIL $renderer: OpenGL ran on a software rasteriser, whose renders the references cannot be compared with (task 1036). Run it on a GPU: with NVIDIA, __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1 (this script sets them when nvidia-smi works)"
		status=1
		continue
	fi
	if [[ "$renderer" == compatibility_software || "$renderer" == compatibility_packed ]] && [[ "$software" == 0 ]]; then
		echo "SKIP $renderer: no software OpenGL here (see $OUT/$renderer.log)"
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
	python3 -I "$HERE/check.py" "$dir" --refs "$refs" "${parity[@]}" ${only:+--only "$only"} || status=1
	# GPUParticles2D against the 2D SDF (task 1036), in its own project: it asserts for itself, without references.
	if [[ -z "${ONLY:-}" ]]; then
		if ! "${gl_env[@]}" timeout 120 "$EDITOR" --path "$OUT/particles" --rendering-driver "$driver" --rendering-method "$method" --resolution 640x360 --audio-driver Dummy --fixed-fps 60 \
			>"$OUT/$renderer-particles.log" 2>&1; then
			status=1
			grep -q "^FAIL particles" "$OUT/$renderer-particles.log" || echo "FAIL $renderer: the particles scene did not finish (see $OUT/$renderer-particles.log)"
		fi
		grep "^PASS particles\|^FAIL particles" "$OUT/$renderer-particles.log" || true
	fi
	# The warning for lights dropped past the per-item limit is printed once, however many frames drop some.
	warned=$(grep -c "2D lighting: a canvas item" "$OUT/$renderer.log" || true)
	if [[ -z "$only" ]]; then
		if [[ "$warned" == 1 ]]; then echo "PASS dropped-light warning: printed once"; else echo "FAIL dropped-light warning: printed $warned times (want 1)"; status=1; fi
	fi
	if [[ -z "$only" ]]; then
		tile_warned=$(grep -c "2D lighting: a screen tile" "$OUT/$renderer.log" || true)
		if [[ "$tile_warned" == 1 ]]; then echo "PASS tile-overflow warning: printed once"; else echo "FAIL tile-overflow warning: printed $tile_warned times (want 1)"; status=1; fi
	fi
	if [[ -n "${MUTATE:-}" && -z "$only" ]]; then
		for kind in ref order cap directional lighten stats single_mix ao punch nearest subviewport beam shadow dust beam_shape beam_off beam_energy beam_energy_leak contact_width contact_fixed contact_leak contact_post contact_noise contact_steps contact_seam contact_directional emission_energy emission_texel emission_shader emission_tex emission_alpha emission_leak emission_lit tiled_scene tiled_mask tiled_z tiled_stats tiled_off tiled_drop tiled_nodrop tiled_cap; do
			python3 -I "$HERE/check.py" "$dir" --refs "$HERE/refs/$renderer" --mutate "$kind" | tail -1 || status=1
		done
		if [[ $renderer == compatibility ]]; then
			for kind in parity bias; do
				python3 -I "$HERE/check.py" "$dir" "${parity[@]}" --refs "$HERE/refs/$renderer" --mutate "$kind" | tail -1 || status=1
			done
		fi
	fi
done
echo "renders and logs in $OUT"
exit $status
