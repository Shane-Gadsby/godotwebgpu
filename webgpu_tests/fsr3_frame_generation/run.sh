#!/bin/bash
# FSR 3 frame generation (webgpu_notes/TASKS.md 2.87), native Vulkan Forward+, on a real GPU. Needs an editor built from this
# tree and gnome-shell: the generated frame has to be presented, which Xvfb cannot do (trap 2.70-g), so every run is inside a
# private headless GNOME Shell (wl_run.sh). It touches nobody's desktop.
#
#   run.sh <godot> check            the generated frames beat the repeat control, the real frames line up with a 120 Hz truth
#                                   run, frame generation presents 2x (about 4 minutes)
#   run.sh <godot> bench [rounds]   an interleaved A/B of the arms in ARMS: real and presented fps, the spread of the
#                                   presented intervals, the GPU time of the passes (default 3 rounds)
#   run.sh <godot> selftest         the check fed the repeat control as if it were the interpolation, and the old pacing: must FAIL
#
# Environment: OUT (results, default a new temp directory), SPEED (m/s, default 60), LOAD (0..2 scene weight, default 0),
# VIEWPORT (WxH of the 3D viewport, default the project's 1280x720), SCALING (native|fsr3), WINDOW (WxH of the window, default 1280x720; the content scale mode viewport shows the 1280x720 viewport
# stretched when the window is smaller), ARMS, FRAMES, BENCH_GFLAGS. One GPU test at a time. Sound goes to the silent sink.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:?usage: run.sh <godot binary> check|bench|selftest}"
MODE="${2:-check}"
[[ "$GODOT" == /* ]] || GODOT="$PWD/$GODOT"
OUT="${OUT:-$(mktemp -d)}"
SPEED="${SPEED:-60}"
LOAD="${LOAD:-0}"
SCALING="${SCALING:-native}"
WINDOW="${WINDOW:-1280x720}"
mkdir -p "$OUT"
export PULSE_SINK=claude_silent
fail=0
pass() { echo "PASS $1"; }
failures=""
bad() { echo "FAIL $1"; fail=1; failures="$failures|$1"; }
val() { echo "$1" | sed -E "s/.*[ ]$2=([-0-9.]+).*/\1/"; }

# run_arm <label> "<ENV=val ...>" "<godot flags>" "<script args>" ["<project setting lines>"]
# Prints the scene's RESULT line with the label in front.
run_arm() {
	local label="$1" envs="$2" gflags="$3" sargs="$4" extra="${5:-}"
	local proj="$OUT/proj_$label" godot="$GODOT"
	# An arm may run another build: GODOT_BIN=<path> among its variables (an A/B of two editors, interleaved).
	if [[ "$envs" =~ GODOT_BIN=([^[:space:]]+) ]]; then godot="${BASH_REMATCH[1]}"; fi
	rm -rf "$proj"; mkdir -p "$proj"; cp "$HERE"/project/* "$proj/"
	if [[ -n "${VIEWPORT:-}" ]]; then printf '\n[display]\nwindow/size/viewport_width=%s\nwindow/size/viewport_height=%s\n' "${VIEWPORT%x*}" "${VIEWPORT#*x}" >> "$proj/project.godot"; fi
	if [[ -n "$extra" ]]; then printf '%b\n' "$extra" >> "$proj/project.godot"; fi
	rm -f "$OUT/$label.log" "$OUT/$label.fglog"
	WL_SIZE=1920x1080 "$HERE/wl_run.sh" "env $envs GODOT_DLSS_FG_LOG='$OUT/$label.fglog' timeout --kill-after=10 ${RUN_TIMEOUT:-240} '$godot' --display-driver wayland --rendering-driver vulkan --rendering-method forward_plus --path '$proj' --resolution $WINDOW $gflags -- --speed=$SPEED --load=$LOAD --scaling=$SCALING $sargs > '$OUT/$label.log' 2>&1"
	grep -E "^RESULT" "$OUT/$label.log" | tail -1 | sed "s/^RESULT/$label/"
}

# quality <label> "<extra env>": 60 Hz with frame generation, frames 100 to 160 dumped.
quality() {
	run_arm "$1" "GODOT_FSR3_FG_DUMP='$OUT/$1' GODOT_FSR3_FG_DUMP_RANGE=100-160 ${2:-}" "--fixed-fps 60" "--fg=2x --warm=0 --frames=175" > /dev/null
}

if [[ "$MODE" == check || "$MODE" == selftest ]]; then
	for d in fg repeat truth; do rm -rf "${OUT:?}/$d"; mkdir -p "$OUT/$d"; done
	if [[ "$MODE" == selftest ]]; then
		# The repeat control stands in for the interpolation: "interpolation beats the control" has to fail.
		quality fg "GODOT_FSR3_FG_TEST=repeat"
	else
		quality fg
	fi
	quality repeat "GODOT_FSR3_FG_TEST=repeat"
	# The same camera path at 120 Hz: its real frames are the truth (real frame N is truth frame 2N+j, see analyse.py).
	run_arm truth "GODOT_FSR3_FG_DUMP='$OUT/truth' GODOT_FSR3_FG_DUMP_RANGE=196-326" "--fixed-fps 120" "--fg=2x --warm=0 --frames=340" > /dev/null
	fg_line=$(python3 -I "$HERE/analyse.py" psnr "$OUT/fg" "$OUT/truth" --first 100 --last 160) || bad "psnr of the frame generation run"
	rep_line=$(python3 -I "$HERE/analyse.py" psnr "$OUT/repeat" "$OUT/truth" --first 100 --last 160) || bad "psnr of the repeat control"
	echo "fg:     $fg_line"
	echo "repeat: $rep_line"
	fg_gen=$(val "$fg_line" generated_db); fg_real=$(val "$fg_line" real_db); rep_gen=$(val "$rep_line" generated_db)
	if awk -v a="$fg_real" 'BEGIN{exit !(a > 60)}'; then pass "real frames line up with the truth run ($fg_real dB)"; else bad "real frames do not line up with the truth run ($fg_real dB)"; fi
	if awk -v a="$fg_gen" 'BEGIN{exit !(a > 18)}'; then pass "generated frames are close to the truth ($fg_gen dB)"; else bad "generated frames are far from the truth ($fg_gen dB)"; fi
	if awk -v a="$fg_gen" -v b="$rep_gen" 'BEGIN{exit !(a > b + 1.5)}'; then pass "interpolation beats the repeat control ($fg_gen against $rep_gen dB)"; else bad "interpolation does not beat the repeat control ($fg_gen against $rep_gen dB)"; fi
	# Presenting: 2x, and the spread of the presented intervals, in the regime where it matters (the engine held to 60 real
	# fps, a 3840 x 2160 viewport shown in a 960 x 540 window). A selftest runs the same with the old timing: it must fail.
	pace_args=(--fg=2x --warm=200 --frames=900)
	pace_env=""
	[[ "$MODE" == selftest ]] && pace_env="GODOT_FSR3_FG_PACING=legacy"
	line=$(VIEWPORT=3840x2160 WINDOW=960x540 LOAD=2 BENCH_GFLAGS="--max-fps 60" run_arm pace "$pace_env" "--max-fps 60" "${pace_args[*]}" | grep -E "^pace ")
	echo "$line"
	pl=$(python3 -I "$HERE/analyse.py" pacing "$OUT/pace.fglog" --skip 200)
	echo "$pl"
	pf=$(val "$line" presented_fps); rf=$(val "$line" real_fps)
	pstd=$(val "$pl" presented_interval_std_ms); pbal=$(val "$pl" balance_std)
	if awk -v p="$pf" -v r="$rf" 'BEGIN{exit !(r > 0 && p / r > 1.9 && p / r < 2.1)}'; then pass "presented fps is 2x real ($pf / $rf)"; else bad "presented fps is not 2x real ($pf / $rf)"; fi
	if awk -v a="$pstd" 'BEGIN{exit !(a < 1.8)}'; then pass "presented intervals are even (std $pstd ms)"; else bad "presented intervals are uneven (std $pstd ms)"; fi
	if awk -v a="$pbal" 'BEGIN{exit !(a < 0.1)}'; then pass "the real frame sits between two generated ones (spread $pbal)"; else bad "the real frame wanders between two generated ones (spread $pbal)"; fi
	if [[ "$MODE" == selftest ]]; then
		# Each check that was fed something wrong must be the one that fails.
		if [[ "$failures" == *"does not beat the repeat control"* && "$failures" == *"intervals are uneven"* ]]; then echo "selftest ok: the checks failed on the repeat control and on the old pacing"; exit 0; fi
		echo "selftest FAILED: a check passed on something wrong ($failures)"; exit 1
	fi
	if [[ $fail == 0 ]]; then echo PASS; else echo FAIL; fi
	exit $fail
fi

if [[ "$MODE" == bench ]]; then
	ROUNDS="${3:-3}"
	# label|env|script args|project setting lines, arms separated by ';'. Interleaved: every round runs every arm once.
	ARMS="${ARMS:-off||--fg=off;fg||--fg=2x}"
	IFS=';' read -ra A <<< "$ARMS"
	for r in $(seq 1 "$ROUNDS"); do
		for arm in "${A[@]}"; do
			IFS='|' read -r label envs sargs extra <<< "$arm"
			run_arm "${label}_r$r" "$envs" "${BENCH_GFLAGS:-}" "--warm=200 --frames=${FRAMES:-900} $sargs" "$extra"
			if [[ -s "$OUT/${label}_r$r.fglog" ]]; then python3 -I "$HERE/analyse.py" pacing "$OUT/${label}_r$r.fglog" --skip 200 | sed "s/^PACING/${label}_r$r PACING/"; fi
		done
	done
	exit 0
fi
echo "unknown mode $MODE"; exit 2
