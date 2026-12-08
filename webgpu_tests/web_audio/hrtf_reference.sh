#!/usr/bin/env bash
# Writes (--write) or checks hrtf_reference.bin: a run of the engine's own HRTF voice (servers/audio/audio_hrtf.cpp) on
# noise, which run_tests.mjs replays in the web driver's AudioWorklet. Needs an editor built with tests=yes
# (dev_mode=yes implies it). Write it again after any change to the filters or to how a voice processes.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
here="$(dirname "$(readlink -f "$0")")"
root="$(dirname "$(dirname "$here")")"
editor="${GODOT_EDITOR:-$(ls "$root"/bin/godot.linuxbsd.editor.dev*.x86_64 2>/dev/null | head -1)}"
[ -x "$editor" ] || { echo "No editor with tests: set GODOT_EDITOR (scons platform=linuxbsd target=editor dev_mode=yes)" >&2; exit 2; }
export GODOT_HRTF_REFERENCE="$here/hrtf_reference.bin"
if [ "${1:-}" = "--write" ]; then
	export GODOT_HRTF_REFERENCE_WRITE=1
fi
"$editor" --headless --test --test-case="*reference run for the web driver*"
