#!/usr/bin/env bash
# Scroll probe: scroll sizes and scroll positions (scrollLeft and scrollTop at rest, at the start and at the end) of every element
# with an id in fixtures/*.html, Chrome against HtmlView. The Chrome numbers are committed (references/); refresh them with
# `node probe.mjs` when a fixture changes.
#
#   run.sh [--binary <godot>] [fixture ...]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
mkdir -p "$here/results"
rm -f "$here/results"/*.json
# The parity folder is a Godot project; the probe script is run from it with this folder named as data.
"$binary" --headless --path "$here/../parity" -s "$here/godot_probe.gd" -- --dir "$here" --out "$here/results" "${fixtures[@]}" 2>&1 | grep -v "^Godot Engine\|^$" || true
node "$here/compare.mjs" "${fixtures[@]}"
