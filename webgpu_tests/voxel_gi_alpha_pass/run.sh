#!/usr/bin/env bash
# A VoxelGI looks the same to the alpha pass (cut-outs, alpha blending) as to the opaque pass, inside its volume and in
# front of it (board task 1194: a character drawn in the alpha pass went black in a doorway outside the volume, and
# FSR 2 and 3, which draw such cut-outs with the opaque surfaces, showed it lit). Native Vulkan Forward+.
#
#   webgpu_tests/voxel_gi_alpha_pass/run.sh [<editor>] [<out_dir>]      a real GPU (hold `pb lock gpu`), under 1 minute
#
# Prints VOXEL_GI_ALPHA_PASS OK or VOXEL_GI_ALPHA_PASS FAILED.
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
grep -E "^(MODE|  ok|  FAIL|VOXEL_GI_ALPHA_PASS)|Vulkan API|ERROR" "$OUT/log.txt"
if grep -qE "^(SCRIPT )?ERROR" "$OUT/log.txt"; then
	echo "FAIL: errors in the log ($OUT/log.txt)"
	echo "VOXEL_GI_ALPHA_PASS FAILED"
	exit 1
fi
[[ $status == 0 ]] || { echo "exit $status ($OUT/log.txt)"; exit $status; }
grep -q "^VOXEL_GI_ALPHA_PASS OK" "$OUT/log.txt"
