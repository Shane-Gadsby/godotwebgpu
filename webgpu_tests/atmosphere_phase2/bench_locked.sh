#!/bin/bash
# usage: sudo webgpu_tests/atmosphere_phase2/bench_locked.sh [godot editor binary] [locked MHz]
# bench.sh with the GPU's graphics clock locked (nvidia-smi -lgc needs root), so every arm runs at the same clock rather
# than flipping between boost and idle under a frame this small (webgpu_notes/TASKS.md trap 128). Only the clock lock and
# reset run as root; Godot runs as the user who called sudo. The clock is reset on any exit, failure and Ctrl+C included.
# Results land in ~/atmosphere_bench_locked/<time>.txt of that user.
set -u
if [ "$(id -u)" != 0 ] || [ -z "${SUDO_USER:-}" ]; then
	echo "Run it with sudo from your own account." >&2
	exit 1
fi
HERE="$(cd "$(dirname "$0")" && pwd)"
B="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
MHZ="${2:-2505}"
USER_HOME="$(getent passwd "$SUDO_USER" | cut -d: -f6)"
USER_ID="$(id -u "$SUDO_USER")"
OUT_DIR="$USER_HOME/atmosphere_bench_locked"
OUT="$OUT_DIR/$(date +%Y%m%d_%H%M%S)_${MHZ}MHz.txt"
sudo -u "$SUDO_USER" mkdir -p "$OUT_DIR"

reset_clock() {
	nvidia-smi -rgc > /dev/null && echo "GPU clock reset." >&2
}
trap reset_clock EXIT
trap 'exit 130' INT TERM

nvidia-smi -lgc "$MHZ,$MHZ" || exit 1
{
	echo "Locked graphics clock: $MHZ MHz; binary: $B ($(date -r "$B" '+%F %T'))"
	for run in 1 2; do
		echo "== run $run"
		sudo -u "$SUDO_USER" env XDG_RUNTIME_DIR="/run/user/$USER_ID" HOME="$USER_HOME" PULSE_SINK=claude_silent \
			"$HERE/bench.sh" "$B"
	done
} 2>&1 | sudo -u "$SUDO_USER" tee "$OUT"
echo "Results: $OUT"
