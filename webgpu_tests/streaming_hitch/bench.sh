#!/bin/bash
# One flight over the generated sections, with the main thread's per-frame times in <out>.err.
# usage: bench.sh <out-prefix> <fly.gd args...>      e.g. bench.sh /tmp/run1 mode=streamer quality=2 secs=22 nsec=24 dir=sections4k_hv
# GODOT=<editor binary> (default bin/godot.linuxbsd.editor.dev.x86_64 in the repo root)
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
G=${GODOT:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}
OUT=$1
shift
cd "$HERE"
GODOT_HITCH_LOG=0 SUBVP=1 xvfb-run -a -s "-screen 0 160x90x24" timeout 200 "$G" --path . --resolution 160x90 -- out="$OUT.csv" "$@" > "$OUT.err" 2>&1
grep STATS "$OUT.err"
