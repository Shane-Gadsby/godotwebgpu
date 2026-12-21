#!/usr/bin/env bash
# The Lottie loader under AddressSanitizer and LeakSanitizer, no engine build needed (clang and libpng, about a minute): every
# sample, the malformed ones (samples/bad_*.json) included, is loaded, drawn at two sizes and tweened; any sanitizer report fails.
# SWEEP=1 also cuts loader.json at every byte and breaks every byte with each of # " { } [ ] , : 0 a (a few minutes).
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
	if ! (cd "$out" && "$out/sweep" "$here/../samples/loader.json" '#"{}[],:0a' >sweep.txt 2>&1); then
		echo "FAIL sweep"
		grep -v "^    #" "$out/sweep.txt" | head -8
		status=1
	fi
fi
[ $status -eq 0 ] && echo "PASS: no sanitizer report"
exit $status
