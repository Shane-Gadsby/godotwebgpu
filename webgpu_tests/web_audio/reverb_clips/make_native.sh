#!/usr/bin/env bash
# Records the native clips (reverb_clips.mjs makes the web ones from the impulse responses and the dry sound this writes):
#   ./make_native.sh <editor binary> <output dir> [<editor from before a change>]
# make_source.py makes the sound first (48 kHz, the mix rate project.godot asks for). Then each of a small room, a hall (at High
# quality, its reverb is 3 s) and open ground, with the reverb off and on, each about 11 s long in real time. Everything it plays
# goes to the Dummy driver: nothing is audible.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../lib/silent.sh"
editor="$1"
out="$(readlink -f "$2")"
here="$(dirname "$(readlink -f "$0")")"
mkdir -p "$out"
python3 "$here/make_source.py" 48000 "$out/source.f32" --report > "$out/source_report.txt"
for room in small hall outdoor; do
	quality=1
	if [ "$room" = "hall" ]; then
		quality=2
	fi
	for mode in off on; do
		"$editor" --headless --audio-driver Dummy --path "$here" -- --room=$room --mode=$mode --quality=$quality \
			--out="$out/native_${room}_$mode.wav" --ir="$out/native_${room}.ir.f32" --source="$out/source.f32" \
			--stats="$out/native_${room}_$mode.json"
	done
done
# The next room (per-room reverb): the listener is in a small room, the sound plays in a hall behind a wall. Reverb off; on with
# the listener's room's reverb for every sound (per_room=0, how it was before zones); on with the hall's own (per_room=1).
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=next --mode=off --quality=2 \
	--out="$out/native_next_off.wav" --source="$out/source.f32" --stats="$out/native_next_off.json"
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=next --mode=on --per_room=0 --quality=2 \
	--out="$out/native_next_one.wav" --ir="$out/native_next_one.ir.f32" --source="$out/source.f32" --stats="$out/native_next_one.json"
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=next --mode=on --per_room=1 --quality=2 \
	--out="$out/native_next_per.wav" --ir="$out/native_next_per.ir.f32" --ir_zone="$out/native_next_per.zone.ir.f32" \
	--source="$out/source.f32" --stats="$out/native_next_per.json"
# A doorway: the same two rooms with a door in the wall, the sound in the hall seen through it. Reverb off; per_room=0 (how a
# sound the listener could see was heard before 2026-12-08, with the listener's room's reverb); per_room=1 (the hall's tail at
# the share of the hall the listener sees, and the small room at what reaches it).
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=door --mode=off --quality=2 \
	--out="$out/native_door_off.wav" --source="$out/source.f32" --stats="$out/native_door_off.json"
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=door --mode=on --per_room=0 --quality=2 \
	--out="$out/native_door_one.wav" --ir="$out/native_door_one.ir.f32" --source="$out/source.f32" --stats="$out/native_door_one.json"
"$editor" --headless --audio-driver Dummy --path "$here" -- --room=door --mode=on --per_room=1 --quality=2 \
	--out="$out/native_door_per.wav" --ir="$out/native_door_per.ir.f32" --ir_zone="$out/native_door_per.zone.ir.f32" \
	--source="$out/source.f32" --stats="$out/native_door_per.json"
# An editor from before a change (the optional third argument): the next room with per_room=1 as it sounded then, for a before
# and after of one scene (the listener's room ringing from what came through the wall is new on 2026-12-08).
if [ -n "${3:-}" ]; then
	"$3" --headless --audio-driver Dummy --path "$here" -- --room=next --mode=on --per_room=1 --quality=2 \
		--out="$out/native_next_per_before.wav" --source="$out/source.f32" --stats="$out/native_next_per_before.json"
fi
