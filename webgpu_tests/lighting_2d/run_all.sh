#!/usr/bin/env bash
# Every 2D lighting check with one command (board tasks 537, 558): the shared fixture on three renderers, the light shapes, the
# occluder merge, the editor handles, the unit tests, and with --web the same on the web in real-GPU Chrome.
#
#   run_all.sh [editor binary]        PARTS="unit shapes ..." runs only those, --web adds the web parts, --list names them
#
#   unit       the [Light2D] and [Occluder] unit tests, headless            (CPU)
#   gizmos     tests/light_2d_gizmos: real drags of the light handles in a windowed editor, OpenGL   (CPU)
#   native     lighting_2d/run_native.sh: Forward+, Mobile and Compatibility against the references   (GPU)
#   shapes     lighting_2d_shapes/run.sh on Forward+, Mobile and Compatibility                         (GPU)
#   occluders  lighting_2d_occluders/run.sh                                                            (GPU)
#   web        lighting_2d/run_web.sh                  only with --web, needs the web template        (GPU)
#   gi         lighting_2d_gi/run.sh (the GI passes) on Forward+, Mobile and Compatibility            (GPU)
#   web_shapes lighting_2d_shapes/run_web.sh           only with --web, needs the web template        (GPU)
#   web_gi     lighting_2d_gi/run_web.sh               only with --web, needs the web template        (GPU)
#
# The GPU parts run one after the other (parallel pixel runs on one card fail in dozens), and the two CPU parts run beside them,
# so the whole takes about as long as the GPU parts alone. Each part is also runnable on its own with the script it names.
# Every part writes $OUT/<part>.log; the summary lists the result and the log of each. Exit 0 when every part passed.
# Opens windows only on hidden Xvfb displays. Take the `gpu` lock (pb lock gpu) around it when other sessions share the card.
# OUT=<folder> keeps the logs and images; EDITOR_BIN, TEMPLATE_ZIP and MUTATE=1 (the native part proves its checks can fail) are
# passed through; SERIAL=1 runs everything one after the other.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ALL="unit gizmos native shapes occluders gi"
WEB=""
EDITOR_ARG=""
for arg in "$@"; do
	case "$arg" in
		--web) WEB=1 ;;
		--list) echo "$ALL web web_shapes web_gi"; exit 0 ;;
		-h|--help) sed -n 2,24p "$0"; exit 0 ;;
		*) EDITOR_ARG="$arg" ;;
	esac
done
EDITOR="${EDITOR_ARG:-${EDITOR_BIN:-${GODOT_EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}}"
[[ "$EDITOR" == /* ]] || EDITOR="$PWD/$EDITOR"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
PARTS="${PARTS:-$ALL${WEB:+ web web_shapes web_gi}}"
OUT="${OUT:-$(mktemp -d)}"
mkdir -p "$OUT"
export EDITOR_BIN="$EDITOR" GODOT_EDITOR_BIN="$EDITOR"

part_command() { # part -> the command to run, with its outputs under $OUT/<part>/
	local dir="$OUT/$1"
	mkdir -p "$dir"
	case "$1" in
		unit) echo "timeout 900 '$EDITOR' --headless --test --test-case='*Light2D*,*Occluder*' --no-intro" ;;
		gizmos) echo "SHOTS='$dir' '$ROOT/tests/light_2d_gizmos/run.sh'" ;;
		native) echo "OUT='$dir' ${MUTATE:+MUTATE=1} '$HERE/run_native.sh' '$EDITOR'" ;;
		shapes) echo "for mode in '' MOBILE=1 COMPAT=1; do echo \"== \${mode:-forward_plus}\"; env \$mode OUT='$dir'/\${mode:-forward_plus} '$ROOT/webgpu_tests/lighting_2d_shapes/run.sh' '$EDITOR' || exit 1; done" ;;
		occluders) echo "OUT='$dir' '$ROOT/webgpu_tests/lighting_2d_occluders/run.sh' '$EDITOR'" ;;
		web) echo "OUT='$dir' '$HERE/run_web.sh'" ;;
		web_shapes) echo "OUT='$dir' '$ROOT/webgpu_tests/lighting_2d_shapes/run_web.sh'" ;;
		gi) echo "OUT='$dir' ${MUTATE:+MUTATE=1} '$ROOT/webgpu_tests/lighting_2d_gi/run.sh' '$EDITOR'" ;;
		web_gi) echo "OUT='$dir' '$ROOT/webgpu_tests/lighting_2d_gi/run_web.sh'" ;;
		*) return 1 ;;
	esac
}

declare -A PID STATUS START SECONDS_TAKEN
run_part() { # part: starts it in the background, its log in $OUT/<part>.log
	local cmd
	cmd="$(part_command "$1")" || { echo "unknown part $1 (see --list)" >&2; exit 2; }
	START[$1]=$SECONDS
	( bash -c "$cmd" > "$OUT/$1.log" 2>&1 ) &
	PID[$1]=$!
}
finish_part() { # part: waits for it and records the result
	wait "${PID[$1]}"
	STATUS[$1]=$?
	SECONDS_TAKEN[$1]=$((SECONDS - ${START[$1]}))
	echo "$1: $([[ ${STATUS[$1]} == 0 ]] && echo PASS || echo "FAIL (exit ${STATUS[$1]})") in ${SECONDS_TAKEN[$1]} s"
}

gpu_parts=()
cpu_parts=()
for part in $PARTS; do
	case "$part" in
		unit|gizmos) cpu_parts+=("$part") ;;
		*) gpu_parts+=("$part") ;;
	esac
done

if [[ -n "${SERIAL:-}" ]]; then
	for part in "${cpu_parts[@]}" "${gpu_parts[@]}"; do run_part "$part"; finish_part "$part"; done
else
	# The CPU parts start at once; the GPU parts follow each other.
	for part in "${cpu_parts[@]}"; do run_part "$part"; done
	for part in "${gpu_parts[@]}"; do run_part "$part"; finish_part "$part"; done
	for part in "${cpu_parts[@]}"; do finish_part "$part"; done
fi

echo
echo "== 2D lighting: summary (logs in $OUT)"
failed=0
for part in $PARTS; do
	printf '%-11s %-5s %4s s   %s\n' "$part" "$([[ ${STATUS[$part]} == 0 ]] && echo PASS || echo FAIL)" "${SECONDS_TAKEN[$part]}" "$OUT/$part.log"
	if [[ ${STATUS[$part]} != 0 ]]; then
		failed=1
		grep -E "FAIL|ERROR|failed" "$OUT/$part.log" | head -5 | sed 's/^/             /'
	fi
done
exit $failed
