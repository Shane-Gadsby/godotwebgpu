#!/usr/bin/env bash
# SSAO and SSIL darken an alpha to coverage cut-out, drawn in the alpha pass, as they darken an opaque surface (board
# task 1203: a character read 10 to 18% brighter with MSAA than under FSR 2 and 3, which draw such cut-outs with the
# opaque surfaces). Blended and fading surfaces are left as they were. Native Vulkan Forward+.
#
#   webgpu_tests/screen_effects_alpha_pass/run.sh [<editor>] [<out_dir>]      a real GPU (hold `pb lock gpu`), under 1 minute
#
# Prints SCREEN_EFFECTS_ALPHA_PASS OK or SCREEN_EFFECTS_ALPHA_PASS FAILED.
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
grep -E "^(MODE|  ok|  FAIL|SCREEN_EFFECTS_ALPHA_PASS)|Vulkan API|ERROR" "$OUT/log.txt"
if grep -qE "^(SCRIPT )?ERROR" "$OUT/log.txt"; then
	echo "FAIL: errors in the log ($OUT/log.txt)"
	echo "SCREEN_EFFECTS_ALPHA_PASS FAILED"
	exit 1
fi
[[ $status == 0 ]] || { echo "exit $status ($OUT/log.txt)"; exit $status; }
grep -q "^SCREEN_EFFECTS_ALPHA_PASS OK" "$OUT/log.txt"
