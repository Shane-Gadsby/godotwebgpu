#!/usr/bin/env bash
# The engine's `rider` formatter preset against what Rider's own GDScript formatter made of the same files
# (webgpu_notes/TASKS.md, board task 308). Every inputs/<group>/<file>.gd is formatted with the default settings and must
# equal rider/<group>/<file>.gd, which record.sh made with Rider. inputs/known/ holds the files where the engine deliberately
# differs (Rider's `! a` and `~ a`, `a %b`, an inner class's first enum losing its indentation): the engine's expected
# output is in ours/known/ and must still differ from Rider's, so a change either way is noticed. Each output is also
# formatted again and must not change.
#
#   run.sh [path to the editor binary]        default: bin/godot.linuxbsd.editor.x86_64 in this tree
#   MUTATE=1 run.sh                           proves the check can fail: formats with the godot preset instead
set -u
here="$(cd "$(dirname "$0")" && pwd)"
godot="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
preset="rider"
[ "${MUTATE:-0}" = 1 ] && preset="godot"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

fail=0; checked=0
for input in "$here"/inputs/*/*.gd; do
	rel="${input#"$here"/inputs/}"
	group="${rel%%/*}"
	out="$work/$rel"
	mkdir -p "$(dirname "$out")"
	"$godot" --headless --gdscript-format --preset "$preset" --stdin --stdin-path "$rel" < "$input" > "$out" 2> "$out.err" || {
		echo "FAIL (engine error) $rel: $(head -1 "$out.err")"; fail=$((fail + 1)); continue; }
	checked=$((checked + 1))
	again="$out.again"
	"$godot" --headless --gdscript-format --preset "$preset" --stdin --stdin-path "$rel" < "$out" > "$again" 2>/dev/null
	if ! cmp -s "$out" "$again"; then echo "FAIL (not idempotent) $rel"; fail=$((fail + 1)); fi
	if [ "$group" = known ]; then
		if ! cmp -s "$out" "$here/ours/$rel"; then echo "FAIL (known difference changed) $rel"; diff "$here/ours/$rel" "$out" | head -6; fail=$((fail + 1)); fi
		if cmp -s "$out" "$here/rider/$rel"; then echo "FAIL (known difference gone: move it out of inputs/known) $rel"; fail=$((fail + 1)); fi
	elif ! cmp -s "$out" "$here/rider/$rel"; then
		echo "FAIL (differs from Rider) $rel"; diff "$here/rider/$rel" "$out" | head -6; fail=$((fail + 1))
	fi
done
# The corpus is Rider's output, so a Rider whose formatter changed makes it stale: say so (record.sh re-records it).
if [ -f "$here/rider/RECORDED_WITH.txt" ]; then
	now="$("$here/rider_version.sh")"
	if [ "$now" != "$(cat "$here/rider/RECORDED_WITH.txt")" ]; then
		echo "NOTE: Rider is not the one that recorded rider/ (rider/RECORDED_WITH.txt); run record.sh and read git diff:"
		echo "$now" | diff "$here/rider/RECORDED_WITH.txt" - | sed 's/^/  /'
	fi
fi
echo "gdscript_rider_format: $checked files, $fail failures"
[ "$fail" = 0 ]
