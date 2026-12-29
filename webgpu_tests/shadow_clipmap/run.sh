#!/usr/bin/env bash
# Shadow clipmaps (webgpu_notes/TASKS.md 2.89), native Vulkan Forward+ on a real GPU. Run under xvfb-run or a desktop.
#
#   run.sh [godot binary] edge      where the shadow edge of a 40 m wall lands, per distance range, as the camera sweeps
#                                   sideways in 1/3 texel steps and flies at speed: bias, shimmer, seams (cascades vs clipmaps)
#   run.sh [godot binary] dyn       a box that moves across pages and stops, against the same box placed there from the start:
#                                   the pictures must be identical. Then again with GODOT_SHADOW_CLIPMAP_DEBUG=no_invalidate,
#                                   which must make them differ (the check can fail)
#   run.sh [godot binary] light     the sun turns 4 degrees against a sun that started there: identical once settled
#   run.sh [godot binary] floor     a floor with nothing over it keeps its brightness under shadows (no acne): the sun's,
#                                   and those of omni and area lights standing just over it, with the exact paraboloid
#                                   distances off and on
#   run.sh [godot binary] near      near levels nothing on screen can use are not drawn (and are again when something can)
#   run.sh [godot binary] slab    light through a thin slab (subsurface transmittance): every light reads the thickness, as
#                                   bright as the cascades make a 5 mm slab (within 10%), moving and skinned ones too.
#                                   Area and Dual Paraboloid omni lights both with the exact distances off (within
#                                   1.75 mm: they read some 1.5 mm thin) and on (within 1.25 mm, as every other light)
#   run.sh [godot binary] climb     the edge measurement while the camera climbs 180 m/s
#   run.sh [godot binary] fill      frames until every page of a cold start is drawn, and the worst frame on the way
#   run.sh [godot binary] bench     GPU time p10/p50/p90 flying at 250 m/s (QUALITIES="0 2 3", INTERLEAVE=3 rounds)
#   run.sh [godot binary] shots     stills into $OUT
#   run.sh [godot binary] all       edge, dyn, light, floor, near, slab, climb and fill, and exits 1 if a check fails
#
# METHOD=mobile runs a mode under Forward Mobile. Shadow clipmaps are Forward+ only, so floor and slab then draw the
# sun's cascades instead.
# The scene is project/main.gd: a flat ground, a thin wall along z and a sun travelling along -x, so the wall's shadow
# has a straight far edge at a known x. The camera looks along -z 3 degrees down from 2 m, so each row of the picture
# sees the edge at another distance (3 m to the horizon) and the analytic projection says where it must be. The sun has
# the racing game's cascade settings (splits at 4, 14 and 40 percent). The edge measurement is shown to be able to
# fail by --expect-offset=<metres>, which moves the expected edge: the bias it reports moves by the same amount.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}"
MODE="${2:-edge}"
OUT="${OUT:-$(mktemp -d)}"
QUALITIES="${QUALITIES:-0 2 3}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/project/* "$WORK/"
mkdir -p "$OUT"
[[ "$GODOT" == /* ]] || GODOT="$PWD/$GODOT"
fail=0
if [[ "${METHOD:-}" == mobile ]]; then
	CLIPMAPS="" SLAB_BRIGHTNESS=0 SLAB_THICKNESS=90 KNOWN_LIGHT=sun
else
	CLIPMAPS="3 4" SLAB_BRIGHTNESS=18 SLAB_THICKNESS=126 KNOWN_LIGHT=""
fi

# exact <true|false>: the project setting of the exact paraboloid distances, for the runs that follow (area lights and
# Dual Paraboloid omni lights only).
exact() { printf '[rendering]\n\nlights_and_shadows/positional_shadow/exact_paraboloid_distances=%s\n' "$1" >"$WORK/override.cfg"; }
run() {
	xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK" --rendering-driver vulkan ${METHOD:+--rendering-method "$METHOD"} --resolution 1280x720 --audio-driver Dummy "$@" 2>&1
}
# cmp <picture a> <picture b>: prints the number of pixels that differ by more than 0.03 in luma
differing() {
	run -- --mode=cmp --a="$1" --b="$2" | sed -nE 's/.*differing by more than 0.03 = ([0-9]+).*/\1/p'
}
check() { if [[ "$2" == ok ]]; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }

do_edge() {
	for q in $QUALITIES; do
		echo "== quality $q (0 = cascades)"
		run -- --mode=edge --quality="$q" --warmup=300 --frames=300 --step=0.0123 --maxdist="${MAXDIST:-4000}" | grep -E '^(EDGE|INFO)' || true
		echo "-- at speed (2.08 m a frame, 250 m/s at 120 Hz)"
		run -- --mode=edge --quality="$q" --warmup=300 --frames=300 --step=0 --dz=2.08 --maxdist="${MAXDIST:-4000}" | grep -E '^(EDGE|INFO)' || true
	done
}
do_dyn() {
	local d="$OUT/dyn"
	rm -rf "$d"
	run -- --mode=dyn --role=A --quality=2 --at=40 --out="$d" | grep -c saved > /dev/null
	run -- --mode=dyn --role=B --quality=2 --at=40 --out="$d" | grep -c saved > /dev/null
	run -- --mode=dyn --role=B --quality=2 --at=60 --out="$d" | grep -c saved > /dev/null
	local moving rest3 rest200 control
	moving="$(differing "$d/dyn_moving_40_q2.png" "$d/dyn_fresh_40_q2.png")"
	rest3="$(differing "$d/dyn_rest_3_q2.png" "$d/dyn_fresh_60_q2.png")"
	rest200="$(differing "$d/dyn_rest_200_q2.png" "$d/dyn_fresh_60_q2.png")"
	control="$(differing "$d/dyn_fresh_40_q2.png" "$d/dyn_fresh_60_q2.png")"
	echo "differing pixels: moving $moving, 3 frames after it stopped $rest3, 200 frames after $rest200 (control, two box positions: $control)"
	check "no ghost and nothing missing while a caster moves" "$([[ "$moving" -le 20 ]] && echo ok || echo bad)"
	check "no ghost 3 frames after it stops" "$([[ "$rest3" -le 20 ]] && echo ok || echo bad)"
	check "same once it has been static a while (moved into the static layer)" "$([[ "$rest200" -le 20 ]] && echo ok || echo bad)"
	check "the comparison can tell two box positions apart" "$([[ "$control" -gt 500 ]] && echo ok || echo bad)"
	rm -rf "$d/broken"
	GODOT_SHADOW_CLIPMAP_DEBUG=no_invalidate run -- --mode=dyn --role=A --quality=2 --at=40 --out="$d/broken" | grep -c saved > /dev/null
	local broken
	broken="$(differing "$d/broken/dyn_rest_200_q2.png" "$d/dyn_fresh_60_q2.png")"
	echo "differing pixels with invalidation switched off: $broken"
	check "the ghost check fails when invalidation is switched off" "$([[ "$broken" -gt 500 ]] && echo ok || echo bad)"
}
do_light() {
	local d="$OUT/light"
	rm -rf "$d"
	run -- --mode=light --role=A --quality=2 --degrees=4 --out="$d" | grep -E '^(LIGHT|INFO)' | cut -c1-200
	run -- --mode=light --role=B --quality=2 --degrees=4 --out="$d" | grep -c saved > /dev/null
	local settled
	settled="$(differing "$d/light_settled_q2.png" "$d/light_fresh_q2.png")"
	echo "differing pixels, settled against a sun that started turned: $settled"
	check "a turned sun ends up as a fresh one" "$([[ "$settled" -le 20 ]] && echo ok || echo bad)"
	rm -rf "$d/unturned"
	run -- --mode=light --role=B --quality=2 --degrees=0 --out="$d/unturned" | grep -c saved > /dev/null
	local control
	control="$(differing "$d/light_settled_q2.png" "$d/unturned/light_fresh_q2.png")"
	echo "differing pixels, settled against a sun that never turned: $control"
	check "the comparison can tell a turned sun from an unturned one" "$([[ "$control" -gt 500 ]] && echo ok || echo bad)"
}
do_floor() {
	local bad=0 q line size
	for q in ${FLOOR_QUALITIES:-${CLIPMAPS:-0}}; do
		# Without and with a sun of an angular size, which traces the map instead of filtering it.
		for size in 0 2; do
		run -- --mode=floor --quality="$q" --size="$size" ${OUT:+--out="$OUT/floor"} | grep -E '^FLOOR' >"$WORK/floor.txt" || true
		cat "$WORK/floor.txt"
		# 16 cases a quality; each must keep 99.5% of the floor's brightness with under 0.5% of it darkened.
		[[ "$(awk -F'[= %]+' '{ for (i = 1; i < NF; i++) { if ($i == "brightness") b = $(i + 1); if ($i == "bad") d = $(i + 1) } if (b >= 0.995 && d <= 0.5) ok++ } END { print ok + 0 }' "$WORK/floor.txt")" == 16 ]] || bad=1
		done
	done
	check "a sunlit floor does not shadow itself" "$([[ $bad == 0 ]] && echo ok || echo bad)"
	# A light just over the floor, hard and soft: the omni and area lights' maps.
	local l e
	bad=0
	# A cube omni light's maps are not paraboloids, so the setting does not reach them.
	for l in area:false area:true omni_dp:false omni_dp:true omni:false; do
		e="${l#*:}"
		exact "$e"
		run -- --mode=floor --light="${l%:*}" | grep -E '^FLOOR' | sed "s/$/ exact=$e/" >"$WORK/floor.txt" || true
		cat "$WORK/floor.txt"
		# 12 cases a light, the same bounds as the sun's.
		[[ "$(awk -F'[= %]+' '{ for (i = 1; i < NF; i++) { if ($i == "brightness") b = $(i + 1); if ($i == "bad") d = $(i + 1) } if (b >= 0.995 && d <= 0.5) ok++ } END { print ok + 0 }' "$WORK/floor.txt")" == 12 ]] || bad=1
	done
	exact false
	check "a floor under a low omni or area light does not shadow itself" "$([[ $bad == 0 ]] && echo ok || echo bad)"
}
do_near() {
	local msaa line
	for msaa in 0 1; do
		line="$(run -- --mode=near --quality=3 --msaa="$msaa" | grep -E '^NEAR' || true)"
		echo "msaa $msaa: $line"
		check "near levels are let go where no pixel can use them, and come back (msaa $msaa)" "$([[ "$line" == "NEAR far=0 close=2 far_again=0" ]] && echo ok || echo bad)"
	done
	line="$(GODOT_SHADOW_CLIPMAP_DEBUG=no_near_skip run -- --mode=near --quality=3 | grep -E '^NEAR' || true)"
	echo "without the skip: $line"
	check "the near level check fails with the skip switched off" "$([[ "$line" == "NEAR far=2 close=2 far_again=2" ]] && echo ok || echo bad)"
}
do_slab() {
	local q l bad=0
	: >"$WORK/slab.txt"
	for q in 0 $CLIPMAPS; do
		run -- --mode=slab --quality="$q" --warmup="${SLAB_WARMUP:-60}" | grep -E '^SLAB' >>"$WORK/slab.txt" || true
	done
	for l in omni:false spot:false omni_dp:false omni_dp:true area:false area:true; do
		exact "${l#*:}"
		run -- --mode=slab --light="${l%:*}" --kinds=static --warmup="${SLAB_WARMUP:-60}" | grep -E '^SLAB' | sed "s/$/ exact=${l#*:}/" >>"$WORK/slab.txt" || true
	done
	exact false
	cat "$WORK/slab.txt"
	# Every light at its default transmittance bias.
	# A 5 mm slab at the fixed depth of 0.1 m: each clipmap case within 10% of the cascades' brightness.
	# Every case: the thickness read back within 1.25 mm (the 16 m and farther levels span 12 km of depth, so a D32 step there is some 0.7 mm), or 10%, of the true way through the slab.
	# Without the exact distances an area or Dual Paraboloid omni light's map reads some 1.5 mm thin throughout: 1.75 mm.
	awk -v brightness="$SLAB_BRIGHTNESS" -v thickness="$SLAB_THICKNESS" -v known_light="$KNOWN_LIGHT" '{ delete v; for (i = 2; i <= NF; i++) { split($i, a, "="); v[a[1]] = a[2] }
		key = v["kind"] " " v["thickness"] " " v["distance"]
		if (v["depth"] == "0.100" && v["thickness"] == "5" && v["light"] == "sun") {
			if (v["quality"] == 0) casc[key] = v["value"]; else { n++; r = v["value"] / casc[key]; if (r < 0.9 || r > 1.1) { bad++; print "brightness off: quality " v["quality"] " " key " ratio " r } } }
		if (v["depth"] != "0.100") { m++; d = v["read_mm"] - v["true_mm"]; if (d < 0) d = -d
			limit = v["exact"] == "false" && (v["light"] == "area" || v["light"] == "omni_dp") ? 1.75 : 1.25
			if (d > limit && d > 0.1 * v["true_mm"] && v["light"] == known_light) known++
			else if (d > limit && d > 0.1 * v["true_mm"]) { bad++; print "thickness off: " v["light"] " exact " v["exact"] " quality " v["quality"] " " key " read " v["read_mm"] " true " v["true_mm"] } } }
		END { if (known) print "KNOWN " known " " known_light " cases off: Forward Mobile passes no sun light through the slab"
			print "slab cases: " n + 0 " brightness, " m + 0 " thickness"; exit !(bad == 0 && n == brightness && m == thickness) }' "$WORK/slab.txt" || bad=1
	check "a slab lit from behind lets the light through (cascades, clipmap, omni cube and dual paraboloid, spot, area; the exact distances off and on), at its true thickness" "$([[ $bad == 0 ]] && echo ok || echo bad)"
}
do_climb() {
	for q in 0 2; do
		run -- --mode=climb --quality="$q" --climb=1.5 --maxdist="${MAXDIST:-4000}" | grep -E '^CLIMB' || true
	done
}
do_fill() {
	for q in 1 2 3 4; do
		echo -n "quality $q: "
		run -- --mode=info --quality="$q" --maxdist="${MAXDIST:-4000}" | grep -E '^FILL'
	done
}

case "$MODE" in
edge) do_edge ;;
dyn) do_dyn ;;
light) do_light ;;
floor) do_floor ;;
near) do_near ;;
slab) do_slab ;;
climb) do_climb ;;
fill) do_fill ;;
all)
	do_edge
	do_dyn
	do_light
	do_floor
	do_near
	do_slab
	do_climb
	do_fill
	;;
bench)
	for round in $(seq 1 "${INTERLEAVE:-3}"); do
		for q in $QUALITIES; do
			echo -n "round $round: "
			run -- --mode=bench --quality="$q" --frames=600 --maxdist="${MAXDIST:-4000}" | grep -E '^RESULT'
		done
	done
	;;
shots)
	for q in $QUALITIES; do
		run -- --mode=shots --quality="$q" --out="$OUT" --maxdist="${MAXDIST:-4000}" | grep saved
	done
	echo "shots in $OUT"
	;;
*)
	echo "unknown mode $MODE" >&2
	exit 2
	;;
esac
exit $fail
