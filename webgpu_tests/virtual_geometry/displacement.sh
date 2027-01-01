#!/usr/bin/env bash
# Build-time displacement ("generate/displacement/*" of an imported mesh): a 2 m square of cobbles imported displaced
# and flat, then drawn on Forward+ from a low camera.
#
#   ./displacement.sh [editor binary] [folder to keep the pictures in]    needs a display (or xvfb-run) and a GPU
#
# Passes when: the displaced mesh has virtual geometry whatever the triangle threshold, its far edge against the sky is
# uneven where the flat one's is straight, and its stones cast shadows where the flat one casts none.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
P="$WORK/project"
mkdir -p "$P"
printf 'config_version=5\n\n[application]\nconfig/name="vgdisplacement"\n\n[rendering]\nrenderer/rendering_method="forward_plus"\nvirtual_geometry/import_above_triangles=0\nlights_and_shadows/directional_shadow/size=8192\n' >"$P/project.godot"
cp "$HERE/displacement_gen.gd" "$HERE/displacement_check.gd" "$P/"
"$EDITOR" --headless --path "$P" -s res://displacement_gen.gd >"$WORK/gen.log" 2>&1 || true
[[ -s "$P/cobbles.glb" && -s "$P/flat.glb" ]] || { cat "$WORK/gen.log"; echo "FAIL the test meshes were not written"; exit 1; }
printf '[remap]\n\nimporter="scene"\nimporter_version=1\ntype="PackedScene"\n\n[deps]\n\nsource_file="res://cobbles.glb"\n\n[params]\n\n_subresources={\n"meshes": {\n"cobbles_Cobbles": {\n"generate/displacement/height_map": "res://cobbles_height.png",\n"generate/displacement/scale": 0.08,\n"generate/displacement/mid_level": 0.0\n}\n}\n}\n' >"$P/cobbles.glb.import"
"$EDITOR" --headless --path "$P" --import >"$WORK/import.log" 2>&1 || true
grep -E "Displacement|not displaced|ERROR" "$WORK/import.log" || true
out="$("$EDITOR" --path "$P" --rendering-driver vulkan -s res://displacement_check.gd 2>&1 || true)"
echo "$out" | grep -E "^DISPLACEMENT|ERROR" || { echo "$out" | tail -20; }
if [[ -n "${2:-}" ]]; then
	mkdir -p "$2"
	cp "$P"/*_*shadows.png "$2/" || true
fi

fail=0
value() { echo "$out" | sed -n "s/^DISPLACEMENT $1 .*$2=\([a-z0-9.]*\).*/\1/p" | head -1; }
check() { if awk "BEGIN { exit !($2) }"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fail=1; fi; }
[[ -n "$(value cobbles triangles)" && -n "$(value flat triangles)" ]] || { echo "FAIL nothing was drawn"; exit 1; }
[[ "$(value cobbles vg)" == true ]] && echo "PASS the displaced mesh has virtual geometry" || { echo "FAIL the displaced mesh has no virtual geometry"; fail=1; }
check "the displaced mesh is dense" "$(value cobbles triangles) > 200000"
check "the displaced far edge is uneven against the sky" "$(value cobbles silhouette) > 6"
check "the flat one's is straight" "$(value flat silhouette) <= 1"
check "the stones cast shadows" "$(value cobbles shadowed) > 0.04"
check "flat ground casts none" "$(value flat shadowed) < 0.01"
exit $fail
