#!/usr/bin/env bash
# 2D lighting phase 8, the GI passes (board task 545): project/main.gd builds each run's scene, the engine's capture, jump flood and
# cascade passes run, main.gd reads cascade 0 and the capture back, and check.py compares them with the formulas (a single emitter
# falls off as the geometry says, a thin wall blocks, the bilinear fix does something, GI off changes nothing).
#
#   run.sh [editor binary]     RENDERERS="forward_plus mobile compatibility" (default: all three), OUT=<scratch folder>,
#                              MUTATE=1 also proves each check can fail (check.py --mutate KIND, runs of the real engine)
#
# Opens windows: it runs under xvfb-run -a on a hidden display itself without a DISPLAY, never on the user's desktop. Hold the gpu
# lock (pb lock gpu --max 10m) around it: it renders for about half a minute per renderer. Exit 0 when every check passes.
# Forward+ and Mobile run the passes; Compatibility has none, so it only checks that nothing runs, that the pictures do not change
# and (here) that the warning is printed once.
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
	timeout 300 "$EDITOR" --path "$OUT/project" --rendering-driver "$driver" --rendering-method "$method" --resolution 640x360 --audio-driver Dummy \
		-- --out "$dir" >"$OUT/$renderer.log" 2>&1
	if [[ ! -f "$dir/result.json" ]]; then
		echo "FAIL $renderer: the fixture wrote no result.json (see $OUT/$renderer.log)"
		status=1
		continue
	fi
	python3 -I "$HERE/check.py" "$dir/result.json" --renderer "$renderer" || status=1
	if [[ "$renderer" == compatibility ]]; then
		# The Compatibility renderer warns once that it has no 2D GI, however many frames ask for it.
		warned=$(grep -c "2D global illumination .* not supported by the Compatibility renderer" "$OUT/$renderer.log" || true)
		if [[ "$warned" == 1 ]]; then echo "PASS compatibility warning: printed once"; else echo "FAIL compatibility warning: printed $warned times (want 1)"; status=1; fi
	fi
	if [[ -n "${MUTATE:-}" && "$renderer" != compatibility ]]; then
		for kind in falloff surface energy quarter leak gap fix_same fix_info capture_mode capture_bounce passes layout off_info off_pixels off_on empty c_formula c_physics c_strength c_zero c_off c_offhash c_mask1 c_mask3 c_wall c_tiles c_z c_normal c_normal_left l_none l_energy l_size l_sub l_off l_shadow o_wall o_line o_alpha0 o_mask0 o_light o_texel o_draws o_uploads o_stale c_leak; do
			python3 -I "$HERE/check.py" "$dir/result.json" --renderer "$renderer" --mutate "$kind" | tail -1 || status=1
		done
	fi
done
echo "renders and logs in $OUT"
exit $status
