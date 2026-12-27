#!/usr/bin/env bash
# The oversized history and the cinematic preset in a WebGPU export, real-GPU Chrome (board tasks 1098, 1096): no
# device errors, a still scene flickers less with history 2.0 than 1.0, and the preset changes the frame.
#
#   webgpu_tests/history_scale/web.sh [<scratch_dir>]     the editor and the release nothreads dlink web template, a real GPU
#
# Prints HISTORY_SCALE_WEB OK or HISTORY_SCALE_WEB FAILED as its last line.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE"; exit 1; }
if [[ -z "${HISTORY_WEB_INNER:-}" ]]; then
	HISTORY_WEB_INNER=1 exec xvfb-run -a -s "-screen 0 1280x800x24" "$0" "$SCRATCH"
fi
PROJECT="$SCRATCH/project"
OUT="$SCRATCH/export"
rm -rf "$PROJECT" "$OUT" "$SCRATCH/shots"
cp -r "$HERE/project" "$PROJECT"
mkdir -p "$OUT"
cat > "$PROJECT/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
export_path="$OUT/index.html"

[preset.0.options]

custom_template/release="$TEMPLATE"
variant/extensions_support=true
variant/thread_support=false
html/canvas_resize_policy=2
PRESET
"$EDITOR" --headless --path "$PROJECT" --import >/dev/null 2>&1 || true
"$EDITOR" --rendering-driver vulkan --path "$PROJECT" --export-release "WebGPU" "$OUT/index.html" >"$SCRATCH/export.log" 2>&1
[[ -f "$OUT/index.wasm" ]] || { echo "no export in $OUT (see $SCRATCH/export.log)"; echo "HISTORY_SCALE_WEB FAILED"; exit 1; }

failed=0
for mode in none h1 h2 preset_top; do
	node "$HERE/web_check.mjs" --dir "$OUT" --mode $mode --out "$SCRATCH/shots" || failed=1
done
python3 - "$SCRATCH/shots" <<'PY' || failed=1
import glob, sys
import numpy as np
from PIL import Image
d = sys.argv[1]
load = lambda m: [np.asarray(Image.open(p).convert("L"), dtype=np.float32) for p in sorted(glob.glob(f"{d}/{m}_*.png"))]
flicker = lambda s: float(np.mean([np.abs(a - b).mean() for a, b in zip(s, s[1:])]))
h1, h2 = flicker(load("h1")), flicker(load("h2"))
differs = float(np.abs(load("preset_top")[0] - load("none")[0]).mean())
print(f"web flicker h1={h1:.3f} h2={h2:.3f} preset_from_stock={differs:.2f}")
ok = h1 > 0.02 and h2 < h1 * 0.8 and differs > 2.0
print(("  ok   " if ok else "  FAIL ") + "history 2.0 flickers less than 1.0 and the preset changes the frame")
sys.exit(0 if ok else 1)
PY
if [[ $failed == 0 ]]; then echo "HISTORY_SCALE_WEB OK"; else echo "HISTORY_SCALE_WEB FAILED"; exit 1; fi
