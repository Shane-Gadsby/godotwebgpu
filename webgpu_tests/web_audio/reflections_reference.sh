#!/usr/bin/env bash
# Writes (--write) or checks reflections_reference.bin: a run of the engine's own early-reflection delay line
# (servers/audio/audio_reflections.cpp) on noise, which run_tests.mjs replays through the web driver's DelayNodes and
# GainNodes. Needs an editor built with tests=yes (dev_mode=yes implies it). Write it again after any change to the delay
# line.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
here="$(dirname "$(readlink -f "$0")")"
root="$(dirname "$(dirname "$here")")"
editor="${GODOT_EDITOR:-$(ls "$root"/bin/godot.linuxbsd.editor.dev*.x86_64 2>/dev/null | head -1)}"
[ -x "$editor" ] || { echo "No editor with tests: set GODOT_EDITOR (scons platform=linuxbsd target=editor dev_mode=yes)" >&2; exit 2; }
export GODOT_REFLECTIONS_REFERENCE="$here/reflections_reference.bin"
if [ "${1:-}" = "--write" ]; then
	export GODOT_REFLECTIONS_REFERENCE_WRITE=1
fi
"$editor" --headless --test --test-case="*AudioReflections*reference run for the web driver*"
