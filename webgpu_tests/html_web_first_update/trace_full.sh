#!/usr/bin/env bash
# trace_full.sh <export> <name> [more chrome args]: like trace.sh, but the CPU profile runs from page start, so the frame that holds _ready is
# in it whole, and every requestAnimationFrame callback is a function named __frameN (profrun_full.mjs). Read the profile with split_frames.py,
# the compile trace with compile_names.py. SECS=<seconds after _ready> (default 1.0).
B=${BENCH_BASE:-$PWD}
S=$(cd "$(dirname "$0")" && pwd)
cd "$B" && mkdir -p prof
DEBUG=pw:browser CHROME_EXTRA="--js-flags=--trace-wasm-compilation-times --enable-logging=stderr $3" SECS=${SECS:-1.0} timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" node "$S/profrun_full.mjs" "exports/$1" "prof/$2.json" >"prof/$2.log" 2>&1
