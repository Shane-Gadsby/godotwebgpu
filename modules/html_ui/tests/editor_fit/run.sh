#!/usr/bin/env bash
# The UI screen fits its slot at 1280x720, 1920x1080 and 2560x1440: before and after an element is selected, after the window is made
# smaller, with every tab of the cascade shown in its dock, and (task 733) the page with the whole screen: the size of the page view is printed
# ("PAGE ... page view WxH of a WxH window") with the bottom panel closed and with Source or Styles open, and the docks are remembered by the
# layout. A windowed editor on a hidden display (Xvfb), driven by
# driver/addons/fit_driver, on a scratch copy of examples/jam_ui with its own editor settings. Prints "[FIT-TEST] PASS|FAIL ..." per check
# and exits with the number that failed.
#
#   run.sh [editor binary]        SHOTS=<dir> saves a screenshot per page and size; KEEP=1 keeps the scratch copy.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
FAILED=0
# Each run starts the editor at the first size, then sets the window to the others in turn (so "after resizing down" is real).
RUNS="${FIT_RUNS:-2560x1440,1920x1080,1280x720 1920x1080 1280x720}"
PAGES="${FIT_PAGES:-res://screens/options.html}"
for RUN in $RUNS; do
	START="${RUN%%,*}"
	P="$WORK/project_$START"
	rm -rf "$P"
	mkdir -p "$P"
	cp -r "$ROOT/modules/html_ui/examples/jam_ui/." "$P/"
	cp -r "$HERE/driver/addons" "$P/addons"
	sed -i 's#^\[editor_plugins\]##; /^enabled=/d' "$P/project.godot"
	printf '\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/fit_driver/plugin.cfg")\n' >> "$P/project.godot"
	mkdir -p "$WORK/xdg_$START"/{config,data,cache}
	export XDG_CONFIG_HOME="$WORK/xdg_$START/config" XDG_DATA_HOME="$WORK/xdg_$START/data" XDG_CACHE_HOME="$WORK/xdg_$START/cache"
	"$EDITOR" --headless --path "$P" --import >/dev/null 2>&1 || true
	echo "== window sizes $RUN"
	FIT_TEST=1 FIT_SIZES="$RUN" FIT_PAGES="$PAGES" FIT_SHOTS="${SHOTS:-}" \
		timeout "${TIMEOUT:-400}" xvfb-run -a -s "-screen 0 2560x1440x24" \
		"$EDITOR" --editor --path "$P" --resolution "$START" --position 0,0 --rendering-driver opengl3 > "$WORK/editor_$START.log" 2>&1
	grep -E "\[FIT-TEST\]|SCRIPT ERROR|Parse Error|min=|chain|tabs |2D screen|drag from|after -" "$WORK/editor_$START.log"
	if ! grep -q "SUMMARY" "$WORK/editor_$START.log"; then
		echo "FAIL the driver never finished at $START (KEEP=1 keeps $WORK/editor_$START.log)"
		FAILED=$((FAILED + 1))
	else
		N=$(grep -c "\[FIT-TEST\] FAIL" "$WORK/editor_$START.log")
		FAILED=$((FAILED + N))
	fi
done
echo "editor_fit: $FAILED failed"
exit "$FAILED"
