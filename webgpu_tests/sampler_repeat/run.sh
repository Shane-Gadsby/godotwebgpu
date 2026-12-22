#!/usr/bin/env bash
# A repeating texture repeats (board task 574), native Vulkan Forward+ in a window (a hidden Xvfb display when there is no
# DISPLAY). check.gd draws a random texture four tiles across with each texture filter and compares a pixel with the one
# a tile away. web.sh is the same in a web export on the real GPU. On the web before task 574 the NEAREST filter showed
# the first tile once and stretched its edge after it (the proof the check can fail).
# Usage: run.sh [godot binary]      OUT_DIR=<dir> keeps the stills      Hold the local gpu lock when the GPU is shared.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-}"
if [[ -z "$GODOT" ]]; then
	for c in "$ROOT/bin/godot.linuxbsd.editor.dev.x86_64" "$ROOT/bin/godot.linuxbsd.editor.x86_64"; do
		[[ -x "$c" ]] && GODOT="$c" && break
	done
fi
[[ -x "$GODOT" ]] || { echo "no editor binary (pass one as the first argument)"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/native.gd "$HERE"/check.gd "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="sampler_repeat"\n' > "$WORK/project.godot"
[[ -n "${OUT_DIR:-}" ]] && mkdir -p "$OUT_DIR"
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
runner=()
if [[ -z "${DISPLAY:-}" ]]; then
	command -v xvfb-run > /dev/null || { echo "SKIP needs a display or xvfb-run"; exit 0; }
	runner=(xvfb-run -a -s "-screen 0 1600x1000x24")
fi
timeout 300 "${runner[@]}" "$GODOT" --rendering-driver vulkan --resolution 960x540 --path "$WORK" -s native.gd 2>&1 | grep -E '^(RESULT|CHECK)|ERROR|SCRIPT ERROR'
exit "${PIPESTATUS[0]}"
