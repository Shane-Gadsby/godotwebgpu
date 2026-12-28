#!/usr/bin/env bash
# Every variant of the strand hair pass's compute shaders compiles to SPIR-V and converts to WGSL.
#
#   ./strand_wgsl.sh [shader folder]
#
# Needs glslangValidator and bin/wgsl_convert_cli (drivers/webgpu/wgsl_cli/build.sh).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
SHADERS="${1:-$REPO/modules/metahuman/shaders}"
CONVERT="${WGSL_CONVERT:-$REPO/bin/wgsl_convert_cli}"
[[ -x "$CONVERT" ]] || { echo "no $CONVERT (build it with drivers/webgpu/wgsl_cli/build.sh)"; exit 1; }
OUT="$(mktemp -d)"
trap 'rm -r "$OUT"' EXIT

failures=0
for variant in raster:MODE_FRONT raster:MODE_NEAR raster:MODE_FAR solid: upsample: shadow: resolve: resolve:MODE_AREA_LIGHTS resolve:MODE_PROBES resolve:MODE_AREA_LIGHTS+MODE_PROBES; do
    name="${variant%:*}"
    define="${variant#*:}"
    source="$SHADERS/metahuman_strand_$name.glsl"
    # What ShaderRD does: drop the stage line, put the variant's define in, inline the include.
    awk -v define="$define" -v dir="$SHADERS/" '
        /^#\[compute\]/ { next }
        /^#VERSION_DEFINES/ { n = split(define, defines, "+"); for (i = 1; i <= n; i++) print "#define " defines[i]; next }
        /^#include "/ { split($0, part, "\""); path = dir part[2]; while ((getline line < path) > 0) print line; close(path); next }
        { print }' "$source" | sed '/./,$!d' >"$OUT/shader.comp"
    if glslangValidator -V --target-env vulkan1.1 "$OUT/shader.comp" -o "$OUT/shader.spv" >"$OUT/log" 2>&1 &&
        "$CONVERT" "$OUT/shader.spv" >"$OUT/shader.wgsl" 2>>"$OUT/log" && grep -q "@compute" "$OUT/shader.wgsl"; then
        echo "PASS $name ${define:-} converts to WGSL"
    else
        echo "FAIL $name ${define:-}"
        head -20 "$OUT/log"
        failures=$((failures + 1))
    fi
done
echo "DONE failures=$failures"
[[ $failures == 0 ]]
