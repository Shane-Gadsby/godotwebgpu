#!/usr/bin/env bash
# The engine's HTML and CSS formatter (Reformat Code, --html-format) against what Rider's own formatters made of the same files
# (webgpu_notes/TASKS.md, board tasks 318 and 373). Every inputs/<group>/<file> is formatted with the group's settings
# (inputs/<group>.args holds the engine's command line options for them, inputs/<group>.settings the Rider code style they stand
# for, which record.sh records them with; no files means the defaults) and must equal rider/<group>/<file>, which record.sh made
# with Rider. The files of inputs/ranges/ are formatted over the lines inputs/ranges.txt
# names, as Rider's Reformat Code does for a selection. inputs/known/ holds the files where the engine deliberately differs: the
# engine's expected output is in ours/known/ and must still differ from Rider's, so a change either way is noticed. Each output is
# also formatted again and must not change (the ranged ones are not: a second pass lays out the lines of the range again). Every
# known file needs a line `known/<file>: <reason>` in known.txt: a difference nobody explained is a bug.
#
#   run.sh [path to the editor binary]        default: bin/godot.linuxbsd.editor.x86_64 in this tree
#   MUTATE=1 run.sh                           proves the check can fail: formats with a 2 space indent instead
#   WRITE_OURS=1 run.sh                       rewrites ours/known/ from the engine (after a change of a known difference; read the diff)
set -u
here="$(cd "$(dirname "$0")" && pwd)"
godot="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
extra=()
[ "${MUTATE:-0}" = 1 ] && extra=(--indent-size 2)
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

fail=0; checked=0
for input in "$here"/inputs/*/*.html "$here"/inputs/*/*.css; do
	[ -e "$input" ] || continue
	rel="${input#"$here"/inputs/}"
	group="${rel%%/*}"
	out="$work/$rel"
	mkdir -p "$(dirname "$out")"
	range=()
	if [ "$group" = ranges ]; then
		span="$(awk -v f="$rel" '$1 == f { for (i = 2; i <= NF; i++) print $i }' "$here/inputs/ranges.txt")"
		for s in $span; do range+=(--range "$s"); done
	fi
	group_args=()
	[ -f "$here/inputs/$group.args" ] && read -r -a group_args < "$here/inputs/$group.args"
	"$godot" --headless --html-format --stdin --stdin-path "/tmp/html_rider_format/$rel" "${range[@]}" "${group_args[@]}" "${extra[@]}" < "$input" > "$out" 2> "$out.err" || {
		echo "FAIL (engine error) $rel: $(head -1 "$out.err")"; fail=$((fail + 1)); continue; }
	checked=$((checked + 1))
	if [ "$group" != ranges ]; then
		again="$out.again"
		"$godot" --headless --html-format --stdin --stdin-path "/tmp/html_rider_format/$rel" "${group_args[@]}" "${extra[@]}" < "$out" > "$again" 2>/dev/null
		if ! cmp -s "$out" "$again"; then echo "FAIL (not idempotent) $rel"; fail=$((fail + 1)); fi
	fi
	if [ "$group" = known ]; then
		[ "${WRITE_OURS:-0}" = 1 ] && { mkdir -p "$(dirname "$here/ours/$rel")"; cp "$out" "$here/ours/$rel"; }
		grep -q "^$rel: ." "$here/known.txt" || { echo "FAIL (no reason in known.txt) $rel"; fail=$((fail + 1)); }
		if ! cmp -s "$out" "$here/ours/$rel"; then echo "FAIL (known difference changed) $rel"; diff "$here/ours/$rel" "$out" | head -6; fail=$((fail + 1)); fi
		if cmp -s "$out" "$here/rider/$rel"; then echo "FAIL (known difference gone: move it out of inputs/known) $rel"; fail=$((fail + 1)); fi
	elif ! cmp -s "$out" "$here/rider/$rel"; then
		echo "FAIL (differs from Rider) $rel"; diff "$here/rider/$rel" "$out" | head -8; fail=$((fail + 1))
	fi
done
echo "html_rider_format: $checked files, $fail failures"
[ "$fail" = 0 ]
