#!/usr/bin/env bash
# Card-flip grid benchmark for 3D transforms (24 cards), native Vulkan Forward+ on the card under a hidden display.
#   run.sh [--binary <godot>] [-- <bench args: --modes=flip3d,flat2d --frames=300>]
# Run `pb proc gpu-preflight` first: the card must be free and no scons build running. Read the CPU and GPU rows, not the frame time
# (every frame is copied to Xvfb). The project is copied to a scratch folder and imported there.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
if [ "${1:-}" = "--binary" ]; then binary="$2"; shift 2; fi
[ "${1:-}" = "--" ] && shift
scratch="${SCRATCH:-$(mktemp -d /tmp/t3d_bench.XXXXXX)}"
cp -r "$here/project.godot" "$here/bench.tscn" "$here/bench.gd" "$scratch/"
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
# The wrapper needs a PulseAudio server; a build-queue job has none (PULSE_SERVER=unix:/nonexistent), so run without it there (task 768).
{ [ -x "$silent" ] && pactl info >/dev/null 2>&1; } || silent=""
$silent xvfb-run -a -s "-screen 0 1920x1080x24" timeout 600 "$binary" --path "$scratch" --rendering-driver vulkan --rendering-method forward_plus --import >/dev/null 2>&1 || true
$silent xvfb-run -a -s "-screen 0 1920x1080x24" timeout 600 "$binary" --path "$scratch" --rendering-driver vulkan --rendering-method forward_plus -- "$@" 2>&1 | grep -E "^RESULT|ERROR|SHADER" | grep -v leaked || true
echo "scratch: $scratch" >&2
