#!/usr/bin/env bash
# A converted page against the Control scene it came from, drawn in the same window, for three scenes (a menu, a settings screen, a HUD) in the default
# theme and a custom one (task 663). Windowed under Xvfb on the real GPU, about a minute. Exit 0 when every scene is within the tolerance in run.gd.
# OUT=<folder> keeps the pictures.
#
#   run.sh [<godot editor binary>] [<scene name>]
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="$(realpath "${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}")"
only="${2:-}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp -r "$here" "$work/project"
rm -f "$work/project/run.sh"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache" PULSE_SINK=claude_silent
unset WAYLAND_DISPLAY
log="$work/log"
timeout 120 "$binary" --headless --no-header --path "$work/project" --import >/dev/null 2>&1 || true
args=()
[ -n "${OUT:-}" ] && args+=("out=$OUT")
[ -n "$only" ] && args+=("only=$only")
xvfb-run -a -s "-screen 0 1280x800x24" timeout 300 "$binary" --path "$work/project" --audio-driver Dummy -- "${args[@]}" >"$log" 2>&1
code=$?
grep -E "^adapter|^ok|^FAIL|^scene_to_html_pictures|SCRIPT ERROR|Parse Error" "$log"
grep -q "^scene_to_html_pictures: PASS" "$log" && [ $code -eq 0 ]
