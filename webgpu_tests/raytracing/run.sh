#!/bin/bash
# Hardware ray tracing tier (native Vulkan Forward+ with ray queries, TASKS.md 2.71). Needs a GPU with VK_KHR_ray_query.
#
#   run.sh <godot editor binary> [out dir]            shots and checks (about a minute)
#   BENCH=1 run.sh <godot editor binary> [out dir]    also the GPU cost: particles at 1k, 10k and 100k, off screen shading
#
# Checks, each against a control run in the same process (so each can fail):
#   particles  GPUParticles3D.raytracing_enabled: the floor under the cloud is darker with the particles in the ray
#              traced scene than without (ray traced shadows replace the shadow map, which does have them).
#   offscreen  A red slab above the top of the picture: the mirror floor reflects it red with off screen hit shading,
#              and not with GODOT_RT_SKIP=offscreen (the colour before: the sky).
# Exit 0 all passed, 1 a check failed, 2 no ray tracing on this machine.
B=${1:?usage: run.sh <godot binary> [out dir]}
OUT=${2:-$(mktemp -d)}
HERE=$(cd "$(dirname "$0")" && pwd)
export PULSE_SINK=claude_silent
mkdir -p "$OUT"
fail=0

run() { # log name, then the arguments after --
	local log=$OUT/$1.log
	shift
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$HERE/project" --rendering-driver vulkan --resolution 480x270 -- --out "$OUT" "$@" > "$log" 2>&1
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

if [ "$BENCH" = 1 ]; then
	for n in 1000 10000 100000; do
		run "bench_particles_$n" --case particles --mode bench --count $n
		grep ^BENCH "$OUT/bench_particles_$n.log"
	done
	run bench_offscreen_refl --case offscreen --mode bench --features reflections
	grep ^BENCH "$OUT/bench_offscreen_refl.log"
	run bench_offscreen_gi --case offscreen --mode bench --features reflections,gi
	grep ^BENCH "$OUT/bench_offscreen_gi.log"
fi
echo "shots and logs in $OUT"
exit $fail
