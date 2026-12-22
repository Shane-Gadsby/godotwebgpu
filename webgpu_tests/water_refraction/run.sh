#!/usr/bin/env bash
# WaterSurface3D refraction (board task 566), native Vulkan Forward+ in a window (a hidden Xvfb display when there is no
# DISPLAY). refraction_core.gd draws flat water and waves from a low, a high and a level camera with refraction_strength 0
# and then raised: flat water must not change the picture of the seabed (no shift when the camera pitches, no band at the
# screen edge), waves must. Run it against a binary built before the fix and it fails on all three flat cases
# (they shift, even level: flat water has a view space normal of (0, 1) there); that is the proof the check can fail.
# Usage: run.sh [godot binary]      OUT_DIR=<dir> keeps the stills      (also STRENGTH, FLAT_TOL, WAVE_MIN, see refraction_core.gd)
# Hold the local gpu lock around it when the GPU is shared.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-}"
if [[ -z "$GODOT" ]]; then
	for c in "$ROOT/bin/godot.linuxbsd.editor.dev.x86_64" "$ROOT/bin/godot.linuxbsd.editor.x86_64"; do
		[[ -x "$c" ]] && GODOT="$c" && break
	done
fi
[[ -x "$GODOT" ]] || { echo "no editor binary (pass one as the first argument)"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/refraction.gd "$HERE"/refraction_core.gd "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="water_refraction"\n[rendering]\nwater/quality=2\nwater/underwater_effect=false\n' > "$WORK/project.godot"
[[ -n "${OUT_DIR:-}" ]] && mkdir -p "$OUT_DIR"
# An editor-launching test never touches the user's editor settings.
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
runner=()
if [[ -z "${DISPLAY:-}" ]]; then
	command -v xvfb-run > /dev/null || { echo "SKIP needs a display or xvfb-run"; exit 0; }
	runner=(xvfb-run -a -s "-screen 0 1600x1000x24")
fi
timeout 600 "${runner[@]}" "$GODOT" --rendering-driver vulkan --resolution 960x540 --path "$WORK" -s refraction.gd 2>&1 | grep -E '^(RESULT|CHECK)|ERROR|SCRIPT ERROR'
exit "${PIPESTATUS[0]}"
