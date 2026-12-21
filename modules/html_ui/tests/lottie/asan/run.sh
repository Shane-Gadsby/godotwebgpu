#!/usr/bin/env bash
# The Lottie loader under AddressSanitizer and LeakSanitizer, no engine build needed (clang and libpng, about a minute): every
# sample, the malformed ones (samples/bad_*.json) included, is loaded, drawn at two sizes and tweened; any sanitizer report fails.
# SWEEP=1 also cuts every .json sample at every byte and breaks every byte with each of # " { } [ ] , : 0 a, four shards at a time
# (SWEEP_ONLY="name name", SWEEP_CASES=<cases a big sample is cut down to by a stride>, SWEEP_JOBS, SWEEP_TIMEOUT; minutes to an hour).
# THORVG=<dir> checks another copy of ThorVG (a fix reverted, say); OUT=<folder> keeps the binaries.
#
#   run.sh
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="${OUT:-$(mktemp -d)}"
"$here/build.sh" "${THORVG:-$here/../../../../../thirdparty/thorvg}" "$out" || exit 2
export ASAN_OPTIONS=detect_leaks=1
status=0
for f in "$here"/../samples/*.json; do
	for mode in 1 2 5; do
		if ! "$out/drv" "$mode" "$f" >"$out/log.txt" 2>&1; then
			echo "FAIL mode $mode $(basename "$f")"
			grep -m3 "ERROR\|SUMMARY" "$out/log.txt"
			status=1
		fi
	done
done
if [ -n "${SWEEP:-}" ]; then
	# Each .json sample: cut at every byte, then every byte broken with each of # " { } [ ] , : 0 a, in SWEEP_JOBS (at most 4) parallel
	# shards. A sample too big for that gets a stride so that it is about SWEEP_CASES cases (every byte is tried when it fits).
	# The timeout is SWEEP_TIMEOUT, or 120 s plus 170 ms a case a shard; a sweep that runs out of time fails.
	jobs="${SWEEP_JOBS:-4}"
	[ "$jobs" -gt 4 ] && jobs=4
	for f in "$here"/../samples/*.json; do
		name="$(basename "$f" .json)"
		[ -n "${SWEEP_ONLY:-}" ] && [[ " $SWEEP_ONLY " != *" $name "* ]] && continue
		size=$(stat -c %s "$f")
		stride=$(( (size * 11 + ${SWEEP_CASES:-30000} - 1) / ${SWEEP_CASES:-30000} ))
		[ "$stride" -lt 1 ] && stride=1
		cases=$(( size * 11 / stride ))
		limit="${SWEEP_TIMEOUT:-$(( 120 + cases / jobs / 6 ))}"
		echo "sweep $name: $size bytes, stride $stride (about $cases cases, $jobs shards, ${limit}s)"
		pids=()
		for ((k = 0; k < jobs; k++)); do
			mkdir -p "$out/sweep_$name.$k"
			(cd "$out/sweep_$name.$k" && timeout "$limit" "$out/sweep" "$f" '#"{}[],:0a' "$stride" "$k" "$jobs" >sweep.txt 2>&1) &
			pids+=($!)
		done
		for ((k = 0; k < jobs; k++)); do
			wait "${pids[$k]}"
			rc=$?
			if [ $rc -ne 0 ]; then
				if [ $rc -eq 124 ]; then
					echo "FAIL sweep $name shard $k: out of time"
				else
					echo "FAIL sweep $name shard $k: $(cat "$out/sweep_$name.$k/try_$k.txt" 2>/dev/null)"
					grep -v "^    #" "$out/sweep_$name.$k/sweep.txt" | head -8
				fi
				status=1
			fi
		done
	done
fi
[ $status -eq 0 ] && echo "PASS: no sanitizer report"
exit $status
