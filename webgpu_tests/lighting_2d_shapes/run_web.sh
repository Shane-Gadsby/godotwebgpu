#!/usr/bin/env bash
# PointLight2D.shape on the web (board task 558): exports project/ with this tree's editor and nothreads web template, runs every
# case in headed real-GPU Chrome under Xvfb (WebGPU Forward+) and checks that (1) the fixture's own formula checks pass there,
# and (2) every screenshot is within the web tolerance of the native Forward+ render of the same case, the one lighting_2d uses
# (a mean of at most 0.5 and a largest step of 8 per channel: two GPUs round differently).
# The native images come from this tree's editor run in the same call (run.sh), or from NATIVE_DIR=<folder with the PNGs>.
# EDITOR_BIN and TEMPLATE_ZIP override the editor and the template (built from the same tree, the export is baked); OUT names the
# scratch folder (about 1.5 minutes).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE" >&2; exit 1; }
rm -rf "$OUT/export" "$OUT/render" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
cp -r "$HERE/project" "$OUT/project"
cat > "$OUT/project/export_presets.cfg" <<PRESET
[preset.0]

name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
script_export_mode=2

[preset.0.options]

custom_template/debug="$TEMPLATE"
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=false
html/canvas_resize_policy=1
PRESET
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --rendering-driver vulkan --path "$OUT/project" --export-release "Web" "$OUT/export/index.html" >"$OUT/export.log" 2>&1
[[ -f "$OUT/export/index.html" ]] || { echo "export produced no index.html (see $OUT/export.log)" >&2; exit 1; }

status=0
NATIVE="${NATIVE_DIR:-$OUT/native}"
if [[ -z "${NATIVE_DIR:-}" ]]; then
	mkdir -p "$NATIVE"
	OUT="$NATIVE" bash "$HERE/run.sh" "$EDITOR" > "$OUT/native.log" 2>&1 || { echo "FAIL the native run failed (see $OUT/native.log)"; status=1; }
fi
cd "$HERE" && EXPORT_DIR="$OUT/export" RENDER_DIR="$OUT/render" xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs || { echo "FAIL the web run failed (see $OUT/render/log.txt)"; status=1; }
grep -E "FAIL" "$OUT/render/log.txt" 2>/dev/null | sed 's/^/web: /'
python3 -I - "$NATIVE" "$OUT/render" <<'PY' || status=1
import sys, glob, os
import numpy as np
from PIL import Image
native, web = sys.argv[1:3]
names = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(web, "*.png")))
bad = 0
for n in names:
    a_path = os.path.join(native, n + ".png")
    if not os.path.exists(a_path):
        print(f"FAIL {n}: no native image")
        bad += 1
        continue
    a = np.asarray(Image.open(a_path).convert("RGB")).astype(int)
    b = np.asarray(Image.open(os.path.join(web, n + ".png")).convert("RGB")).astype(int)
    if a.shape != b.shape:
        print(f"FAIL {n}: sizes {a.shape} against {b.shape}")
        bad += 1
        continue
    d = np.abs(a - b).max(axis=2)
    ok = d.mean() <= 0.5 and d.max() <= 8
    bad += not ok
    print(f"{'PASS' if ok else 'FAIL'} {n}: web against native mean {d.mean():.3f} max {d.max()} (mean <= 0.5, max <= 8)")
print(f"{len(names)} images compared, {bad} outside the tolerance")
sys.exit(1 if bad or not names else 0)
PY
echo "renders in $OUT/render, native images in $NATIVE"
exit $status
