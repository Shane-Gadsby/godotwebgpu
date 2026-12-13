#!/usr/bin/env bash
# Records what Rider's own HTML and CSS formatters make of inputs/ into rider/. Needs the Rider plugin repo (../godot-html-rider, branch
# hu-pkgC or later: HtmlRiderReferenceTest runs the IntelliJ platform's HTML and CSS formatters, the ones Rider shares with WebStorm, in
# the plugin's IntelliJ IDEA test sandbox: no Rider window and none of the user's settings), JDK 21 and the IDEA 2026.3 platform in the
# Gradle cache (the first run needs the network for its release listing; a repeat does not).
#
# Rider's default code style is used for every group of inputs/ that has no inputs/<group>.settings. A group with one is recorded in a
# run of its own with those settings (inputs/<group>.settings: `html.NAME=value`, `htmlcommon.NAME`, `indent.NAME`, `margin=<n>`... the
# list is in HtmlRiderReferenceTest's header; inputs/<group>.args is the matching options of the engine, for run.sh). Files Rider cannot
# parse (the test reports PSIERR) are fine to keep when the point is what the formatter does with them; files whose non-blank text it
# changes (DAMAGED) must not be kept. inputs/ranges.txt lists `<file> <first>:<last>` for the files of inputs/ranges/, which are
# formatted over those lines only. JavaScript, JSON and anything else Rider formats in a <script> is Rider's own: keep such files in
# inputs/known/ with the reason in known.txt.
#
#   record.sh [path to godot-html-rider]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
plugin="${1:-$here/../../../godot-html-rider}"
[ -d /usr/lib/jvm/java-21-openjdk-amd64 ] && export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

record() { # <input folder> <settings file or ""> <ranges file or ""> <output folder>
	( cd "$plugin" && RIDER_REF_IN="$1" RIDER_REF_OUT="$4" RIDER_REF_SETTINGS="$2" RIDER_REF_RANGES="$3" ./gradlew test --rerun -PtestPlatform=idea --tests '*RiderReference*' )
	cat "$4/report.txt"
}

mkdir -p "$work/stage_default"
for dir in "$here"/inputs/*/; do
	group="$(basename "$dir")"
	[ -f "$here/inputs/$group.settings" ] || cp -r "$dir" "$work/stage_default/$group"
done
record "$work/stage_default" "" "$here/inputs/ranges.txt" "$work/out_default"

for settings in "$here"/inputs/*.settings; do
	[ -e "$settings" ] || continue
	group="$(basename "$settings" .settings)"
	mkdir -p "$work/stage_$group"
	cp -r "$here/inputs/$group" "$work/stage_$group/$group"
	record "$work/stage_$group" "$settings" "" "$work/out_$group"
done

rm -rf "$here/rider"
mkdir -p "$here/rider"
for out in "$work"/out_*; do
	cp -r "$out"/*/ "$here/rider/"
done
