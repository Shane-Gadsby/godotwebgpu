#!/usr/bin/env bash
# MetaHuman importer checks (webgpu_notes/TASKS.md §2.33) against a real MetaHuman export.
#
#   [MH_WRINKLE_MASKS=<folder>] ./run.sh <export.zip | export dir> [--shots] [--export]
#
# Builds a throwaway project from the export, imports it with the editor, and runs verify.gd:
# skeleton, one shared skin, LOD ranges, eyes on their joints, the face rig moving the jaw and the
# body rig's correctives following an elbow bend; then nan_check.gd renders the groom strands with
# their coverage forced below zero and checks the scene color holds no NaN; cloth_check.gd reads the garments'
# base color face on and toward the rim; strand_check.gd imports
# a second copy with the strand hair pass on and compares it with the ribbons (ribbons_check.gd then imports
# it with metahuman/hair/scalp_ribbons at Far Step Only and None); normals_check.gd compares the head's normals in
# three expressions with the posed triangles; eye_check.gd the eyeball's caustic, limbal ring and
# refraction; hair_check.gd the scalp hair's lighting; hair_shadow_check.gd the hair's shadows on itself and on the skin;
# strand_shadow_check.gd the shadows on brows, lashes and
# fuzz. --shots also renders shots/ (offscreen, lavapipe
# under Xvfb, so no window opens). --export exports bench.tscn for the web with the WebGPU template,
# for perf_guard's gpu_time.mjs / api_profile.mjs. No export ships in the repo: MetaHumans are not
# ours to redistribute.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}"
TEMPLATE="${GODOT_TEMPLATE_ZIP:-$REPO/bin/godot.web.template_release.wasm32.nothreads.zip}"
WORK="${MH_WORK_DIR:-$HERE/work}"

SOURCE="${1:-}"
[[ -n "$SOURCE" ]] || { echo "usage: $0 <export.zip | export dir> [--shots] [--export]"; exit 1; }
shift
SHOTS=0
EXPORT=0
for arg in "$@"; do
    case "$arg" in
        --shots) SHOTS=1 ;;
        --export) EXPORT=1 ;;
        *) echo "unknown option $arg"; exit 1 ;;
    esac
done
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }

PROJECT="$WORK/project"
mkdir -p "$PROJECT"
if [[ ! -f "$PROJECT/MH/head.dna" ]]; then
    rm -rf "$PROJECT/MH"
    if [[ -f "$SOURCE" ]]; then
        TMP="$WORK/unzip"
        rm -rf "$TMP"
        mkdir -p "$TMP"
        unzip -q "$SOURCE" -d "$TMP" -x '__MACOSX/*' '*.DS_Store'
        SOURCE="$(dirname "$(find "$TMP" -name head.dna | head -1)")"
    fi
    [[ -f "$SOURCE/head.dna" ]] || { echo "no head.dna in $SOURCE"; exit 1; }
    mkdir -p "$PROJECT/MH"
    cp -r "$SOURCE"/. "$PROJECT/MH/"
    # A source copied out of a project brings that project's import options: the checks want the ones above.
    find "$PROJECT/MH" -name '*.import' -delete
fi

# Unreal's wrinkle region masks (modules/metahuman/misc/export_wrinkle_masks.py), if this machine has them.
if [[ -n "${MH_WRINKLE_MASKS:-}" ]]; then
    mkdir -p "$PROJECT/metahuman_wrinkle_masks"
    cp "$MH_WRINKLE_MASKS"/T_head_wm*.png "$PROJECT/metahuman_wrinkle_masks/"
    cp "$MH_WRINKLE_MASKS"/T_Pores_*.png "$PROJECT/metahuman_wrinkle_masks/" 2>/dev/null || true
    # Read as files by the importer: no texture import of their own.
    touch "$PROJECT/metahuman_wrinkle_masks/.gdignore"
    rm -rf "$PROJECT/.godot/imported"
fi

cp "$HERE/verify.gd" "$HERE/shot.gd" "$HERE/bench.gd" "$HERE/nan_check.gd" "$HERE/nan_probe.gd" \
    "$HERE/cloth_check.gd" "$HERE/normals_check.gd" "$HERE/eye_check.gd" "$HERE/hair_check.gd" "$HERE/strand_shadow_check.gd" "$HERE/hair_shadow_check.gd" \
    "$HERE/hair_model_check.gd" "$HERE/hair_colour_check.gd" "$HERE/area_vector_check.gd" "$PROJECT/"
sed -i 's#res://Ava/#res://MH/#g' "$PROJECT"/*.gd
cat > "$PROJECT/project.godot" <<'PROJECT_GODOT'
config_version=5

[application]
config/name="MetaHuman importer test"
config/features=PackedStringArray("4.8", "Forward Plus")
run/main_scene="res://bench.tscn"

[display]
window/vsync/vsync_mode=0

[rendering]
renderer/rendering_method="forward_plus"

[importer_defaults]
scene={
"metahuman/hair/fuzz": 1
}
PROJECT_GODOT
cat > "$PROJECT/bench.tscn" <<'BENCH'
[gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://bench.gd" id="1"]

[node name="Bench" type="Node3D"]
script = ExtResource("1")
BENCH

echo "== import"
# Godot reimports only a source that changed, and head.dna never does: an importer or shader change
# would be tested against the scene an older editor imported. Reimport whenever the editor is newer.
if [[ ! -f "$WORK/import.stamp" || "$EDITOR" -nt "$WORK/import.stamp" || "$(cat "$WORK/import.stamp")" != "$EDITOR" ]]; then
    rm -rf "$PROJECT/.godot/imported"
fi
"$EDITOR" --headless --path "$PROJECT" --import >"$WORK/import.log" 2>&1 || true
echo "$EDITOR" >"$WORK/import.stamp"
grep -E "MetaHuman" "$WORK/import.log" || true
# The importer writes its shaders: one that does not parse only says so here.
if grep -A3 -m3 "SHADER ERROR" "$WORK/import.log"; then exit 1; fi

echo "== verify"
"$EDITOR" --headless --path "$PROJECT" -s verify.gd 2>&1 | grep -E "^(PASS|FAIL|SKIP|DONE)" | tee "$WORK/verify.log"
grep -q "DONE failures=0" "$WORK/verify.log"

echo "== strands"
# Both of the pass's shaders convert for the web.
if [[ -x "$REPO/bin/wgsl_convert_cli" ]] && command -v glslangValidator >/dev/null; then
    "$HERE/strand_wgsl.sh"
else
    echo "SKIP strand shaders to WGSL: no bin/wgsl_convert_cli or glslangValidator"
fi
# The strand hair pass (strand_check.gd), on the same scene imported with metahuman/hair/strand_pass on, in
# its own copy of the project so that the other checks see the ribbons. lavapipe, as for nan.
STRANDS="$WORK/strands"
rm -rf "$STRANDS"
mkdir -p "$STRANDS"
cp -r "$PROJECT"/. "$STRANDS/"
rm -rf "$STRANDS/.godot/imported"
cp "$HERE/strand_check.gd" "$STRANDS/"
sed -i 's#^\[rendering\]$#[rendering]\n\nhair/strand_pass=true#' "$STRANDS/project.godot"
sed -i '/^metahuman\/hair\/strand_pass=/d; s#^\[params\]$#[params]\n\nmetahuman/hair/strand_pass=true#' "$STRANDS/MH/head.dna.import"
"$EDITOR" --headless --path "$STRANDS" --import >"$WORK/strands_import.log" 2>&1 || true
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$STRANDS" --resolution 320x240 -s strand_check.gd >"$WORK/strands.log" 2>&1 || true
grep -E "^(PASS|FAIL|SKIP|DONE|strand_check)" "$WORK/strands.log" || true
if grep -A3 -m3 -E "SHADER ERROR|SCRIPT ERROR|Error compiling" "$WORK/strands_import.log" "$WORK/strands.log"; then exit 1; fi
grep -q "DONE failures=0" "$WORK/strands.log"

# The ribbons left out (metahuman/hair/scalp_ribbons), the same copy imported again (ribbons_check.gd).
cp "$HERE/ribbons_check.gd" "$STRANDS/"
for ribbons in 1 2; do
    sed -i '/^metahuman\/hair\/scalp_ribbons=/d; s#^\[params\]$#[params]\n\nmetahuman/hair/scalp_ribbons='"$ribbons"'#' "$STRANDS/MH/head.dna.import"
    "$EDITOR" --headless --path "$STRANDS" --import >"$WORK/ribbons_import.log" 2>&1 || true
    VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
        "$EDITOR" --path "$STRANDS" --resolution 320x240 -s ribbons_check.gd -- "$ribbons" >"$WORK/ribbons.log" 2>&1 || true
    grep -E "^(PASS|FAIL|SKIP|DONE)" "$WORK/ribbons.log" || true
    grep -q "DONE failures=0" "$WORK/ribbons.log"
done

echo "== nan"
# Strands whose coverage dips below zero must write no NaN (nan_check.gd). Rendered offscreen on
# lavapipe under Xvfb like the shots; it computes NaN for pow() of a negative as NVIDIA does.
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s nan_check.gd 2>&1 | grep -E "^(PASS|FAIL|INFO|SKIP|DONE)" | tee "$WORK/nan.log"
grep -q "DONE failures=0" "$WORK/nan.log"

echo "== cloth"
# The garments' base color, face on and toward the rim (cloth_check.gd), offscreen like nan_check.gd.
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s cloth_check.gd 2>&1 | grep -E "^(PASS|FAIL|INFO|SKIP|DONE)" | tee "$WORK/cloth.log"
grep -q "DONE failures=0" "$WORK/cloth.log"

echo "== normals"
# The head's recomputed normals in three expressions (normals_check.gd), offscreen like nan_check.gd.
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s normals_check.gd 2>&1 | grep -E "^(PASS|FAIL|INFO|SKIP|DONE)" | tee "$WORK/normals.log"
grep -q "DONE failures=0" "$WORK/normals.log"

echo "== eye"
# The eyeball's caustic, limbal ring, refraction and light() (eye_check.gd), offscreen like nan_check.gd.
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s eye_check.gd 2>&1 | grep -E "^(PASS|FAIL|INFO|SKIP|DONE)" | tee "$WORK/eye.log"
grep -q "DONE failures=0" "$WORK/eye.log"

echo "== hair"
# The scalp strands' lighting (hair_check.gd), rendered the same way.
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s hair_check.gd 2>&1 | grep -E "^(PASS|FAIL|DONE)" | tee "$WORK/hair.log"
grep -q "DONE failures=0" "$WORK/hair.log"

echo "== area light vector"
# The LIGHT_AREA_VECTOR built-in the hair's light() takes area lights by, in each rendering method.
for method in forward_plus mobile gl_compatibility; do
    driver=vulkan
    [ "$method" = gl_compatibility ] && driver=opengl3
    VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
        "$EDITOR" --path "$PROJECT" --rendering-method "$method" --rendering-driver "$driver" -s area_vector_check.gd 2>&1 | grep -E "^(PASS|FAIL|DONE)" | tee "$WORK/area_vector.log"
    grep -q "DONE failures=0" "$WORK/area_vector.log"
done

echo "== hair shadows"
# Hair on itself and on the skin, and the scalp mask (hair_shadow_check.gd).
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s hair_shadow_check.gd 2>&1 | grep -E "^(PASS|FAIL|DONE)" | tee "$WORK/hair_shadow.log"
grep -q "DONE failures=0" "$WORK/hair_shadow.log"

echo "== hair colour"
# The light scattered in light hair, against the same shader without it (hair_colour_check.gd), and the hair model
# giving back no more light than it receives (hair_model_check.gd).
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s hair_model_check.gd -- \
    "$REPO/modules/metahuman/shaders/metahuman_hair_model_inc.glsl" 2>&1 | grep -E "^(PASS|FAIL|DONE)" | tee "$WORK/hair_model.log"
grep -q "DONE failures=0" "$WORK/hair_model.log"
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s hair_colour_check.gd 2>&1 | grep -E "^(PASS|FAIL|DONE)" | tee "$WORK/hair_colour.log"
grep -q "DONE failures=0" "$WORK/hair_colour.log"

echo "== strand shadows"
# Brows, lashes and fuzz behind a shadow caster, and how little fuzz changes the face (strand_shadow_check.gd).
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a \
    "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s strand_shadow_check.gd 2>&1 | grep -E "^(PASS|FAIL|INFO|SKIP|DONE)" | tee "$WORK/strand_shadow.log"
grep -q "DONE failures=0" "$WORK/strand_shadow.log"

if [[ "$SHOTS" == 1 ]]; then
    echo "== shots"
    VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a -s "-screen 0 1280x1280x24" \
        "$EDITOR" --path "$PROJECT" --rendering-driver vulkan -s shot.gd -- "$WORK/shots" 2>&1 | grep -E "^saved" || true
    echo "shots in $WORK/shots"
fi

if [[ "$EXPORT" == 1 ]]; then
    [[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE (build it first)"; exit 1; }
    OUT="$WORK/export"
    mkdir -p "$OUT"
    cat > "$PROJECT/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter="MH/Clothing/*,MH/Geometry/*,MH/*.json,MH/body.dna,verify.gd,shot.gd"
export_path="$OUT/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=1
PRESET
    # Baking needs a windowed editor (--headless skips the export-time shader baker).
    VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a "$EDITOR" --rendering-driver vulkan --path "$PROJECT" --export-release "WebGPU" "$OUT/index.html" >"$WORK/export.log" 2>&1 || true
    ls -la "$OUT"
    echo "exported to $OUT; measure with ../perf_guard/gpu_time.mjs --dir $OUT --uncapped"
fi
