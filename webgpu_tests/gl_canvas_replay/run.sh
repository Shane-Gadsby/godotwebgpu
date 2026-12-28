#!/usr/bin/env bash
# The Compatibility renderer draws an unchanged canvas from the batches it recorded before (task 917). Runs ./project on a hidden
# display with and without that (GODOT_NO_CANVAS_REPLAY=1): every picture must be identical, the unchanged HUD must have been
# replayed, and the frame after every change must have been recorded again.
#   webgpu_tests/gl_canvas_replay/run.sh [editor binary] [work dir]
# WEB_TEMPLATE=<WebGL 2 web template zip> draws both runs as a web export in headed system Chrome on the card instead
# (web.mjs; PLAYWRIGHT_DIR as for the other harnesses; take `pb lock gpu` first).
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
if [[ -n "${WEB_TEMPLATE:-}" ]]; then
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/web.mjs" "$GODOT" "$WEB_TEMPLATE" "$W" || exit 1
else
	run on
	run off GODOT_NO_CANVAS_REPLAY=1
fi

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
# Of the HUD's renders (the canvas of most items) in the given PHASE of the run with replay, the number whose line matches.
hud() { # <phase> <pattern>
	awk -v phase="$1" '/^PHASE/ { on = ($2 == phase) } on && /Canvas \(GLES3\) work/ { split($0, f, /items=/); if (f[2] + 0 >= 15) print }' "$W/on.log" | grep -cE "$2"
}
# The HUD is drawn in parts, a canvas group between them; the part with the label is most of it. "items=N ... hashed=N" is a
# frame in which all of it was looked at.
for every in 1 2; do
	frames=$(hud "restless$every" .)
	looked=$(hud "restless$every" 'items=([0-9]+) .*hashed=\1$')
	if [[ $frames -ge 100 && $looked -le 30 ]]; then
		say "PASS a HUD changing every $every frame(s) was looked at in $looked of $frames frames"
	else
		say "FAIL a HUD changing every $every frame(s) was looked at in $looked of $frames frames (at most 30 of 100 or more)"
	fi
done
if [[ $(hud still ' recorded=0 ') -ge 25 ]]; then
	say "PASS the HUD was replayed again after it stopped ($(hud still ' recorded=0 ') of $(hud still .) frames)"
else
	say "FAIL the HUD was replayed in $(hud still ' recorded=0 ') of $(hud still .) frames after it stopped"
fi
if [[ -n "${WEB_TEMPLATE:-}" ]]; then
	times=$(grep "^TIME_PIXEL" "$W/on.log" | sort -u | wc -l)
	if [[ $times -gt 3 ]]; then
		say "PASS the TIME shader showed $times colours with replay on"
	else
		say "FAIL the TIME shader showed $times colours with replay on"
	fi
fi
exit $fail
