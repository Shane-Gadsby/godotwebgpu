#!/usr/bin/env bash
# FSR 3's two exposed tuning constants (rendering/scaling_3d/fsr3_reactiveness_scale and
# fsr3_accumulation_added_per_frame, board task 1099) on native Vulkan Forward+: each cuts the flicker of a still bush of
# see-through leaves, and the accumulation default (1.0, not AMD's 1/3) flickers less than AMD's value.
#
#   webgpu_tests/fsr3_keys/run.sh [<editor>] [<out_dir>]      a real GPU (hold `pb lock gpu`), about 1 minute
#
# Prints FSR3_KEYS OK or FSR3_KEYS FAILED.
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
	--fixed-fps 60 >"$OUT/log.txt" 2>&1
status=$?
grep -E "^(MODE|  ok|  FAIL|FSR3_KEYS)|Vulkan API|ERROR" "$OUT/log.txt"
if grep -qE "^(SCRIPT )?ERROR" "$OUT/log.txt"; then
	echo "FAIL: errors in the log ($OUT/log.txt)"
	echo "FSR3_KEYS FAILED"
	exit 1
fi
[[ $status == 0 ]] || { echo "exit $status ($OUT/log.txt)"; exit $status; }
grep -q "^FSR3_KEYS OK" "$OUT/log.txt"
