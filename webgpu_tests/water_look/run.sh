#!/usr/bin/env bash
# A scene for looking at the WaterSurface3D sea and its shore (TASKS.md 2.79, 2.83, 2.84) on native Vulkan Forward+: a sea,
# a sloping beach (optionally with SandMaterial3D's shader), rocks, a pier and a buoy that rides get_height_at().
#
#   ./run.sh <name> [arguments for main.gd]      needs a display (or runs itself under xvfb-run) and a GPU
#
# Arguments (after the name), see the top of main.gd: --state=calm|choppy|storm  --quality=0..3  --off  --shots=a,b,c (named
# camera poses: horizon, close, shore, low, sun, sunlow, sunclose, sand1..3)  --video=N (N frames of the first pose, with
# --fixed-fps 30 for steady time)  --bench=N (GPU and wall times)  --set=property:value,...  (any WaterSurface3D property)
# --sun_elev=degrees  --sand=<path to a spatial shader> (the beach wears it)  --slopes (the spectrum's slope variance against
# the slope texture the GPU wrote)  --dumpshore (the shore maps as pictures)  --out=<directory>.
# GODOT_WATER_SHADER=<file> replaces the sea's surface shader, GODOT_SAND_SHADER=<file> the sand's, for tuning a look
# without relinking.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}"
[[ -x "$EDITOR" ]] || EDITOR="$REPO/bin/godot.linuxbsd.editor.x86_64"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
NAME="${1:?a name for the log}"
shift
if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
	exec xvfb-run -a -s "-screen 0 ${RES:-1280x720}x24" "$0" "$NAME" "$@"
fi
cd "$HERE"
"$EDITOR" --path . --resolution "${RES:-1280x720}" ${ENGINE_ARGS:-} res://main.tscn -- "$@" 2>&1 | tee "/tmp/water_look_${NAME}.log" | grep -E "saved|BENCH|WALL|VERIFY|SLOPES|DUMP|ERROR|SCRIPT" || true
