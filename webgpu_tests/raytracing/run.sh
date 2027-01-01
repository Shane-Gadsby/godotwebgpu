#!/bin/bash
# Hardware ray tracing tier (native Vulkan Forward+ with ray queries, TASKS.md 2.71). Needs a GPU with VK_KHR_ray_query.
#
#   run.sh <godot editor binary> [out dir]            shots and checks (about a minute)
#   BENCH=1 run.sh <godot editor binary> [out dir]    also the GPU cost: particles at 1k, 10k and 100k, off screen shading,
#                                                     alpha tested reflection and GI rays, positional lights, hit shadows
#                                                     (rt_pass_ms: the ray traced passes alone; compare arms within a round)
#
# Checks, each against a control run in the same process (so each can fail):
#   visrange   A box over the floor: hidden by its visibility range or a visibility parent it casts no ray traced shadow,
#              and it does again when the parent is out of range.
#   noenv      Ray traced shadows in a world with no WorldEnvironment: the shadow is there and no error is printed.
#   alphaleak  An alpha scissored mesh moved by a blend shape every frame: the buffers in use do not grow.
#   particles  GPUParticles3D.raytracing_enabled: the floor under the cloud is darker with the particles in the ray
#              traced scene than without (ray traced shadows replace the shadow map, which does have them).
#   offscreen  A red slab above the top of the picture: the mirror floor reflects it red with off screen hit shading,
#              and not with GODOT_RT_SKIP=offscreen (the colour before: the sky). The slab's underside is dark red, lit by the
#              sunlit floor under it: the second hit of the underside's sky ray. GODOT_RT_SKIP=secondhit leaves it black.
#   foliage    Alpha scissor leaf cards over a mirror floor: the reflection under them is green with alpha tested
#              reflection rays and closer to a mirrored raster render (truth) than with GODOT_RT_SKIP=alpharays, where
#              the rays pass through the cards to the grey wall behind.
#   night      A red slab and a green box lit by an omni and a spot light, both above the picture, in a dark scene: the
#              floor reflects the slab red with the positional lights in off screen hit shading, closer to the truth
#              render than with GODOT_RT_SKIP=positional (unlit, black).
#   nightspec  The night scene over a white mirror floor, measured where the floor mirrors the slab's underside: the lamps'
#              highlights on off screen hits (how white, the least of green and blue) within a third of the way from the
#              truth render to GODOT_RT_SKIP=specular (diffuse light only, as before).
#   sunspec    A glossy red face above the picture, lit by a low sun behind the camera at the angle that puts its highlight
#              where the mirror floor shows the face: the sun's highlight, the same way.
#   hittex     The same face, matte, with a red and white checker texture: the squares reflected (how much luminance
#              changes 8 pixels to the right) within a third of the way from truth to GODOT_RT_SKIP=hitdetail (the
#              texture's average colour, as before).
#   gishadow   GI on the shaded side of a wall, lit by floor behind the camera that a roof partly shades: the shadow rays
#              of off screen hits matter (none differs from full by over 10 times full's noise floor, a second full run),
#              and one shared ray per pixel stays within a fifth of that difference.
#   gi         GI's spatial filter at half size (High, the default from Low to High) against the full size one: still, along
#              a camera path and near edges, and in how it changes from frame to frame (flicker), within 1.5 times the
#              noise between two full size runs; an edge-blind upsample (the control) must be twice as far off near edges.
#              Low's trace dispatched only over the pixels it traces against the full dispatch (GODOT_RT_SKIP=compact),
#              within the same noise. Then the cost, from the renderer's pass timestamps (median of four interleaved
#              rounds): the half size filter's GI pass under 85% of the full size one's at High, and Low's compact trace
#              cheaper than its full dispatch. Frames and gi_metrics.py's numbers in the out dir.
#   girr       DLSS Ray Reconstruction on the same room (needs dlss=yes and libnvidia-ngx-dlssd.so, GODOT_DLSS_PATH; SKIP
#              without): the GI it is handed raw (1 sample a pixel, Medium) against a converged DLSS picture (Ultra, the camera
#              held 20 frames a step), still and along the path: the error under a fifth of the GI's own size (the control, no
#              GI at all, scores all of it), no worse than 1.1 times that of the GI filtered by our denoiser first
#              (GODOT_RT_TUNE_GI=rrfilter=1), flicker within 1.5 times its, and two runs of it closer to each other than half
#              its lead on the filtered one.
#   ao       Ambient occlusion's spatial filter at half size (the default from Low to High, with the upsample following
#              each pixel's own value) against the full size one, in an overcast courtyard of creases, thin rods and pebbles:
#              still, in motion and in flicker within 1.5 times the noise between two full size runs, near edges and near
#              contacts (edges where the occlusion is strong) within 1.6 times, at High and at Low (since the curve went
#              after the filter, contacts are darker and High's half size filter sits at about 1.5 there; against a
#              converged picture it adds under 5% to the full size filter's own error). Controls: an edge-blind upsample
#              must be 1.4 times as far off near contacts, and the upsample without the signal guide no closer than with it.
#              Cost (median of four interleaved rounds): the half size filter's AO pass under 70% of the full size one's at
#              High and Low.
#   aoquality  Ambient occlusion at Low and Medium against High in the same courtyard, the still averaged over 64 held
#              frames: near contacts within 1.5 times each quality's own noise (two runs of it). Before the Environment's
#              curve moved after the denoiser, Low and Medium were lighter there by 0.16, over ten times that noise.
#   refl       Reflections on a floor whose roughness runs from 0 to 1 (main.gd --roughness gradient): the spatial filter
#              passing pixels at or past the roughness cutoff through, against filtering them, within 1.5 times the noise
#              between two full size runs in every roughness band of 0.05 (an rmap arm says which pixel has which
#              roughness); control: the half size filter must leave that in some band. Cost (median of four interleaved
#              rounds): the reflection pass under 90% of the one filtering every pixel.
# Exit 0 all passed, 1 a check failed, 2 no ray tracing on this machine.
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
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
# gimetric <metrics file> <arm> <still|motion|flicker|edge>
gimetric() { grep -E "^GIMETRIC arm=$2 " "$1" | tr ' ' '\n' | grep "^$3=" | cut -d= -f2; }

# A box over the floor under a sun: hidden by a visibility range or a visibility parent, it must cast no ray traced shadow.
run visrange --case visrange --mode shots
open=$(metric visrange open)
shown=$(metric visrange shown)
echo "visrange: floor luminance with no box $open, with the box $shown"
if [ -n "$open" ] && awk -v s="$shown" -v o="$open" 'BEGIN { exit !(s < o * 0.6) }'; then
	for arm in near far parent nested; do
		v=$(metric visrange $arm)
		if [ -n "$v" ] && awk -v a="$v" -v o="$open" 'BEGIN { exit !(a > o * 0.9) }'; then
			echo "PASS a box hidden by '$arm' casts no ray traced shadow ($v)"
		else
			echo "FAIL visrange: a box hidden by '$arm' still shades the floor: $v, no box $open"
			fail=1
		fi
	done
	v=$(metric visrange parentgone)
	if [ -n "$v" ] && awk -v a="$v" -v o="$open" 'BEGIN { exit !(a < o * 0.6) }'; then
		echo "PASS a box whose visibility parent is out of range shades the floor again ($v)"
	else
		echo "FAIL visrange: parentgone $v not shaded, no box $open"
		fail=1
	fi
else
	echo "FAIL visrange: the box does not shade the floor"
	fail=1
fi

# Ray traced shadows in a world with no WorldEnvironment: the shadow is there, and nothing is printed every frame.
run noenv --case noenv --mode shots
open=$(metric noenv open)
shown=$(metric noenv shown)
echo "noenv: floor luminance with no box $open, with the box $shown"
if [ -n "$shown" ] && awk -v s="$shown" -v o="$open" 'BEGIN { exit !(s < o * 0.6) }' && ! grep -q has_normal_roughness "$OUT/noenv.log"; then
	echo "PASS ray traced shadows without a WorldEnvironment"
else
	echo "FAIL noenv: no shadow, or errors ($(grep -c has_normal_roughness "$OUT/noenv.log") has_normal_roughness lines)"
	fail=1
fi

# An animated alpha tested mesh must not take more video memory for every frame it moves.
run alphaleak --case alphaleak --mode shots
grown=$(metric alphaleak grown)
if [ -n "$grown" ] && [ "$grown" -lt 4000000 ]; then
	echo "PASS an animated alpha tested mesh keeps one alpha entry ($grown bytes of buffers in 120 frames)"
else
	echo "FAIL alphaleak: buffers grew by $grown bytes in 120 frames"
	fail=1
fi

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
truth=$(metric offscreen truth)
echo "offscreen: redness of the floor's lower half: off screen shading off $off, on $on, truth $truth"
if [ -n "$on" ] && awk -v a="$on" -v b="$off" -v t="$truth" 'BEGIN { d1 = a - t; d2 = b - t; if (d1 < 0) d1 = -d1; if (d2 < 0) d2 = -d2; exit !(a > b + 0.03 && d1 < d2) }'; then
	echo "PASS the floor reflects the off screen slab"
else
	echo "FAIL offscreen: redness $on not above $off + 0.03 or not closer to truth $truth"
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

# A case whose on arm must close at least two thirds of its control's (off) distance to the truth render.
near_truth() { # case, what it shows
	local on off truth
	on=$(metric "$1" on)
	off=$(metric "$1" off)
	truth=$(metric "$1" truth)
	echo "$1: off $off, on $on, truth $truth"
	if [ -n "$on" ] && awk -v a="$on" -v b="$off" -v t="$truth" 'BEGIN { d1 = a - t; d2 = b - t; if (d1 < 0) d1 = -d1; if (d2 < 0) d2 = -d2; exit !(d1 < d2 / 3) }'; then
		echo "PASS $2"
	else
		echo "FAIL $1: on $on not within a third of off's distance ($off) from truth $truth"
		fail=1
	fi
}

for c in nightspec sunspec hittex; do
	run $c --case $c --mode shots
done
near_truth nightspec "off screen hits show the lamps' highlights"
near_truth sunspec "off screen hits show the sun's highlight"
near_truth hittex "off screen hits show their albedo texture, not its average"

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

run gi --case gi --mode shots --gi-arms "nogi@off|full@high@half=0|full2@high@half=0|half@high|nearest@high@half=2|low@low|low2@low|lowfull@low@@compact"
read -r W H < <(grep ^GI_SIZE "$OUT/gi.log" | awk '{print $2, $3}')
python3 "$HERE/gi_metrics.py" "$OUT/gi_frames" "$W" "$H" full full2 half nearest --nogi nogi --keep > "$OUT/gi_metrics_high.txt"
python3 "$HERE/gi_metrics.py" "$OUT/gi_frames" "$W" "$H" low low2 lowfull > "$OUT/gi_metrics_low.txt"
cat "$OUT/gi_metrics_high.txt" "$OUT/gi_metrics_low.txt"
gi_ok=1
for m in still motion flicker edge; do
	floor=$(gimetric "$OUT/gi_metrics_high.txt" full2 $m)
	half=$(gimetric "$OUT/gi_metrics_high.txt" half $m)
	if ! awk -v h="$half" -v f="$floor" 'BEGIN { exit !(h != "" && h <= 1.5 * f) }'; then
		echo "FAIL gi: half size filter's $m error $half over 1.5 times the full size noise $floor"
		gi_ok=0
	fi
done
for m in still motion flicker; do
	floor=$(gimetric "$OUT/gi_metrics_low.txt" low2 $m)
	compact=$(gimetric "$OUT/gi_metrics_low.txt" lowfull $m)
	if ! awk -v h="$compact" -v f="$floor" 'BEGIN { exit !(h != "" && h <= 1.5 * f) }'; then
		echo "FAIL gi: Low's compact and full dispatch differ in $m by $compact, over 1.5 times the noise $floor"
		gi_ok=0
	fi
done
near=$(gimetric "$OUT/gi_metrics_high.txt" nearest edge)
half=$(gimetric "$OUT/gi_metrics_high.txt" half edge)
if ! awk -v n="$near" -v h="$half" 'BEGIN { exit !(n != "" && n > 2 * h) }'; then
	echo "FAIL gi: the edge-blind control's edge error $near not over twice the bilateral upsample's $half (the metric would miss a bad upsample)"
	gi_ok=0
fi
GPU_PROFILE_SAVED=$GPU_PROFILE
GPU_PROFILE=--gpu-profile
run gi_cost --case gi --mode bench --rounds 4 --block 40 --gi-arms "full@high@half=0|half@high|lowfull@low@@compact|low@low"
GPU_PROFILE=$GPU_PROFILE_SAVED
grep ^BENCH "$OUT/gi_cost.log"
# Median over the rounds of one arm's ray traced pass time over another's from the same round.
ratio() {
	grep ^BENCH "$cost_log" | tr ' ' '\n' | grep -E "^(round|arm|rt_pass_ms)=" | paste -d' ' - - - | awk -v a="$1" -v b="$2" '
		{ split($1, r, "="); split($2, m, "="); split($3, t, "="); ms[r[2], m[2]] = t[2]; rounds[r[2]] = 1 }
		END { n = 0; for (k in rounds) if (ms[k, b] > 0) v[++n] = ms[k, a] / ms[k, b]
			for (i = 2; i <= n; i++) { x = v[i]; j = i - 1; while (j > 0 && v[j] > x) { v[j + 1] = v[j]; j-- } v[j + 1] = x }
			print (n % 2) ? v[(n + 1) / 2] : (v[n / 2] + v[n / 2 + 1]) / 2 }'
}
cost_log=$OUT/gi_cost.log
half_ratio=$(ratio half full)
low_ratio=$(ratio low lowfull)
echo "gi cost: High's GI pass with the half size filter / full size $half_ratio; Low's compact trace / full dispatch $low_ratio"
if ! awk -v r="$half_ratio" 'BEGIN { exit !(r != "" && r < 0.85) }'; then
	echo "FAIL gi: the half size filter's GI pass is $half_ratio of the full size one's, not under 0.85"
	gi_ok=0
fi
if ! awk -v r="$low_ratio" 'BEGIN { exit !(r != "" && r < 1.0) }'; then
	echo "FAIL gi: Low's compact trace is $low_ratio of the full dispatch, not cheaper"
	gi_ok=0
fi
if [ $gi_ok = 1 ]; then
	echo "PASS GI's half size filter matches the full size one within its noise, for $half_ratio of the cost"
else
	fail=1
fi

# DLSS Ray Reconstruction takes the ray traced GI as raw 1 sample a pixel (TASKS.md 2.70) and denoises it itself. Every arm
# upscales with DLSS (Quality), so edges and anti-aliasing are the same in all of them; the reference is DLSS with Ultra GI
# and the camera held 20 frames at each step of the path. rr: Ray Reconstruction with the GI passed through; rr2: again,
# the noise floor; rrfilter: Ray Reconstruction with the GI through our own filter first (GODOT_RT_TUNE_GI=rrfilter=1, how it
# was before the pass through); dlssnogi: no GI, the size of what is being reconstructed.
run girr --case gi --mode shots --frames 48 --gi-arms "dlssnogi@off@@@1@dlss|truth@ultra@@@20@dlss|rr@medium@@@1@rr|rr2@medium@@@1@rr|rrfilter@medium@rrfilter=1@@1@rr"
if grep -q "RR_SUPPORTED false" "$OUT/girr.log"; then
	echo "SKIP girr: no DLSS Ray Reconstruction here (the library or the card)"
else
	read -r W H < <(grep ^GI_SIZE "$OUT/girr.log" | awk '{print $2, $3}')
	python3 "$HERE/gi_metrics.py" "$OUT/gi_frames" "$W" "$H" truth rr rr2 rrfilter --nogi dlssnogi --keep > "$OUT/girr_metrics.txt"
	cat "$OUT/girr_metrics.txt"
	indirect=$(grep "^GIMETRIC indirect=" "$OUT/girr_metrics.txt" | cut -d= -f2)
	girr_ok=1
	for m in still motion; do
		rr=$(gimetric "$OUT/girr_metrics.txt" rr $m)
		rrf=$(gimetric "$OUT/girr_metrics.txt" rrfilter $m)
		# GI is in the reconstructed picture: its error against the reference is a small part of the GI's own size (no GI at
		# all would score the whole of it, 1.0), and Ray Reconstruction on the raw samples is not worse than on filtered ones.
		if ! awk -v e="$rr" -v i="$indirect" 'BEGIN { exit !(e != "" && i > 0.02 && e < 0.2 * i) }'; then
			echo "FAIL girr: Ray Reconstruction's $m error $rr is not under a fifth of the GI's size $indirect"
			girr_ok=0
		fi
		if ! awk -v e="$rr" -v f="$rrf" 'BEGIN { exit !(e != "" && f != "" && e <= 1.1 * f) }'; then
			echo "FAIL girr: passing the GI through Ray Reconstruction ($m error $rr) is worse than filtering it first ($rrf)"
			girr_ok=0
		fi
	done
	rr=$(gimetric "$OUT/girr_metrics.txt" rr flicker)
	rrf=$(gimetric "$OUT/girr_metrics.txt" rrfilter flicker)
	if ! awk -v e="$rr" -v f="$rrf" 'BEGIN { exit !(e != "" && f != "" && e <= 1.5 * f) }'; then
		echo "FAIL girr: Ray Reconstruction's flicker $rr is over 1.5 times the filtered GI's $rrf"
		girr_ok=0
	fi
	# Two runs of the same arm agree, so the comparison above is above the noise: the passthrough's lead over the filter
	# (still 0.0049 against 0.0078 when this was written) is more than the difference between two runs of it (0.0003).
	rr=$(gimetric "$OUT/girr_metrics.txt" rr still)
	rr2=$(gimetric "$OUT/girr_metrics.txt" rr2 still)
	rrf=$(gimetric "$OUT/girr_metrics.txt" rrfilter still)
	if ! awk -v a="$rr" -v b="$rr2" -v f="$rrf" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(a != "" && b != "" && f != "" && d < 0.5 * (f - a)) }'; then
		echo "FAIL girr: two runs of Ray Reconstruction differ ($rr, $rr2) by over half of its lead on the filtered GI ($rrf)"
		girr_ok=0
	fi
	if [ $girr_ok = 1 ]; then
		echo "PASS Ray Reconstruction reconstructs the ray traced GI from raw samples, near the converged picture and no worse than our filter"
	else
		fail=1
	fi
fi

run ao --case ao --mode shots --gi-arms "noao@off|full@high@half=0|full2@high@half=0|half@high|plain@high@half=1,upsigma=0|nearest@high@half=2|low@low@half=0|low2@low@half=0|lowhalf@low"
read -r W H < <(grep ^GI_SIZE "$OUT/ao.log" | awk '{print $2, $3}')
python3 "$HERE/gi_metrics.py" "$OUT/ao_frames" "$W" "$H" full full2 half plain nearest --nogi noao --keep > "$OUT/ao_metrics_high.txt"
python3 "$HERE/gi_metrics.py" "$OUT/ao_frames" "$W" "$H" low low2 lowhalf --nogi noao > "$OUT/ao_metrics_low.txt"
cat "$OUT/ao_metrics_high.txt" "$OUT/ao_metrics_low.txt"
ao_ok=1
for m in still motion flicker edge contact; do
	limit=1.5
	[ $m = edge ] || [ $m = contact ] && limit=1.6
	for pair in "high full2 half" "low low2 lowhalf"; do
		read -r q floor_arm arm <<< "$pair"
		floor=$(gimetric "$OUT/ao_metrics_$q.txt" "$floor_arm" $m)
		half=$(gimetric "$OUT/ao_metrics_$q.txt" "$arm" $m)
		if ! awk -v h="$half" -v f="$floor" -v l="$limit" 'BEGIN { exit !(h != "" && h <= l * f) }'; then
			echo "FAIL ao: $q half size filter's $m error $half over $limit times the full size noise $floor"
			ao_ok=0
		fi
	done
done
near=$(gimetric "$OUT/ao_metrics_high.txt" nearest contact)
plain=$(gimetric "$OUT/ao_metrics_high.txt" plain contact)
half=$(gimetric "$OUT/ao_metrics_high.txt" half contact)
if ! awk -v n="$near" -v h="$half" 'BEGIN { exit !(n != "" && n > 1.4 * h) }'; then
	echo "FAIL ao: the edge-blind control's contact error $near not over 1.4 times the upsample's $half (the metric would miss a bad upsample)"
	ao_ok=0
fi
if ! awk -v p="$plain" -v h="$half" 'BEGIN { exit !(p != "" && h <= p) }'; then
	echo "FAIL ao: the signal guided upsample's contact error $half is above the unguided one's $plain"
	ao_ok=0
fi
GPU_PROFILE_SAVED=$GPU_PROFILE
GPU_PROFILE=--gpu-profile
run ao_cost --case ao --mode bench --rounds 4 --block 40 --gi-arms "full@high@half=0|half@high|lowfull@low@half=0|low@low"
GPU_PROFILE=$GPU_PROFILE_SAVED
grep ^BENCH "$OUT/ao_cost.log"
cost_log=$OUT/ao_cost.log
high_ratio=$(ratio half full)
low_ratio=$(ratio low lowfull)
echo "ao cost: the AO pass with the half size filter / full size: High $high_ratio, Low $low_ratio"
for r in "$high_ratio" "$low_ratio"; do
	if ! awk -v r="$r" 'BEGIN { exit !(r != "" && r < 0.7) }'; then
		echo "FAIL ao: the half size filter's AO pass is $r of the full size one's, not under 0.7"
		ao_ok=0
	fi
done
if [ $ao_ok = 1 ]; then
	echo "PASS ambient occlusion's half size filter matches the full size one within its noise, contacts included, for $high_ratio of the cost at High"
else
	fail=1
fi

run aoquality --case ao --mode shots --frames 8 --stills 64 --gi-arms "noao@off|high@high|medium@medium|medium2@medium|low@low|low2@low"
read -r W H < <(grep ^GI_SIZE "$OUT/aoquality.log" | awk '{print $2, $3}')
F=$OUT/ao_frames
python3 "$HERE/gi_metrics.py" "$F" "$W" "$H" high low medium --nogi noao --mask high --keep > "$OUT/aoquality_vs_high.txt"
python3 "$HERE/gi_metrics.py" "$F" "$W" "$H" low low2 --nogi noao --mask high --keep > "$OUT/aoquality_low.txt"
python3 "$HERE/gi_metrics.py" "$F" "$W" "$H" medium medium2 --nogi noao --mask high > "$OUT/aoquality_medium.txt"
cat "$OUT/aoquality_vs_high.txt" "$OUT/aoquality_low.txt" "$OUT/aoquality_medium.txt"
aoq_ok=1
for q in low medium; do
	for m in stillcontact; do
		apart=$(gimetric "$OUT/aoquality_vs_high.txt" $q $m)
		noise=$(gimetric "$OUT/aoquality_$q.txt" ${q}2 $m)
		echo "aoquality: $q against high, $m: $apart (bias $(gimetric "$OUT/aoquality_vs_high.txt" $q stillbias)), $q against itself $noise"
		if ! awk -v a="$apart" -v n="$noise" 'BEGIN { exit !(a != "" && a <= 1.5 * n) }'; then
			echo "FAIL aoquality: $q's $m difference from high $apart over 1.5 times its own noise $noise"
			aoq_ok=0
		fi
	done
done
if [ $aoq_ok = 1 ]; then
	echo "PASS ambient occlusion at Low and Medium converges to High's look within their noise"
else
	fail=1
fi

run refl --case refl --roughness gradient --mode shots --gi-arms "full@high@roughskip=2|full2@high@roughskip=2|skip@high|half@high@roughskip=2,half=1|rmap@rmap"
read -r W H < <(grep ^GI_SIZE "$OUT/refl.log" | awk '{print $2, $3}')
python3 "$HERE/gi_metrics.py" "$OUT/refl_frames" "$W" "$H" full full2 skip half --rmap rmap > "$OUT/refl_metrics.txt"
grep GIMETRIC "$OUT/refl_metrics.txt"
# Per roughness band: the arm's error against the full size filter, over 1.5 times the noise between two full size runs
# (plus a floor for bands with almost no reflection). Prints the worst band.
refl_bands() {
	grep "^GIBIN" "$OUT/refl_metrics.txt" | awk -v a="$1" '
		{ split($2, m, "="); split($3, bn, "="); split($4, e, "="); err[m[2], bn[2]] = e[2]; bands[bn[2]] = 1 }
		END { worst = ""; w = 0; for (k in bands) { r = (err[a, k] + 0.00001) / (1.5 * err["full2", k] + 0.00001); if (r > w) { w = r; worst = k } }
			printf "%s %.2f %s %s\n", worst, w, err[a, worst], err["full2", worst] }'
}
refl_ok=1
read -r band worst err noise < <(refl_bands skip)
echo "refl: skipping the filter from the roughness cutoff up, worst band $band: error $err, noise $noise"
if ! awk -v w="$worst" 'BEGIN { exit !(w != "" && w <= 1) }'; then
	echo "FAIL refl: skipping rough pixels moves the roughness $band band by $err, over 1.5 times the noise $noise"
	refl_ok=0
fi
read -r band worst err noise < <(refl_bands half)
if ! awk -v w="$worst" 'BEGIN { exit !(w != "" && w > 1) }'; then
	echo "FAIL refl: the half size filter (the control) stays within 1.5 times the noise in every band (the bands would miss a bad filter)"
	refl_ok=0
fi
GPU_PROFILE_SAVED=$GPU_PROFILE
GPU_PROFILE=--gpu-profile
run refl_cost --case refl --roughness gradient --mode bench --rounds 4 --block 40 --gi-arms "full@high@roughskip=2|skip@high"
GPU_PROFILE=$GPU_PROFILE_SAVED
cost_log=$OUT/refl_cost.log
skip_ratio=$(ratio skip full)
echo "refl cost: the reflection pass skipping rough pixels / filtering them all: $skip_ratio"
if ! awk -v r="$skip_ratio" 'BEGIN { exit !(r != "" && r < 0.9) }'; then
	echo "FAIL refl: skipping rough pixels leaves the reflection pass at $skip_ratio of the full one's, not under 0.9"
	refl_ok=0
fi
if [ $refl_ok = 1 ]; then
	echo "PASS reflections pass rough pixels through the filter, within the noise at every roughness, for $skip_ratio of the cost"
else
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
	run bench_hittex --case hittex --mode bench --features reflections
	grep ^BENCH "$OUT/bench_hittex.log"
	for q in medium high; do
		run "bench_gishadow_$q" --case gishadow --mode bench --features reflections,gi --quality $q
		grep ^BENCH "$OUT/bench_gishadow_$q.log"
	done
fi
echo "shots and logs in $OUT"
exit $fail
