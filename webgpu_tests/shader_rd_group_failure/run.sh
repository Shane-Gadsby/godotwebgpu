#!/usr/bin/env bash
# ShaderRD when one variant fails to compile (upstream godotengine/godot#123884, webgpu_notes/TASKS.md 4.131). Native
# Vulkan Forward+ in a window under Xvfb. GODOT_SHADER_RD_FAIL_VARIANT (a DEV_ENABLED hook in ShaderRD::_compile_variant,
# so a dev_build editor is required) fails one variant of the Forward+ scene shader; main.gd turns TAA on mid-run, which
# enables the advanced group, then off again.
#   base_variant_fails: the dual-paraboloid depth pass (base group). Before the fix the failed group emptied the
#     version's variant arrays, so enabling the advanced group wrote past their end: a crash. Must exit cleanly.
#   advanced_variant_fails: variant 37, a colour pass with motion vectors (advanced group, enabled late by TAA). Before the fix the failed variant
#     kept its placeholder, the group counted as compiled and pipelines were built from the placeholder ("Pre-raster
#     shader ... is not provided"). Must log no such error, and the cube must draw before and after TAA.
#   control: no hook; the cube draws throughout.
# A hooked arm must log that the hook fired, or the check proves nothing.
# Usage: run.sh [dev editor binary]   (default bin/godot.linuxbsd.editor.dev.x86_64); about 30 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}"
WORK="$(mktemp -d)"
trap '[[ -n "${KEEP_WORK:-}" ]] && echo "work: $WORK" || rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
# The hook fails compiles, not cache loads, so the shader cache is off.
printf 'config_version=5\n[application]\nconfig/name="shader_rd_group_failure"\n[display]\nwindow/size/viewport_width=640\nwindow/size/viewport_height=360\n[rendering]\nrenderer/rendering_method="forward_plus"\nshader_compiler/shader_cache/enabled=false\n' > "$WORK/project.godot"

fail=0
lit() { # The cube's centre is lit red, not the black clear colour.
	python3 -c 'import re,sys; v=[float(x) for x in re.findall(r"[-\d.]+", sys.argv[1])]; sys.exit(0 if v and v[0] > 0.1 else 1)' "$1"
}
arm() {
	local name=$1 env=$2 want_lit=$3
	local log="$WORK/$name.log"
	env $env timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan \
		--audio-driver Dummy -s main.gd > "$log" 2>&1
	local rc=$? result before after why=""
	result="$(grep -o '^RESULT .*' "$log")"
	before="$(sed -n 's/.*before=\(([^)]*)\).*/\1/p' <<< "$result")"
	after="$(sed -n 's/.*after=\(([^)]*)\).*/\1/p' <<< "$result")"
	[[ $rc == 0 && -n "$result" ]] || why+=" exit $rc or no result;"
	grep -q 'SCRIPT ERROR\|FATAL\|Program crashed' "$log" && why+=" crashed;"
	grep -q 'Pre-raster shader' "$log" && why+=" a pipeline was built from a placeholder shader;"
	if [[ $want_lit == 1 ]] && ! { lit "$before" && lit "$after"; }; then why+=" the cube did not draw;"; fi
	if [[ -n "$env" ]] && ! grep -q 'GODOT_SHADER_RD_FAIL_VARIANT: failing' "$log"; then
		why+=" the hook never fired (is $GODOT a dev_build?);"
	fi
	if [[ -z "$why" ]]; then
		echo "PASS $name: ${result#RESULT }"
	else
		echo "FAIL $name:$why ${result:-no result}"
		grep -m6 'FATAL\|Pre-raster\|crash' "$log"
		fail=1
	fi
}
arm control "" 1
arm base_variant_fails "GODOT_SHADER_RD_FAIL_VARIANT=SceneForwardClusteredShaderRD:1" 0
arm advanced_variant_fails "GODOT_SHADER_RD_FAIL_VARIANT=SceneForwardClusteredShaderRD:37" 1

[[ $fail == 0 ]] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
