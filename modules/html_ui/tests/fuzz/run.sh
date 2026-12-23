#!/usr/bin/env bash
# Runs the html_ui fuzz targets under libFuzzer, for a bounded time each.
#
#   modules/html_ui/tests/fuzz/run.sh <editor binary built with html_ui_fuzz=yes> [seconds [target ...]]
#
# The binary comes from `scons platform=linuxbsd target=editor tests=yes use_llvm=yes use_asan=yes use_ubsan=yes html_ui_fuzz=yes`
# (see README.md). Targets are html, css, cascade, layout, text (all five by default), run at the same time, one process each, so
# five cores. The working corpus of each lives in <scratch>/<target> (default $TMPDIR/html_ui_fuzz): start it from the seeds,
# keep it between runs. A crash leaves crash-*/timeout-*/leak-* in the working directory of that target.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="${1:?editor binary built with html_ui_fuzz=yes}"
seconds="${2:-600}"
shift $(( $# > 1 ? 2 : 1 ))
targets=("$@")
[ ${#targets[@]} -eq 0 ] && targets=(html css cascade layout text)
scratch="${HTML_UI_FUZZ_SCRATCH:-${TMPDIR:-/tmp}/html_ui_fuzz}"
python3 "$here/make_seeds.py" "$scratch/seed" >/dev/null
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:abort_on_error=0:handle_abort=1:allocator_may_return_null=1}"
export LSAN_OPTIONS="${LSAN_OPTIONS:-suppressions=$here/lsan.supp:print_suppressions=0}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1:suppressions=$here/ubsan.supp}"
pids=()
for t in "${targets[@]}"; do
	mkdir -p "$scratch/$t/corpus"
	(
		cd "$repo" # the test runner looks for its data from the repository root
		HTML_UI_FUZZ="$t" HTML_UI_FUZZ_CORPUS="$repo/modules/html_ui/tests/fuzz/corpus" \
		HTML_UI_FUZZ_ARGS="-artifact_prefix=$scratch/$t/ -max_total_time=$seconds -timeout=20 -rss_limit_mb=4096 -max_len=16384 -print_final_stats=1 -dict=$here/html_css.dict $scratch/$t/corpus $scratch/seed $repo/modules/html_ui/tests/fuzz/corpus/regression" \
		"$binary" --headless --test --test-case="*[Fuzz] run*" > "$scratch/$t/log.txt" 2>&1 || echo "$t: exit $?" >> "$scratch/$t/log.txt"
	) &
	pids+=($!)
done
for p in "${pids[@]}"; do wait "$p" || true; done
for t in "${targets[@]}"; do
	echo "== $t: $(ls "$scratch/$t" | grep -cE '^(crash|timeout|leak|oom|slow-unit)-' || true) findings, $(tail -1 "$scratch/$t/log.txt" | cut -c1-120)"
done
