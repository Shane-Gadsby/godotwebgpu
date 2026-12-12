#!/usr/bin/env bash
# Records what Rider's own HTML and CSS formatters make of inputs/ into rider/, with Rider's default code style. Needs the Rider
# plugin repo (../godot-html-rider, branch hu-pkgC: HtmlRiderReferenceTest runs the IntelliJ platform's HTML and CSS formatters, the
# ones Rider shares with WebStorm, in the plugin's IntelliJ IDEA test sandbox: no Rider window and none of the user's settings),
# JDK 21 and the IDEA 2026.3 platform in the Gradle cache (the first run needs the network for its release listing; a repeat does
# not). Files Rider cannot parse (the test reports PSIERR) are fine to keep when the point is what the formatter does with them;
# files whose non-blank text it changes (DAMAGED) must not be kept. inputs/ranges.txt lists `<file> <first>:<last>` for the files
# of inputs/ranges/, which are formatted over those lines only.
#
#   record.sh [path to godot-html-rider]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
plugin="${1:-$here/../../../godot-html-rider}"
[ -d /usr/lib/jvm/java-21-openjdk-amd64 ] && export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
out="$(mktemp -d)"
( cd "$plugin" && RIDER_REF_IN="$here/inputs" RIDER_REF_OUT="$out" RIDER_REF_RANGES="$here/inputs/ranges.txt" ./gradlew test --rerun -PtestPlatform=idea --tests '*RiderReference*' )
cat "$out/report.txt"
rm -rf "$here/rider"
mkdir -p "$here/rider"
cp -r "$out"/*/ "$here/rider/"
rm -rf "$out"
