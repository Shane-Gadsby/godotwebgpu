#!/usr/bin/env bash
# What a fragment-stage read of draw_call.instance_index costs (upstream godotengine/godot#126326): exports project/ with each
# web template given, screenshots it and times its GPU work in a MultiMesh scene (?mode=multimesh) and in a MeshInstance3D
# control (?mode=meshes), on the real GPU in headed Chrome under Xvfb (hold the GPU lock; one test at a time).
#
#   webgpu_tests/multimesh_instance_index/run.sh <label>=<template.zip> [<label>=<template.zip> ...]
#
# Needs the editor (EDITOR_BIN overrides). Unbaked exports (--headless), so the templates' precompiled shaders are what
# runs. With two templates the screenshots must be byte-identical (a wrong instance_index shows as a wrong reflection
# probe: the scene has one) and the GPU ms per frame are printed side by side; it is a measurement, not a gate.
# Measured 2026-12-11 on the RTX 4080 SUPER, 1280x720, 4000 spheres and an always-updating probe: MultiMesh 6.93 ms before, 6.90 ms
# after; MeshInstance3D control 3.01 before, 3.04 after; identical pixels.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/multimesh_instance_index"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="${OUT:-$(mktemp -d)}"
mkdir -p "$OUT"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ $# -ge 1 ]] || { echo "usage: $0 <label>=<template.zip> ..." >&2; exit 1; }
for spec in "$@"; do
	label="${spec%%=*}"
	zip="$(realpath "${spec#*=}")"
	[[ -f "$zip" ]] || { echo "no template $zip" >&2; exit 1; }
	proj="$OUT/project_$label"
	rm -rf "$proj" && cp -r "$TIER/project" "$proj" && rm -rf "$proj/.godot"
	sed -i "s#^custom_template/release=.*#custom_template/release=\"$zip\"#" "$proj/export_presets.cfg"
	"$EDITOR" --headless --path "$proj" --import >/dev/null 2>&1 || true
	mkdir -p "$OUT/export_$label"
	"$EDITOR" --headless --path "$proj" --export-release Web "$OUT/export_$label/index.html" >/dev/null 2>&1
	[[ -f "$OUT/export_$label/index.html" ]] || { echo "export for $label produced no index.html" >&2; exit 1; }
done
rc=0
for mode in multimesh meshes; do
	for spec in "$@"; do
		label="${spec%%=*}"
		xvfb-run -a -s "-screen 0 1920x1080x24" node "$TIER/shot.mjs" "$OUT/export_$label" "mode=$mode" "$OUT/shot_${label}_$mode.png" >/dev/null 2>&1
		echo "== $label $mode: $(xvfb-run -a -s '-screen 0 1920x1080x24' node "$ROOT/webgpu_tests/perf_guard/gpu_time.mjs" --dir "$OUT/export_$label" --query "mode=$mode" --uncapped --size 1280x720 --rounds 3 --settle 15000 2>&1 | grep -E '^GPU busy')"
	done
	if [[ $# -eq 2 ]]; then
		a="${1%%=*}"
		b="${2%%=*}"
		if cmp -s "$OUT/shot_${a}_$mode.png" "$OUT/shot_${b}_$mode.png"; then echo "PASS  $mode screenshots identical"; else echo "FAIL  $mode screenshots differ ($OUT)"; rc=1; fi
	fi
done
echo "outputs in $OUT"
exit $rc
