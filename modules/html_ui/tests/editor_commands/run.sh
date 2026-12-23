#!/usr/bin/env bash
# The UI screen's command list in a windowed editor on a hidden display (Xvfb), driven by driver/addons/cmd_driver, on a scratch copy of
# examples/jam_ui with its own editor settings: every action has a shortcut and a palette entry, no default key clashes with Godot's own,
# some shortcuts press through, the right-click menus open and run a command, and the palette and Editor Settings list the commands. Also
# (task 730) the element tree dock: it is a tab with FileSystem below Scene, choosing in it and in the page moves the other, the filter, closing and opening
# it, the screen left and come back to, and the Add Element menu. The window is 1920x1080: with the tree in a dock the page needs no 2560 px.
# (task 733) Source and the cascade as two docks of the bottom panel: tabs beside Output, closed by default, brought up by the commands that need
# them, Source floated beside the page and put back, the page the whole width of the screen. Prints "[CMD-TEST] PASS|FAIL ..." per check and
# exits with the number that failed.
#
#   run.sh [editor binary]        SHOTS=<dir> saves screenshots (menus, palette, shortcuts list); KEEP=1 keeps the scratch copy and log.
#                                 SIZE=2560x1440 changes the window (default 1920x1080). LOOK=1 also saves the Styles pane's looks (task 732), with
#                                 EXTRA_CSS=<file> appended to the scratch copy's css/theme.css so the pane has at-rules and variables to show.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
unset WAYLAND_DISPLAY
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
P="$WORK/project"
mkdir -p "$P"
cp -r "$ROOT/modules/html_ui/examples/jam_ui/." "$P/"
cp -r "$HERE/driver/addons" "$P/addons"
[[ -n "${EXTRA_CSS:-}" ]] && cat "$EXTRA_CSS" >> "$P/css/theme.css"
SIZE="${SIZE:-1920x1080}"
sed -i 's#^\[editor_plugins\]##; /^enabled=/d' "$P/project.godot"
printf '\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/cmd_driver/plugin.cfg")\n' >> "$P/project.godot"
mkdir -p "$WORK/xdg"/{config,data,cache}
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
"$EDITOR" --headless --path "$P" --import >/dev/null 2>&1 || true
CMD_TEST=1 CMD_LOOK="${LOOK:-}" CMD_PAGE="${CMD_PAGE:-res://screens/options.html}" CMD_SHOTS="${SHOTS:-}" \
	timeout "${TIMEOUT:-300}" xvfb-run -a -s "-screen 0 ${SIZE}x24" \
	"$EDITOR" --editor --single-window --path "$P" --resolution "$SIZE" --position 0,0 --rendering-driver opengl3 > "$WORK/editor.log" 2>&1
grep -E "\[CMD-TEST\]|SCRIPT ERROR|Parse Error" "$WORK/editor.log"
if ! grep -q "SUMMARY" "$WORK/editor.log"; then
	echo "FAIL the driver never finished (KEEP=1 keeps $WORK/editor.log)"
	[[ -n "${KEEP:-}" ]] && echo "log: $WORK/editor.log"
	exit 1
fi
FAILED=$(grep -c "\[CMD-TEST\] FAIL" "$WORK/editor.log")
echo "editor_commands: $FAILED failed"
exit "$FAILED"
