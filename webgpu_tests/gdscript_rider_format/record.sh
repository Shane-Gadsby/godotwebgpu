#!/usr/bin/env bash
# Records what Rider's own GDScript formatter makes of inputs/ into rider/, with its default code style. Needs the Rider
# plugin repo (../godot-gdb-rider, branch hu-308: GdbRiderReferenceTest runs Rider's GdScript formatter in the plugin's
# IntelliJ IDEA test sandbox, no Rider window and none of the user's settings), JDK 21 and the IDEA 2026.3 platform in the
# Gradle cache. Files Rider cannot parse (the test reports PSIERR) or whose non-blank text it changes (DAMAGED) must not be
# kept here. Only the groups other than known/ are overwritten by Rider's output; known/'s ours/ files are the engine's.
#
# It also writes rider/RECORDED_WITH.txt (the Rider build and the GdScript plugin's hash). After a re-record, `git diff` shows
# what Rider now does differently: read every change before keeping it, and move a known difference out of inputs/known/ once
# the engine matches it.
#
#   record.sh [path to godot-gdb-rider]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
plugin="${1:-$here/../../../godot-gdb-rider}"
# Gradle needs JDK 17 or later and the plugin builds for 21, but JAVA_HOME is often pinned to an older JDK for other tools.
java_major="$("${JAVA_HOME:-/nonexistent}/bin/java" -version 2>&1 | sed -n '1s/[^"]*"\(1\.\)\{0,1\}\([0-9]*\).*/\2/p')"
if [ "${java_major:-0}" -lt 21 ]; then export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64; fi
out="$(mktemp -d)"
( cd "$plugin" && RIDER_REF_IN="$here/inputs" RIDER_REF_OUT="$out" ./gradlew test --rerun --offline -PtestPlatform=idea --tests '*RiderReference*' )
cat "$out/report.txt"
cp -r "$out"/*/ "$here/rider/"
rm -rf "$out"
# Which Rider made it, so that run.sh can say when the installed one is another (a changed formatter needs a re-record).
"$here/rider_version.sh" "$plugin" > "$here/rider/RECORDED_WITH.txt"
cat "$here/rider/RECORDED_WITH.txt"
