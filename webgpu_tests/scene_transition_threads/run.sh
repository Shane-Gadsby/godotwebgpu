#!/usr/bin/env bash
# SceneTree.transition_to_scene() always finishes (board tasks 600, 604 and 608): a threaded scene load must not hang when
# the main thread loads a script that preloads the same prefab as the new scene's script. Starts the change START times, PAR
# processes at a time (a busy machine is what made the hang likely), headless, and counts how many reach the new scene in
# time. Before the fix of task 600 (commit cec7761980c: ResourceLoader waits give up the unlockable locks) some of them hung
# for good; after it every one finishes. Headless, no GPU, about a minute.
# Three ways for the main thread to ask for the prefab the new scene's script preloads (MAIN_LOAD in the menu script): load() of
# the prefab (it waits), load_threaded_request() of it (it goes on to its frames: the change stays in progress for good) and load() of
# a script that preloads it. Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64);
# START=<n> (30 for each way), PAR=<n> (8), MODES="scene request" (script is a control: it never hung), JITTER_MS=<ms> (0).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="$(realpath "${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}")"
START="${START:-30}"
MODES="${MODES:-scene request}"
PAR="${PAR:-8}"
export JITTER_MS="${JITTER_MS:-0}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
python3 -I "$HERE/gen_project.py" "$WORK/p" || exit 1
# Once, alone: the first run writes the project's .godot folder.
timeout 120 "$GODOT" --headless --path "$WORK/p" --import > "$WORK/import.log" 2>&1
one() {
	local n="$1"
	timeout 40 "$GODOT" --headless --path "$WORK/p" > "$WORK/run_${MAIN_LOAD}_$n.log" 2>&1
	local rc=$?
	if [[ $rc == 0 ]] && grep -q '^RESULT ok' "$WORK/run_${MAIN_LOAD}_$n.log"; then echo "PASS"; else echo "FAIL $MAIN_LOAD $n (exit $rc)"; fi
}
export -f one
export GODOT WORK
fail=0
for mode in $MODES; do
	export MAIN_LOAD="$mode"
	results="$(seq 1 "$START" | xargs -P "$PAR" -I{} bash -c 'one {}')"
	pass="$(grep -c '^PASS' <<< "$results")"
	echo "main thread asks for the prefab with $mode: $pass of $START starts reached the new scene (PAR=$PAR)"
	if [[ "$pass" != "$START" ]]; then
		fail=1
		grep '^FAIL' <<< "$results" | head -3
		bad="$(grep -l 'RESULT hung' "$WORK"/run_${mode}_*.log 2>/dev/null | head -1)"
		[[ -n "$bad" ]] && grep 'RESULT' "$bad"
	fi
done
[[ $fail == 0 ]] && echo "PASS" || echo "FAIL"
exit $fail
