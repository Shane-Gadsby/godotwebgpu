#!/usr/bin/env bash
# GPU and CPU time of the shadow culling of mesh instance casters (TASKS.md 2.76), the normal path against gpu_driven_enabled,
# the two arms run in turn for several rounds because the GPU is shared:
#
#   ./bench_shadows.sh [editor binary] [rounds] -- <main.gd arguments of the scene>
#
# Three arms: gd=0 (the normal path), gd=1 without this feature (GODOT_GPU_DRIVEN_NO_SHADOW_OCCLUSION: mesh instance casters are
# left to the CPU's cull) and gd=1. Prints, per arm, the viewport's measured GPU time (the 10th percentile of each run's frames, then the best and the median over
# the rounds) and the CPU time of the render thread (the same). The 3D is drawn at 1920 x 1080 into a quarter-size window, because a
# full-size one on Xvfb measures the copy to Xvfb instead of the GPU (TASKS.md 3 trap 126). Example, the town of 441 nodes:
#   ./bench_shadows.sh "" 5 -- side=24 mm=0 view=lap speed=1.2
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
# The test makes no sound worth hearing: keep it off the real speakers.
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -x "$EDITOR" ]] || EDITOR="$REPO/bin/godot.linuxbsd.editor.x86_64"
ROUNDS="${2:-5}"
shift 2 || true
[[ "${1:-}" == "--" ]] && shift
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
for round in $(seq "$ROUNDS"); do
    for arm in "gd=0" "gd=1 quality=1 noshadow" "gd=1 quality=1"; do
        env_set=()
        [[ "$arm" == *noshadow* ]] && env_set=(GODOT_GPU_DRIVEN_NO_SHADOW_OCCLUSION=1)
        env "${env_set[@]}" "$EDITOR" --path "$HERE" --rendering-driver vulkan --resolution 480x270 -- frames=300 render=1920x1080 "$@" ${arm/noshadow/} 2>&1 | sed -n 's/^RESULT //p' | sed "s/^/${arm// /_} /" >>"$WORK/results.txt"
    done
done
python3 - "$WORK/results.txt" <<'PY'
import re, statistics, sys
rows = {}
for line in open(sys.argv[1]):
    arm, rest = line.split(" ", 1)
    kv = dict(re.findall(r"(\w+)=(\S+)", rest))
    rows.setdefault(arm, []).append(kv)
for arm, runs in rows.items():
    for key in ("gpu_ms_p10", "cpu_ms_p10", "gpu_ms_med", "cpu_ms_med"):
        v = [float(r[key]) for r in runs]
        print(f"{arm:18s} {key:11s} best {min(v):7.3f}  median {statistics.median(v):7.3f}  runs {len(v)}")
PY
