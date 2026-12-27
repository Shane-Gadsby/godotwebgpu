#!/usr/bin/env bash
# The Compatibility renderer draws an unchanged canvas from the batches it recorded before (task 917). Runs ./project on a hidden
# display with and without that (GODOT_NO_CANVAS_REPLAY=1): every picture must be identical, the unchanged HUD must have been
# replayed, and the frame after every change must have been recorded again.
#   webgpu_tests/gl_canvas_replay/run.sh [editor binary] [work dir]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
W="${2:-$(mktemp -d)}"
mkdir -p "$W/xdg" "$W/on" "$W/off"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"

run() { # <name> <env...>
	local name="$1"
	shift
	env "$@" GODOT_CANVAS_WORK_LOG=1 xvfb-run -a -s "-screen 0 1280x720x24" timeout 300 "$GODOT" --path "$W/project" \
		--rendering-method gl_compatibility --audio-driver Dummy --fixed-fps 60 -- "out=$W/$name" >"$W/$name.log" 2>&1
}
run on
run off GODOT_NO_CANVAS_REPLAY=1

fail=0
say() {
	echo "$1"
	[[ "$1" == FAIL* ]] && fail=1
}
for name in on off; do
	grep -q "^DONE" "$W/$name.log" || say "FAIL the $name run did not finish: $W/$name.log"
	grep -E "^(SCRIPT )?ERROR" "$W/$name.log" | head -5
	grep -qE "^(SCRIPT )?ERROR" "$W/$name.log" && fail=1
done
count=0
differ=()
for png in "$W"/off/*.png; do
	count=$((count + 1))
	cmp -s "$png" "$W/on/$(basename "$png")" || differ+=("$(basename "$png" .png)")
done
if [[ $count -gt 0 && ${#differ[@]} -eq 0 ]]; then
	say "PASS $count pictures identical with and without replay"
else
	say "FAIL of $count pictures these differ: ${differ[*]:-none written} ($W)"
fi
replayed() { grep -c "replayed=[1-9]" "$W/$1.log"; }
if [[ $(replayed off) -eq 0 && $(replayed on) -gt 100 ]]; then
	say "PASS $(replayed on) canvas renders were replayed, none with GODOT_NO_CANVAS_REPLAY"
else
	say "FAIL replayed canvas renders: $(replayed on) with replay, $(replayed off) without"
fi
exit $fail
