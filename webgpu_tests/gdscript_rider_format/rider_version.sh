#!/usr/bin/env bash
# Prints which Rider the Rider plugin's reference test formats with: the Rider installation named by `riderPath` in the plugin's
# gradle.properties (or RIDER_PATH), its build, and the hash of its GDScript plugin's jar, which holds the formatter.
#
#   rider_version.sh [path to godot-gdb-rider]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
plugin="${1:-$here/../../../godot-gdb-rider}"
rider="${RIDER_PATH:-$(sed -n 's/^riderPath *= *//p' "$plugin/gradle.properties" 2>/dev/null | head -1)}"
jar="$rider/plugins/rider-gdscript/lib/rider-plugins-godot-gdscript.jar"
[ -f "$jar" ] || { echo "rider_build=unknown"; exit 0; }
echo "rider_build=$(tr -d '\n' < "$rider/build.txt")"
echo "rider_version=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' "$rider/product-info.json" | head -1)"
echo "gdscript_plugin_sha256=$(sha256sum "$jar" | cut -d' ' -f1)"
