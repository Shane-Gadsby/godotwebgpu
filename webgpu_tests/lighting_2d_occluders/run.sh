#!/usr/bin/env bash
# TileMapLayer.occlusion_merge as pixels (board task 539, webgpu_site/LIGHTING_2D_DESIGN.md phase 4): merged tile
# occluders draw exactly the outline of the union, unmerged ones show seams with culling on, and merging off draws
# the same pixels as a build without the feature. Windowed under Xvfb on Vulkan.
# Usage: run.sh [godot binary] ; BASELINE=<binary without occlusion_merge> adds the "off is pixel identical" check.
# About 1 minute. Writes the screenshots to $OUT (default a temp folder, printed).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
OUT="${OUT:-$WORK/shots}"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT" "$WORK/home"
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="lighting_2d_occluders"\n[display]\nwindow/size/viewport_width=800\nwindow/size/viewport_height=450\nwindow/vsync/vsync_mode=0\n[rendering]\nrenderer/rendering_method="forward_plus"\n' > "$WORK/project.godot"

# One run, in a hidden display, with throwaway editor config and no audio.
run() { # binary out_dir
	XDG_CONFIG_HOME="$WORK/home/config" XDG_DATA_HOME="$WORK/home/data" XDG_CACHE_HOME="$WORK/home/cache" \
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$1" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
		-s main.gd -- "out=$2" 2>&1
}
log="$WORK/run.log"
run "$GODOT" "$OUT" > "$log"
rc=$?
grep -E '^(ARM|INFO|ok|FAIL|RESULT)' "$log"
grep -m5 'SCRIPT ERROR\|SHADER ERROR' "$log" && rc=1
fail=$rc

if [[ -n "${BASELINE:-}" ]]; then
	mkdir -p "$WORK/base"
	run "$BASELINE" "$WORK/base" > "$WORK/base.log"
	same=1
	for f in "$WORK"/base/*_unmerged.png; do
		n="$(basename "$f")"
		if ! cmp -s "$f" "$OUT/$n"; then echo "FAIL baseline differs: $n"; same=0; fail=1; fi
	done
	[[ $same == 1 ]] && echo "ok   merge off is byte identical to the baseline build in all $(ls "$WORK"/base/*_unmerged.png | wc -l) unmerged renders"
fi
[[ -n "${KEEP_SHOTS:-}" ]] && echo "shots in $OUT"
[[ $fail == 0 ]] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
