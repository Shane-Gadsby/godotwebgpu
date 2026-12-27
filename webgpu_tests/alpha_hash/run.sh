#!/bin/bash
# Alpha hash under temporal antialiasing (board task 1071): a still, half covering quad on native Forward+.
#
#   run.sh <godot editor binary> [out dir]      any Vulkan device, the CPU one too (VK_DRIVER_FILES=.../lvp_icd.json)
#
# Checks: with no temporal method two frames are identical and half the pixels are covered; with TAA the settled picture
# has under half the grain (standard deviation) of the raw hash and the same coverage. Without a time term in the hash
# the second fails: the same pixels are cut every frame.
# Exit 0 all passed, 1 a check failed.
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
B=${1:?usage: run.sh <godot binary> [out dir]}
OUT=${2:-$(mktemp -d)}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
log=$OUT/alpha_hash.log
timeout 600 xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$HERE/project" --rendering-driver vulkan -- --out "$OUT" > "$log" 2>&1
grep -q AH_DONE "$log" || { echo "FAIL: $log did not finish"; tail -20 "$log"; exit 1; }
grep ^METRIC "$log"
awk '
$1 == "METRIC" { mean[$2] = $4; std[$2] = $6; changed[$2] = $8 }
END {
	fail = 0
	if (changed["none"] == 0 && mean["none"] > 0.4 && mean["none"] < 0.6) print "PASS no temporal method: still and half covered"
	else { print "FAIL none: changed " changed["none"] ", mean " mean["none"]; fail = 1 }
	if (std["taa"] < 0.5 * std["none"] && mean["taa"] > 0.4 && mean["taa"] < 0.6) print "PASS TAA averages the hash"
	else { print "FAIL taa: std " std["taa"] " against " std["none"] " raw, mean " mean["taa"]; fail = 1 }
	exit fail
}' "$log"
status=$?
echo "shots and log in $OUT"
exit $status
