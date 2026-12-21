#!/usr/bin/env bash
# PointLight2D.shape (board task 540): the footprint of every shape against the formula, in a window under Xvfb on native
# Vulkan Forward+ (or --compat for OpenGL), and a check that an old textured light draws the same as before the change.
#
#   run.sh [godot binary]                  the pixel checks
#   run.sh [godot binary] looks            + the looks (shadows and normal maps) into $OUT
#   BASELINE=<binary from the unchanged tree> run.sh [godot binary] identical
#                                         renders the legacy scene with both and compares every pixel
# OUT=<folder> keeps screenshots. COMPAT=1 runs the OpenGL renderer, MOBILE=1 Forward Mobile. The web (WebGPU) tier is not run here: export
# project/main.tscn with the fork's web template and compare, as webgpu_tests/forward_plus does.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
MODE="${2:-checks}"
OUT="${OUT:-$(mktemp -d)}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$OUT"
[[ "$GODOT" == /* ]] || GODOT="$PWD/$GODOT"
cp -r "$HERE/project" "$WORK/project"
DRIVER=(--rendering-method forward_plus --rendering-driver vulkan)
[[ -n "${COMPAT:-}" ]] && DRIVER=(--rendering-method gl_compatibility --rendering-driver opengl3)
[[ -n "${MOBILE:-}" ]] && DRIVER=(--rendering-method mobile --rendering-driver vulkan)

run() { # <binary> [scene] <user args...>
	local bin="$1"; shift
	local scene=()
	if [[ "${1:-}" == res://* ]]; then scene=("$1"); shift; fi
	timeout 300 xvfb-run -a -s "-screen 0 1280x800x24" "$bin" --path "$WORK/project" --resolution 800x600 "${DRIVER[@]}" "${scene[@]}" -- "$@" 2>&1
}

case "$MODE" in
	checks|looks)
		args=("shots=$OUT")
		[[ "$MODE" == looks ]] && args+=("looks=$OUT")
		run "$GODOT" "${args[@]}" | grep -E "\[SHAPES\]|SCRIPT ERROR|SHADER ERROR|ERROR:" | tee "$OUT/log.txt"
		status="${PIPESTATUS[0]}"
		# A script error stops a case half way without failing the run: it is a failure.
		if grep -qE "SCRIPT ERROR|SHADER ERROR" "$OUT/log.txt"; then echo "[SHAPES] FAIL the log holds a script or shader error"; status=1; fi
		exit "$status"
		;;
	identical)
		: "${BASELINE:?set BASELINE to the editor built from the unchanged tree}"
		mkdir -p "$OUT/base" "$OUT/new"
		run "$BASELINE" "res://legacy.tscn" "shots=$OUT/base" | grep -E "\[SHAPES\]|ERROR"
		run "$GODOT" "res://legacy.tscn" "shots=$OUT/new" | grep -E "\[SHAPES\]|ERROR"
		python3 - "$OUT/base/legacy.png" "$OUT/new/legacy.png" <<'PY'
import sys
from PIL import Image, ImageChops
a, b = (Image.open(p).convert("RGB") for p in sys.argv[1:3])
if a.size != b.size:
    print("[SHAPES] legacy scene identical to the baseline FAIL sizes", a.size, b.size)
    sys.exit(1)
diff = ImageChops.difference(a, b)
box = diff.getbbox()  # RGB: every channel counts (an RGBA image would only look at alpha)
print("[SHAPES] legacy scene identical to the baseline", "PASS" if box is None else "FAIL differs in %s, largest step %d" % (box, max(hi for lo, hi in diff.getextrema())))
sys.exit(0 if box is None else 1)
PY
		;;
	*) echo "unknown mode $MODE"; exit 2 ;;
esac
