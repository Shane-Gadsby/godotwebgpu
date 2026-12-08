#!/usr/bin/env bash
# Writes (--write) or checks reverb_reference.bin and reverb_zones_reference.bin (the same with two reverb zones): a run of the engine's own reverb send and convolver
# (servers/audio/audio_reverb.cpp) on noise, which run_tests.mjs replays through the web driver's GainNode and
# ConvolverNodes. Needs an editor built with tests=yes (dev_mode=yes implies it). Write it again after any change to
# the send, the convolution or the crossfade.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
here="$(dirname "$(readlink -f "$0")")"
root="$(dirname "$(dirname "$here")")"
editor="${GODOT_EDITOR:-$(ls "$root"/bin/godot.linuxbsd.editor.dev*.x86_64 "$root"/bin/godot.linuxbsd.editor.x86_64 2>/dev/null | head -1 || true)}"
[ -x "$editor" ] || { echo "No editor with tests: set GODOT_EDITOR (scons platform=linuxbsd target=editor dev_mode=yes)" >&2; exit 2; }
export GODOT_REVERB_REFERENCE="$here/reverb_reference.bin"
export GODOT_REVERB_ZONES_REFERENCE="$here/reverb_zones_reference.bin"
if [ "${1:-}" = "--write" ]; then
	export GODOT_REVERB_REFERENCE_WRITE=1
fi
"$editor" --headless --test --test-case="*AudioReverb*reference run for the web driver*"
