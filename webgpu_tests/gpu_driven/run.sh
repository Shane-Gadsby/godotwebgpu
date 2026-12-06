#!/usr/bin/env bash
# GPU-driven culling (TASKS.md 2.76), natively on Vulkan Forward+: a small city of mesh instances and MultiMeshes drawn the
# normal way and with Viewport.gpu_driven_enabled, from a street, from above and flying through it.
#
#   ./run.sh [editor binary]        needs a display (or xvfb-run) and a GPU that can read a draw count from a buffer
#
# Passes when: frustum-only culling is pixel for pixel the normal frame (it only removes what is outside the picture); the
# two-phase depth pyramid test changes nothing (RMSE 0 from a street, from above and flying at 72 m/s); the cull really culls (the statistics
# show most instances tested were not drawn); and the same holds for a city made of MultiMeshes. The two-phase occlusion
# (TASKS.md 2.76) is held to RMSE 0 against the normal path frame by frame, over a flight at 300 m/s, a flight through a
# wall and the same over a MultiMesh city; the one-phase cull (GODOT_GPU_DRIVEN_ONE_PHASE=1) is run beside it to show what
# the lag costs. Exits 0 with SKIP when this device cannot do it.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -x "$EDITOR" ]] || EDITOR="$REPO/bin/godot.linuxbsd.editor.x86_64"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
run() { "$EDITOR" --path "$HERE" --rendering-driver vulkan --resolution 1280x720 "$@"; }
fail=0
check() { if [[ "$2" == "ok" ]]; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }
cmp_rmse() { run -s res://compare.gd -- "$1" "$2" 2>&1 | sed -n 's/^GDCOMPARE rmse=//p'; }
less_than() { awk "BEGIN{exit !(${1:-1} < $2)}"; }

COMMON="side=45 mm=12000 frames=60"
shot() { # name, args...
    local name="$1"; shift
    GODOT_GPU_DRIVEN_STATS=1 run -- $COMMON shot="$WORK/$name.png" "$@" >"$WORK/$name.log" 2>&1 || true
}

shot street_off view=street gd=0
if grep -q "gpu driven supported: false" "$WORK/street_off.log"; then
    echo "SKIP this device cannot cull on the GPU (no draw count from a buffer, or not Vulkan Forward+)"
    exit 0
fi
grep -q "gpu driven supported: true" "$WORK/street_off.log" && r=ok || r=bad; check "RenderingServer.is_gpu_driven_supported() is true" $r

for view in street aerial fly; do
    [[ $view == street ]] || shot ${view}_off view=$view gd=0
    shot ${view}_frustum view=$view gd=1 quality=0
    shot ${view}_occlusion view=$view gd=1 quality=1
    f="$(cmp_rmse "$WORK/${view}_off.png" "$WORK/${view}_frustum.png")"
    o="$(cmp_rmse "$WORK/${view}_off.png" "$WORK/${view}_occlusion.png")"
    echo "$view: frustum culling against the normal frame RMSE ${f}, with the depth pyramid RMSE ${o}"
    less_than "$f" 0.000001 && r=ok || r=bad; check "$view: frustum culling removes nothing visible" $r
    less_than "$o" 0.000001 && r=ok || r=bad; check "$view: the depth pyramid test removes nothing visible" $r
done

# The cull's own statistics: most of what was tested must not have been drawn.
tested="$(sed -n 's/^GPU driven camera: .*; \([0-9]*\) instances tested.*/\1/p' "$WORK/street_occlusion.log" | tail -1)"
drawn="$(sed -n 's/^GPU driven camera: .* \([0-9]*\) drawn$/\1/p' "$WORK/street_occlusion.log" | tail -1)"
echo "street: ${tested:-?} instances tested, ${drawn:-?} drawn"
awk "BEGIN{exit !(${tested:-0} > 0 && ${drawn:-0} * 4 < ${tested:-0})}" && r=ok || r=bad; check "from the street, over three quarters of the instances are culled" $r

# The same city made of MultiMeshes (the camera view of each MultiMesh is culled per instance on the GPU).
shot mm_off view=street gd=0 mm_city=1
shot mm_on view=street gd=1 quality=1 mm_city=1
m="$(cmp_rmse "$WORK/mm_off.png" "$WORK/mm_on.png")"
echo "MultiMesh city: RMSE ${m}"
less_than "$m" 0.000001 && r=ok || r=bad; check "MultiMesh city: culling on the GPU removes nothing visible" $r
mm_tested="$(sed -n 's/^GPU driven shadow: .*; \([0-9]*\) instances tested.*/\1/p' "$WORK/mm_on.log" | tail -1)"
mm_drawn="$(sed -n 's/^GPU driven shadow: .* \([0-9]*\) drawn$/\1/p' "$WORK/mm_on.log" | tail -1)"
echo "MultiMesh shadow casters: ${mm_tested:-?} tested, ${mm_drawn:-?} drawn"
awk "BEGIN{exit !(${mm_tested:-0} > 0 && ${mm_drawn:-0} < ${mm_tested:-0})}" && r=ok || r=bad; check "the shadow passes cull MultiMesh casters" $r

# Two-phase occlusion at race speed: a PNG of each of 90 frames, compared frame by frame with the normal path's. 5 m a frame
# is 300 m/s at 60 fps; "wall" puts a wall across the street that the flight goes through.
seq() { # name, args...
    local name="$1"; shift
    mkdir -p "$WORK/$name"
    run -- side=100 mm=12000 frames=90 seq="$WORK/$name" seqn=90 speed=5 view=fly "$@" >"$WORK/$name.log" 2>&1 || true
}
cmp_seq() { run -s res://compare_seq.gd -- "$1" "$2" ${3:+diff=$3} 2>&1 | sed -n 's/^GDSEQ //p'; }
for scenario in fly300 wall mm_fly300; do
    case $scenario in
        fly300) extra="";;
        wall) extra="wall=1";;
        mm_fly300) extra="mm_city=1";;
    esac
    seq ${scenario}_off gd=0 $extra
    seq ${scenario}_two gd=1 quality=1 $extra
    GODOT_GPU_DRIVEN_ONE_PHASE=1 seq ${scenario}_one gd=1 quality=1 $extra
    two="$(cmp_seq "$WORK/${scenario}_off" "$WORK/${scenario}_two")"
    one="$(cmp_seq "$WORK/${scenario}_off" "$WORK/${scenario}_one")"
    echo "$scenario: two-phase: $two"
    echo "$scenario: one-phase: $one"
    n="$(sed -n 's/^frames=\([0-9]*\) .*/\1/p' <<<"$two")"
    d="$(sed -n 's/.* differing=\([0-9]*\) .*/\1/p' <<<"$two")"
    [[ "${n:-0}" -ge 80 ]] && r=ok || r=bad; check "$scenario: the sequences have their frames" $r
    [[ "${d:-1}" -eq 0 ]] && r=ok || r=bad; check "$scenario: no frame of the two-phase cull differs from the normal path's" $r
done

exit $fail
