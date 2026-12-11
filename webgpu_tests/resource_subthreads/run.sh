#!/usr/bin/env bash
# Threaded loads with sub-threads load each sub-resource once (board task 161, webgpu_notes/TASKS.md 4.125): eight
# scenes requested at once with ResourceLoader.load_threaded_request(), on the web's pool shape (4 threads, 1 for
# low-priority tasks) and the machine's default, sub-threads on and off. Counts "Loading resource:" lines in a
# --verbose run: before the fix, sub-threads loaded every texture twice (96 loads for 49 textures on 4 threads) and
# now and then crashed. Then leak.gd loads and drops them 40 times: before upstream #121025 (TASKS.md 4.131) sub-threads
# leaked 49 objects a round, LoadTokens whose last reference went in _run_load_task(). Headless, no GPU, about 30 s.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); REPS=<n> runs each case n times (3).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
REPS="${REPS:-3}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/gen.gd" "$HERE/load.gd" "$HERE/leak.gd" "$WORK/"
project() { printf 'config_version=5\n[application]\nconfig/name="resource_subthreads"\n[threading]\nworker_pool/max_threads=%s\n' "$1" > "$WORK/project.godot"; }
project -1
timeout 120 "$GODOT" --headless --path "$WORK" -s gen.gd > "$WORK/gen.log" 2>&1
want="$(find "$WORK/res" -name '*.res' | wc -l)"
[[ "$want" -gt 0 ]] || { echo "FAIL generating the scenes (see below)"; tail -20 "$WORK/gen.log"; exit 1; }

fail=0
for threads in 4 -1; do
	project "$threads"
	for sub in 1 0; do
		for rep in $(seq 1 "$REPS"); do
			log="$WORK/run_${threads}_${sub}_$rep.log"
			timeout 120 "$GODOT" --headless --verbose --path "$WORK" -s load.gd -- "sub=$sub" > "$log" 2>&1
			rc=$?
			loads="$(grep -c '^Loading resource: res://res/.*\.res ' "$log")"
			same="$(grep -o '^RESULT SAME .*' "$log" | cut -d' ' -f3)"
			name="max_threads=$threads sub_threads=$sub run $rep: exit $rc, $loads texture loads for $want textures, cached instances $same"
			if [[ $rc == 0 && "$loads" == "$want" && -n "$same" && "${same%/*}" == "${same#*/}" ]] && ! grep -q '^RESULT failed' "$log"; then
				echo "PASS $name"
			else
				echo "FAIL $name"
				fail=1
			fi
		done
	done
done
project 4
for sub in 1 0; do
	log="$WORK/leak_$sub.log"
	timeout 120 "$GODOT" --headless --path "$WORK" -s leak.gd -- "sub=$sub" > "$log" 2>&1
	rc=$?
	growth="$(grep -o '^RESULT GROWTH [0-9-]*' "$log" | cut -d' ' -f3)"
	name="leak sub_threads=$sub: exit $rc, object growth over 40 rounds ${growth:-?}"
	if [[ $rc == 0 && "$growth" == 0 ]] && ! grep -q '^RESULT failed' "$log"; then
		echo "PASS $name"
	else
		echo "FAIL $name"
		fail=1
	fi
done
exit $fail
