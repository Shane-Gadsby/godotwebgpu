#!/usr/bin/env bash
# WaterSurface3D.receive_fog, native Vulkan Forward+ in a window (a hidden Xvfb display when there is no DISPLAY): the far
# sea in red fog is hazed with the property on and keeps its own colour with it off. Fails on a build from before task
# 1208, where the property did nothing. A software adapter will do: VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
# Usage: run.sh [godot binary]
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-}"
if [[ -z "$GODOT" ]]; then
	for c in "$ROOT/bin/godot.linuxbsd.editor.x86_64" "$ROOT/bin/godot.linuxbsd.editor.dev.x86_64"; do
		[[ -x "$c" ]] && GODOT="$c" && break
	done
fi
[[ -x "$GODOT" ]] || { echo "no editor binary (pass one as the first argument)"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/receive_fog.gd "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="water_fog"\n[rendering]\nwater/quality=2\nwater/underwater_effect=false\n' > "$WORK/project.godot"
# An editor-launching test never touches the user's editor settings.
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
runner=()
if [[ -z "${DISPLAY:-}" ]]; then
	command -v xvfb-run > /dev/null || { echo "SKIP needs a display or xvfb-run"; exit 0; }
	runner=(xvfb-run -a -s "-screen 0 1600x1000x24")
fi
timeout 600 "${runner[@]}" "$GODOT" --rendering-driver vulkan --resolution 960x540 --path "$WORK" -s receive_fog.gd 2>&1 | grep -E '^(RESULT|CHECK)|ERROR|SCRIPT ERROR'
exit "${PIPESTATUS[0]}"
