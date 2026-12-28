#!/usr/bin/env bash
# Oversized temporal upscaler history (Viewport.scaling_3d_history_scale, board task 1098) and the cinematic preset
# (task 1096) on native Vulkan Forward+: flicker and PSNR of a still scene of thin detail at history 1.0, 1.5 and 2.0,
# against a supersampled reference; the preset changes the frame and sets the history scale of its tier.
#
#   webgpu_tests/history_scale/run.sh [<editor>] [<out_dir>]      a real GPU (hold `pb lock gpu`), about 1 minute
#
# Prints HISTORY_SCALE OK or HISTORY_SCALE FAILED.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
OUT="${2:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
rm -rf "$OUT/project"
cp -r "$HERE/project" "$OUT/project"
timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$OUT/project" --rendering-driver vulkan --resolution 1280x720 \
	--fixed-fps 60 -- --out="$OUT" >"$OUT/log.txt" 2>&1
status=$?
grep -E "^(MODE|  ok|  FAIL|HISTORY_SCALE)|Vulkan API|ERROR" "$OUT/log.txt"
if grep -qE "^(SCRIPT )?ERROR" "$OUT/log.txt"; then
	echo "FAIL: errors in the log ($OUT/log.txt)"
	echo "HISTORY_SCALE FAILED"
	exit 1
fi
[[ $status == 0 ]] || { echo "exit $status ($OUT/log.txt)"; exit $status; }
grep -q "^HISTORY_SCALE OK" "$OUT/log.txt"
