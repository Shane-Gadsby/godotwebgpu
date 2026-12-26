#!/usr/bin/env bash
# The 2D GI passes on the web (board task 545): exports project/ with this tree's editor and nothreads web template, runs the fixture
# in headed real-GPU Chrome under Xvfb (WebGPU Forward+), and checks that (1) the formulas of check.py hold there (check.py --web),
# and (2) every probe it read agrees with the native Forward+ run of the same fixture (the shaders are the same SPIR-V through the
# WGSL converter, so a mean difference above 3 % means a pass differs). The native result comes from this tree's editor in the same
# call, or from NATIVE_RESULT=<result.json>.
# EDITOR_BIN and TEMPLATE_ZIP override the editor and the template (built from the same tree, the export is baked); OUT names the
# scratch folder (about 2 minutes). Hold the gpu lock around the Chrome part (EXPORT_ONLY=1 stops after the export).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE" >&2; exit 1; }
rm -rf "$OUT/export" "$OUT/web" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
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
echo "export in $OUT/export"
[[ -n "${EXPORT_ONLY:-}" ]] && exit 0

status=0
NATIVE="${NATIVE_RESULT:-$OUT/native/forward_plus/result.json}"
if [[ -z "${NATIVE_RESULT:-}" ]]; then
	OUT="$OUT/native" RENDERERS=forward_plus bash "$HERE/run.sh" "$EDITOR" > "$OUT/native.log" 2>&1 || { echo "FAIL the native run failed (see $OUT/native.log)"; status=1; }
fi
mkdir -p "$OUT/web"
(cd "$HERE" && EXPORT_DIR="$OUT/export" OUT_DIR="$OUT/web" xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs) || { echo "FAIL the web run failed"; status=1; }
[[ -f "$OUT/web/result.json" ]] || { echo "FAIL no web result"; exit 1; }
echo "== web (WebGPU, real GPU)"
python3 -I "$HERE/check.py" "$OUT/web/result.json" --web || status=1
if [[ -n "${MUTATE:-}" ]]; then
	for kind in falloff surface energy quarter leak gap fix_same fix_info capture_mode capture_bounce passes layout off_info off_pixels off_on empty c_formula c_physics c_strength c_zero c_off c_offhash c_mask1 c_mask3 c_wall c_tiles c_z c_normal c_normal_left l_none l_energy l_size l_sub l_off l_shadow o_wall o_line o_alpha0 o_mask0 o_light o_texel o_draws o_uploads o_stale; do
		python3 -I "$HERE/check.py" "$OUT/web/result.json" --web --mutate "$kind" | tail -1 || status=1
	done
fi
python3 -I - "$NATIVE" "$OUT/web/result.json" <<'PY' || status=1
import json, sys
native, web = (json.load(open(p)) for p in sys.argv[1:3])
worst = 0.0
total = 0.0
n = 0
for run, nat in native.items():
    if run.startswith("_") or "samples" not in nat or not nat["samples"] or run not in web:
        continue
    for a, b in zip(nat["samples"], web[run]["samples"]):
        for c in (2, 3, 4):
            if abs(a[c]) > 1e-3:
                d = abs(a[c] - b[c]) / abs(a[c])
                total += d
                n += 1
                worst = max(worst, d)
mean = total / max(n, 1)
ok = n > 0 and mean <= 0.03
print(f"{'PASS' if ok else 'FAIL'} web against native: {n} probe channels, mean difference {mean * 100:.2f} %, largest {worst * 100:.1f} % (limit 3 % on the mean)")
# The lit pixels of the consume runs (phase 9): the picture the player sees, web against native, within 3 of 255 per channel.
worst_px = 0.0
npx = 0
for run, nat in native.items():
    if not run.startswith("consume_") or run not in web:
        continue
    for (a, _), (b, _) in zip(nat.get("pixels", []), web[run].get("pixels", [])):
        for c in (2, 3, 4):
            worst_px = max(worst_px, abs(a[c] - b[c]))
            npx += 1
ok_px = npx > 0 and worst_px <= 3.0 / 255.0
print(f"{'PASS' if ok_px else 'FAIL'} web pixels against native: {npx} channels of the consume receivers, largest difference {worst_px * 255:.1f} of 255 (limit 3)")
sys.exit(0 if ok and ok_px else 1)
PY
exit $status
