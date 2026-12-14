#!/bin/bash
# usage: run.sh <godot binary>; exit 1 when the scene shader fails to compile
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=$1; L=$(mktemp); export PULSE_SINK=claude_silent
timeout 180 xvfb-run -a -s "-screen 0 1280x720x24" "$B" --path "$(cd "$(dirname "$0")" && pwd)" --rendering-driver vulkan --rendering-method forward_plus > $L 2>&1; e=$?
n=$(grep -cE "undeclared identifier|no matching overloaded|missing #endif|FATAL" $L)
grep -oE "'(weather_mask_texture|quick_hash)' : [a-z ]*" $L | sort | uniq -c
grep -q REPRO_DONE $L && [ $n = 0 ] && { echo "PASS exit $e"; exit 0; }
echo "FAIL exit $e, $n shader errors"; exit 1
