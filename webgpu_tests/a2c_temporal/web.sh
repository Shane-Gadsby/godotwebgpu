#!/usr/bin/env bash
# Alpha to coverage cut-outs under FSR 2 and FSR 3 in a WebGPU export, real-GPU Chrome (board task 1166): no device
# errors (without an upscaler and MSAA too), and a still bush of them flickers as the same bush without alpha to coverage does. A transparent viewport,
# drawn as before, is the control.
#
#   webgpu_tests/a2c_temporal/web.sh [<scratch_dir>]     the editor and the release nothreads dlink web template, a real GPU
#
# Prints A2C_TEMPORAL_WEB OK or A2C_TEMPORAL_WEB FAILED as its last line.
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
if [[ -z "${A2C_WEB_INNER:-}" ]]; then
	A2C_WEB_INNER=1 exec xvfb-run -a -s "-screen 0 1280x800x24" "$0" "$SCRATCH"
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
[[ -f "$OUT/index.wasm" ]] || { echo "no export in $OUT (see $SCRATCH/export.log)"; echo "A2C_TEMPORAL_WEB FAILED"; exit 1; }

failed=0
# none_a2c: without MSAA WebGPU used to refuse the material's pipeline, so the run fails on the device errors.
for mode in none_a2c fsr2_plain fsr2_a2c fsr2_a2c_old fsr3_plain fsr3_a2c fsr3_a2c_old; do
	node "$HERE/web_check.mjs" --dir "$OUT" --mode $mode --out "$SCRATCH/shots" --shots 10 || failed=1
done
python3 - "$SCRATCH/shots" <<'PY' || failed=1
import glob, sys
import numpy as np
from PIL import Image
d = sys.argv[1]
ok = True
for upscaler in ["fsr2", "fsr3"]:
    load = lambda m: np.stack([np.asarray(Image.open(p).convert("L"), dtype=np.float32) for p in sorted(glob.glob(f"{d}/{upscaler}_{m}_[0-9]*.png"))])
    plain, a2c, old = load("plain"), load("a2c"), load("a2c_old")
    mask = plain.std(0) > 0
    flicker = [float(s.std(0)[mask].mean()) for s in (plain, a2c, old)]
    print(f"web {upscaler} flicker: plain cut-out {flicker[0]:.3f}, alpha to coverage {flicker[1]:.3f}, transparent viewport {flicker[2]:.3f}")
    good = mask.sum() > 2000 and flicker[1] < flicker[0] * 1.25 + 0.1 and flicker[2] > flicker[1] * 1.3
    print(("  ok   " if good else "  FAIL ") + f"{upscaler}: alpha to coverage flickers as a plain cut-out, and less than drawn the old way")
    ok = ok and good
sys.exit(0 if ok else 1)
PY
if [[ $failed == 0 ]]; then echo "A2C_TEMPORAL_WEB OK"; else echo "A2C_TEMPORAL_WEB FAILED"; exit 1; fi
