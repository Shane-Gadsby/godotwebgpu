#!/usr/bin/env bash
# trace.sh <export> <name> [more chrome args]: one run with V8's per-function WebAssembly compile trace.
# prof/<name>.log holds the trace (read it with trace_compile.py), prof/<name>.json the CPU profile (proftree.py).
B=${BENCH_BASE:-$PWD}
S=$(cd "$(dirname "$0")" && pwd)
cd "$B" && mkdir -p prof
DEBUG=pw:browser CHROME_EXTRA="--js-flags=--trace-wasm-compilation-times --enable-logging=stderr $3" SECS=1.0 timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" node "$S/profrun.mjs" "exports/$1" "prof/$2.json" >"prof/$2.log" 2>&1
