#!/bin/bash
# Hardware ray tracing tier (native Vulkan Forward+ with ray queries, TASKS.md 2.71). Needs a GPU with VK_KHR_ray_query.
#
#   run.sh <godot editor binary> [out dir]            shots and checks (about a minute)
#   BENCH=1 run.sh <godot editor binary> [out dir]    also the GPU cost: particles at 1k, 10k and 100k, off screen shading,
#                                                     alpha tested reflection and GI rays, positional lights, hit shadows
#                                                     (rt_pass_ms: the ray traced passes alone; compare arms within a round)
#
# Checks, each against a control run in the same process (so each can fail):
#   particles  GPUParticles3D.raytracing_enabled: the floor under the cloud is darker with the particles in the ray
#              traced scene than without (ray traced shadows replace the shadow map, which does have them).
#   offscreen  A red slab above the top of the picture: the mirror floor reflects it red with off screen hit shading,
#              and not with GODOT_RT_SKIP=offscreen (the colour before: the sky).
#   foliage    Alpha scissor leaf cards over a mirror floor: the reflection under them is green with alpha tested
#              reflection rays and closer to a mirrored raster render (truth) than with GODOT_RT_SKIP=alpharays, where
#              the rays pass through the cards to the grey wall behind.
#   night      A red slab and a green box lit by an omni and a spot light, both above the picture, in a dark scene: the
#              floor reflects the slab red with the positional lights in off screen hit shading, closer to the truth
#              render than with GODOT_RT_SKIP=positional (unlit, black).
#   gishadow   GI on the shaded side of a wall, lit by floor behind the camera that a roof partly shades: the shadow rays
#              of off screen hits matter (none differs from full by over 10 times full's noise floor, a second full run),
#              and one shared ray per pixel stays within a fifth of that difference.
# Exit 0 all passed, 1 a check failed, 2 no ray tracing on this machine.
B=${1:?usage: run.sh <godot binary> [out dir]}
OUT=${2:-$(mktemp -d)}
HERE=$(cd "$(dirname "$0")" && pwd)
export PULSE_SINK=claude_silent
mkdir -p "$OUT"
fail=0
# The renderer's per pass GPU timestamps, for the benches' rt_pass_ms.
[ "$BENCH" = 1 ] && GPU_PROFILE=--gpu-profile

run() { # log name, then the arguments after --
	local log=$OUT/$1.log
	shift
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$HERE/project" --rendering-driver vulkan --resolution 480x270 $GPU_PROFILE -- --out "$OUT" "$@" > "$log" 2>&1
	if grep -q RT_UNSUPPORTED "$log"; then
		echo "SKIP: no hardware ray tracing here"
		exit 2
	fi
	grep -q RT_DONE "$log" || { echo "FAIL: $log did not finish"; tail -5 "$log"; fail=1; }
}

metric() { grep -E "^METRIC $1 $2 " "$OUT/$1.log" | awk '{print $4}'; }

run particles --case particles --mode shots --count 10000
on=$(metric particles on)
off=$(metric particles off)
raster=$(metric particles raster)
echo "particles: floor luminance under the cloud: raster shadow map $raster, ray traced without particles $off, with $on"
if [ -n "$on" ] && awk -v a="$on" -v b="$off" 'BEGIN { exit !(a < b * 0.85) }'; then
	echo "PASS particles cast ray traced shadows"
else
	echo "FAIL particles: with $on not 15% darker than without $off"
	fail=1
fi

run offscreen --case offscreen --mode shots
on=$(metric offscreen on)
off=$(metric offscreen off)
echo "offscreen: redness of the floor's lower half: off screen shading off $off, on $on"
if [ -n "$on" ] && awk -v a="$on" -v b="$off" 'BEGIN { exit !(a > b + 0.03) }'; then
	echo "PASS the floor reflects the off screen slab"
else
	echo "FAIL offscreen: redness $on not above $off + 0.03"
	fail=1
fi

# A case whose on arm must beat its control (off) by a margin and land closer to the truth render.
toward_truth() { # case, what it shows
	local on off truth
	on=$(metric "$1" on)
	off=$(metric "$1" off)
	truth=$(metric "$1" truth)
	echo "$1: off $off, on $on, truth $truth"
	if [ -n "$on" ] && awk -v a="$on" -v b="$off" -v t="$truth" 'BEGIN { d1 = a - t; d2 = b - t; if (d1 < 0) d1 = -d1; if (d2 < 0) d2 = -d2; exit !(a > b + 0.03 && d1 < d2) }'; then
		echo "PASS $2"
	else
		echo "FAIL $1: on $on not above off $off + 0.03 or not closer to truth $truth"
		fail=1
	fi
}

run foliage --case foliage --mode shots
toward_truth foliage "reflection rays alpha test the leaf cards"

run night --case night --mode shots
toward_truth night "off screen hits are lit by omni and spot lights"

run gishadow --case gishadow --mode shots --features gi
full2=$(metric gishadow full2)
shared=$(metric gishadow shared)
none=$(metric gishadow none)
echo "gishadow: mean difference from full GI: full again $full2, shared shadow ray $shared, no shadow rays $none"
if [ -n "$none" ] && awk -v f="$full2" -v s="$shared" -v n="$none" 'BEGIN { exit !(n > 10 * f && n > 0.01 && s < n * 0.2) }'; then
	echo "PASS off screen hits' shadow rays shape GI, and a shared ray matches them"
else
	echo "FAIL gishadow: none $none not over 10x full2 $full2 (and 0.01), or shared $shared not under a fifth of it"
	fail=1
fi

if [ "$BENCH" = 1 ]; then
	for n in 1000 10000 100000; do
		run "bench_particles_$n" --case particles --mode bench --count $n
		grep ^BENCH "$OUT/bench_particles_$n.log"
	done
	run bench_offscreen_refl --case offscreen --mode bench --features reflections
	grep ^BENCH "$OUT/bench_offscreen_refl.log"
	run bench_offscreen_gi --case offscreen --mode bench --features reflections,gi
	grep ^BENCH "$OUT/bench_offscreen_gi.log"
	run bench_foliage --case foliage --mode bench --features reflections,gi
	grep ^BENCH "$OUT/bench_foliage.log"
	run bench_night --case night --mode bench --features reflections,gi
	grep ^BENCH "$OUT/bench_night.log"
	for q in medium high; do
		run "bench_gishadow_$q" --case gishadow --mode bench --features reflections,gi --quality $q
		grep ^BENCH "$OUT/bench_gishadow_$q.log"
	done
fi
echo "shots and logs in $OUT"
exit $fail
