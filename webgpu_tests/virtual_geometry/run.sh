#!/usr/bin/env bash
# Virtualized geometry (TASKS.md 2.72), natively on Vulkan Forward+: the importer's path, then a field of rocks drawn
# three ways (the normal path, virtual geometry, virtual geometry without the occlusion test).
#
#   ./run.sh [editor binary]        needs a display (or xvfb-run) and a GPU that can read a draw count from a buffer
#
# Passes when: the import option and the script call build data that survives a save and load; the skinned
# surface is left alone; with the occlusion test on the frame is identical to the one with it off (it must only
# remove what cannot be seen); virtual geometry stays within 6% RMSE of the normal path; and the GPU draws less than a
# tenth of the normal path's triangles. The same three checks hold with shadows on (the sun, an omni light, a spot
# light), where the reported triangle count is the GPU's own, and the picture stays close with FSR 2 and moving rocks (the
# motion pass) and with a reflection probe. Exits 0 with SKIP when this device cannot do it.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
run() { "$EDITOR" --path "$HERE" --rendering-driver vulkan --resolution 1280x720 "$@"; }
fail=0
check() { if [[ "$2" == "ok" ]]; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }

echo "== importer path"
imp="$(run -s res://import_test.gd 2>&1 || true)"
echo "$imp" | grep -E "importer mesh|skinned|after" || true
grep -q "^importer mesh has VG: true" <<<"$imp" && r=ok || r=bad; check "the import option builds data" $r
grep -q "^importer mesh without the option has VG: false" <<<"$imp" && r=ok || r=bad; check "no option, no data" $r
grep -q "^skinned mesh has VG: false" <<<"$imp" && r=ok || r=bad; check "a skinned surface is left alone" $r
grep -q "^after save and load: true" <<<"$imp" && r=ok || r=bad; check "the data survives a save and load" $r
grep -q "^after clear: false" <<<"$imp" && r=ok || r=bad; check "clear_virtual_geometry() removes it" $r

echo "== a field of rocks"
export GODOT_VG_STATS=1
run -- mode=normal n=20 frames=130 shot="$WORK/normal.png" rebuild=1 detail=300 >"$WORK/normal.log" 2>&1 || true
if grep -q "virtual geometry supported: false" "$WORK/normal.log"; then
    echo "SKIP this device cannot draw virtual geometry (no draw count from a buffer, or not Vulkan Forward+)"
    exit $fail
fi
run -- mode=vg n=20 frames=130 shot="$WORK/vg.png" detail=300 >"$WORK/vg.log" 2>&1 || true
GODOT_VG_NO_HZB=1 run -- mode=vg n=20 frames=130 shot="$WORK/vg_nohzb.png" detail=300 >"$WORK/vg_nohzb.log" 2>&1 || true
unset GODOT_VG_STATS

cmp_rmse() { run -s res://compare.gd -- "$1" "$2" 2>&1 | sed -n 's/^VGCOMPARE rmse=//p'; }
rmse_hzb="$(cmp_rmse "$WORK/vg.png" "$WORK/vg_nohzb.png")"
rmse_normal="$(cmp_rmse "$WORK/normal.png" "$WORK/vg.png")"
echo "occlusion on against off: RMSE ${rmse_hzb}; virtual geometry against the normal path: RMSE ${rmse_normal}"
awk "BEGIN{exit !(${rmse_hzb:-1} == 0)}" && r=ok || r=bad; check "the occlusion test removes nothing visible" $r
awk "BEGIN{exit !(${rmse_normal:-1} < 0.06)}" && r=ok || r=bad; check "virtual geometry stays close to the normal path" $r

normal_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/normal.log" | tail -1)"
vg_tris="$(sed -n 's/^VG stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p' "$WORK/vg.log" | tail -1)"
echo "triangles: normal path ${normal_tris:-?}, virtual geometry ${vg_tris:-?}"
awk "BEGIN{exit !(${vg_tris:-0} > 0 && ${vg_tris:-0} * 10 < ${normal_tris:-0})}" && r=ok || r=bad; check "virtual geometry draws under a tenth of the triangles" $r

# Shadow maps cull their casters too: the sun's cascades, an omni light's cube faces and a spot light, each against the
# normal path. A positional light only redraws its shadow map when something changed, so animate=1 nudges it.
echo "== shadows"
export GODOT_VG_STATS=1
shadow_arm() { # name, extra args
    local name="$1"; shift
    run -- mode=normal n=12 frames=130 shadows=1 shot="$WORK/${name}_normal.png" detail=300 "$@" >"$WORK/${name}_normal.log" 2>&1 || true
    run -- mode=vg n=12 frames=130 shadows=1 shot="$WORK/${name}_vg.png" detail=300 "$@" >"$WORK/${name}_vg.log" 2>&1 || true
    local rmse n_tris v_tris s_tris
    rmse="$(cmp_rmse "$WORK/${name}_normal.png" "$WORK/${name}_vg.png")"
    n_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_normal.log" | tail -1)"
    v_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    s_tris="$(sed -n 's/^VG shadow stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles reported (visible and shadow) normal path ${n_tris:-?}, virtual geometry ${v_tris:-?}, of which the shadow cull drew ${s_tris:-?}"
    awk "BEGIN{exit !(${s_tris:-0} > 0)}" && r=ok || r=bad; check "$name: the shadow cull drew something" $r
    awk "BEGIN{exit !(${rmse:-1} < 0.06)}" && r=ok || r=bad; check "$name: shadows stay close to the normal path" $r
    awk "BEGIN{exit !(${v_tris:-0} > 0 && ${v_tris:-0} * 10 < ${n_tris:-0})}" && r=ok || r=bad; check "$name: the reported triangles are the GPU's, under a tenth of the normal path's" $r
}
shadow_arm sun light=dir
shadow_arm omni light=omni animate=1
shadow_arm spot light=spot animate=1
unset GODOT_VG_STATS

# Moving surfaces (the motion pass, which FSR 2 and DLSS need) and a reflection probe also draw through the cull.
echo "== moving surfaces and a reflection probe"
export GODOT_VG_STATS=1
for arm in "fsr2 fsr2=1 spin=1" "probe probe=1"; do
    set -- $arm
    name="$1"; shift
    run -- mode=normal n=10 frames=130 shot="$WORK/${name}_normal.png" detail=300 "$@" >"$WORK/${name}_normal.log" 2>&1 || true
    run -- mode=vg n=10 frames=130 shot="$WORK/${name}_vg.png" detail=300 "$@" >"$WORK/${name}_vg.log" 2>&1 || true
    rmse="$(cmp_rmse "$WORK/${name}_normal.png" "$WORK/${name}_vg.png")"
    n_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_normal.log" | tail -1)"
    v_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles reported normal path ${n_tris:-?}, virtual geometry ${v_tris:-?}"
    awk "BEGIN{exit !(${rmse:-1} < 0.06)}" && r=ok || r=bad; check "$name: the picture stays close to the normal path" $r
done
unset GODOT_VG_STATS

# The cull walks tasks (groups of up to 64 neighbouring clusters with their own error bounds) instead of testing every
# cluster of every instance. It must pick exactly the clusters the test of every one picks (same picture, same GPU
# triangle count, with and without the sun's shadows), and do less work to get there.
echo "== the task hierarchy against testing every cluster"
export GODOT_VG_STATS=1
for arm in "view" "shadow shadows=1"; do
    set -- $arm
    name="$1"; shift
    run -- mode=vg n=12 frames=130 shot="$WORK/${name}_tree.png" detail=300 "$@" >"$WORK/${name}_tree.log" 2>&1 || true
    GODOT_VG_FLAT=1 run -- mode=vg n=12 frames=130 shot="$WORK/${name}_flat.png" detail=300 "$@" >"$WORK/${name}_flat.log" 2>&1 || true
    rmse="$(cmp_rmse "$WORK/${name}_tree.png" "$WORK/${name}_flat.png")"
    prefix="VG"; [[ "$name" == shadow ]] && prefix="VG shadow"
    t_tris="$(sed -n "s/^$prefix stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p" "$WORK/${name}_tree.log" | tail -1)"
    f_tris="$(sed -n "s/^$prefix stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p" "$WORK/${name}_flat.log" | tail -1)"
    t_work="$(sed -n "s/^$prefix cull work: \([0-9]*\) .*/\1/p" "$WORK/${name}_tree.log" | tail -1)"
    f_work="$(sed -n "s/^$prefix cull work: \([0-9]*\) .*/\1/p" "$WORK/${name}_flat.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles drawn ${t_tris:-?} (hierarchy) against ${f_tris:-?} (every cluster); tests ${t_work:-?} against ${f_work:-?}"
    awk "BEGIN{exit !(${rmse:-1} == 0)}" && r=ok || r=bad; check "$name: the hierarchy draws the same picture as testing every cluster" $r
    awk "BEGIN{exit !(${t_tris:-0} > 0 && ${t_tris:-0} == ${f_tris:--1})}" && r=ok || r=bad; check "$name: the GPU draws the same triangles" $r
    awk "BEGIN{exit !(${t_work:-0} > 0 && ${t_work:-0} * 2 < ${f_work:-0})}" && r=ok || r=bad; check "$name: the hierarchy tests under half as much" $r
done
unset GODOT_VG_STATS
exit $fail
