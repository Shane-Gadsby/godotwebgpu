#!/usr/bin/env bash
# Records what Rider's own GDScript formatter makes of inputs/ into rider/, with its default code style. Needs the Rider
# plugin repo (../godot-gdb-rider, branch hu-308: GdbRiderReferenceTest runs Rider's GdScript formatter in the plugin's
# IntelliJ IDEA test sandbox, no Rider window and none of the user's settings), JDK 21 and the IDEA 2026.3 platform in the
# Gradle cache. Files Rider cannot parse (the test reports PSIERR) or whose non-blank text it changes (DAMAGED) must not be
# kept here. Only the groups other than known/ are overwritten by Rider's output; known/'s ours/ files are the engine's.
#
#   record.sh [path to godot-gdb-rider]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
plugin="${1:-$here/../../../godot-gdb-rider}"
export JAVA_HOME="${JAVA_HOME:-/usr/lib/jvm/java-21-openjdk-amd64}"
out="$(mktemp -d)"
( cd "$plugin" && RIDER_REF_IN="$here/inputs" RIDER_REF_OUT="$out" ./gradlew test --rerun --offline -PtestPlatform=idea --tests '*RiderReference*' )
cat "$out/report.txt"
cp -r "$out"/*/ "$here/rider/"
rm -rf "$out"
