#!/usr/bin/env bash
# The HTML Gallery dock in a windowed editor on a hidden display (task 656): it opens, scans a scratch copy of the UI kit's project, draws the
# pause menu's six cells as pictures, marks them against goldens, writes goldens on request and finds none different on a second draw.
# Prints "[GALLERY-TEST] PASS|FAIL ..." per check and exits with the number that failed.
#   run.sh [editor binary]     SHOTS=<dir> saves a screenshot of the dock; KEEP=1 keeps the scratch copy and the log.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
unset WAYLAND_DISPLAY
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
P="$WORK/project"
mkdir -p "$P"
cp -r "$ROOT/modules/html_ui/kits/game_ui/." "$P/"
cp -r "$HERE/addons" "$P/addons"
rm -rf "$P/tests/gallery/golden" # the first draw has no goldens: the dock says so
sed -i 's#^\[editor_plugins\]##; /^enabled=/d' "$P/project.godot"
printf '\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/gallery_driver/plugin.cfg")\n' >> "$P/project.godot"
mkdir -p "$WORK/xdg"/{config,data,cache}
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
"$EDITOR" --headless --path "$P" --import >/dev/null 2>&1 || true
GALLERY_TEST=1 GALLERY_SHOTS="${SHOTS:-}" \
	timeout "${TIMEOUT:-300}" xvfb-run -a -s "-screen 0 1920x1080x24" \
	"$EDITOR" --editor --single-window --path "$P" --resolution 1920x1080 --position 0,0 --rendering-driver vulkan > "$WORK/editor.log" 2>&1
grep -E "\[GALLERY-TEST\]|SCRIPT ERROR|Parse Error" "$WORK/editor.log"
if ! grep -q "SUMMARY" "$WORK/editor.log"; then
	echo "FAIL the driver never finished (KEEP=1 keeps $WORK/editor.log)"
	[[ -n "${KEEP:-}" ]] && echo "log: $WORK/editor.log"
	exit 1
fi
FAILED=$(grep -c "\[GALLERY-TEST\] FAIL" "$WORK/editor.log")
echo "gallery dock: $FAILED failed"
exit "$FAILED"
