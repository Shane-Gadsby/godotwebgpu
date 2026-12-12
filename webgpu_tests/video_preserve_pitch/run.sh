#!/usr/bin/env bash
# VideoStreamPlayer.preserve_pitch end to end (TASKS.md 4.139-ish, board task 325): a 440 Hz clip plays in a real
# VideoStreamPlayer at 0.5x, 1.5x and 2x, and the audio the engine mixes (recorded from the Master bus on the Dummy audio driver, no sound
# device) must keep 440 Hz with preserve_pitch on and follow the speed (220, 660, 880 Hz) with it off, as stock Godot does.
# Headless, no GPU, about 30 s. Needs ffmpeg (libtheora, libvorbis), python3 with numpy.
# Usage: run.sh [godot binary]           MUTATE=1 turns the property off in the "on" runs, so those checks must fail.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="${WORK:-$(mktemp -d)}"
[[ -n "${KEEP:-}" ]] || trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/project"
cp "$HERE/project/"* "$WORK/project/"
CLIP="$WORK/sine440.ogv"
ffmpeg -y -hide_banner -loglevel error -f lavfi -i "testsrc=size=160x120:rate=15:duration=10" \
	-f lavfi -i "sine=frequency=440:sample_rate=44100:duration=10" -c:v libtheora -q:v 5 -c:a libvorbis -q:a 6 -ac 2 "$CLIP"

render() { # <speed> <preserve> <out.wav>
	timeout 120 "$GODOT" --headless --audio-driver Dummy --path "$WORK/project" \
		-- "clip=$CLIP" "speed=$1" "preserve=$2" seconds=5 "out=$3" >"$3.log" 2>&1 || { echo "godot failed:"; tail -5 "$3.log"; exit 1; }
}
hz_of() { python3 -I "$HERE/analyse.py" "$1" --from 1.5 --to 4.5 | sed -E 's/.*hz=([0-9.]+).*/\1/'; }

fail=0
check() { # <description> <measured hz> <expected hz>
	if python3 -c "import sys; sys.exit(0 if abs($2 / $3 - 1) < 0.02 else 1)"; then
		echo "PASS $1: $2 Hz (expected $3)"
	else
		echo "FAIL $1: $2 Hz (expected $3)"
		fail=1
	fi
}
on=1
[[ -z "${MUTATE:-}" ]] || on=0
for speed in 0.5 1.5 2.0; do
	render "$speed" "$on" "$WORK/on_$speed.wav"
	check "preserve_pitch on keeps the pitch at ${speed}x" "$(hz_of "$WORK/on_$speed.wav")" 440
	render "$speed" 0 "$WORK/off_$speed.wav"
	check "preserve_pitch off follows the speed at ${speed}x" "$(hz_of "$WORK/off_$speed.wav")" "$(python3 -c "print(440 * $speed)")"
done
render 1.0 1 "$WORK/on_1.wav"
check "preserve_pitch on at 1x is untouched" "$(hz_of "$WORK/on_1.wav")" 440
exit $fail
