#!/usr/bin/env bash
# Alpha to coverage cut-outs under FSR 2 and FSR 3 (board task 1166) on native Vulkan Forward+: a bush of them flickers
# and looks as the same bush without alpha to coverage, still and moving, and keeps its feathered edges without an
# upscaler.
#
#   webgpu_tests/a2c_temporal/run.sh [<editor>] [<out_dir>]      a real GPU (hold `pb lock gpu`), about 2 minutes
#
# Prints A2C_TEMPORAL OK or A2C_TEMPORAL FAILED.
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
grep -E "^(MODE|  ok|  FAIL|A2C_TEMPORAL)|Vulkan API|ERROR" "$OUT/log.txt"
if grep -qE "^(SCRIPT )?ERROR" "$OUT/log.txt"; then
	echo "FAIL: errors in the log ($OUT/log.txt)"
	echo "A2C_TEMPORAL FAILED"
	exit 1
fi
[[ $status == 0 ]] || { echo "exit $status ($OUT/log.txt)"; exit $status; }
grep -q "^A2C_TEMPORAL OK" "$OUT/log.txt"
