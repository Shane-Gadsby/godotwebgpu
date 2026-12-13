#!/usr/bin/env bash
# Parity run: (optionally) regenerate the Chrome references, dump the layout from Godot, compare.
#
#   run.sh [--refresh-references] [--binary <godot>] [--no-godot] [--text-rendering auto|bitmap|msdf] [--verbose] [--json] [fixture ...]
#
# --refresh-references  rerun chrome_dump.mjs first (the references are committed; only do this when a fixture or
#                       Chrome changed, and commit the result)
# --binary              the Godot editor binary; default bin/godot.linuxbsd.editor.x86_64 of the worktree this
#                       script lives in
# --no-godot            skip the Godot dump and compare whatever is already in results/
# --text-rendering      paint the text from bitmap or MSDF glyphs (HtmlView.text_rendering); layout, and so the result, must not change
# Everything else is passed to compare.mjs. Exit status is compare.mjs's: 1 on any failing fixture.
set -euo pipefail
# The date fields follow the operating system's locale (Chrome follows its own); the Chrome references are made with --lang=en-US.
export GODOT_HTML_UI_LOCALE=en_US
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
refresh=0
godot=1
text_rendering=()
fixtures=()
cmp_args=()
while [ $# -gt 0 ]; do
	case "$1" in
	--refresh-references) refresh=1 ;;
	--binary) shift; binary="$1" ;;
	--no-godot) godot=0 ;;
	--text-rendering) shift; text_rendering=(--text-rendering "$1") ;;
	--verbose | --json) cmp_args+=("$1") ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done

if [ "$refresh" = 1 ]; then
	node "$here/chrome_dump.mjs" "${fixtures[@]}" --quiet >&2
fi

if [ "$godot" = 1 ]; then
	[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary (build it, or pass --binary)" >&2; exit 66; }
	# Stale results would pass a fixture the build can no longer dump: clear what we are about to regenerate.
	if [ ${#fixtures[@]} -eq 0 ]; then
		rm -f "$here"/results/*.json
	else
		for f in "${fixtures[@]}"; do rm -f "$here/results/$f.json"; done
	fi
	# --json keeps stdout clean for the dashboard: Godot's chatter goes to stderr then.
	if [[ " ${cmp_args[*]:-} " == *" --json "* ]]; then
		"$binary" --headless --path "$here" -s res://godot_dump.gd -- "${text_rendering[@]}" "${fixtures[@]}" >&2 || echo "godot_dump exited $?" >&2
	else
		"$binary" --headless --path "$here" -s res://godot_dump.gd -- "${text_rendering[@]}" "${fixtures[@]}" || echo "godot_dump exited $?" >&2
	fi
fi

node "$here/compare.mjs" "${cmp_args[@]}" "${fixtures[@]}"
