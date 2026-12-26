#!/usr/bin/env bash
# The UI screen's preview matrix (task 657) in a windowed editor on a hidden display (Xvfb), driven by driver/addons/matrix_driver, on a
# scratch project with its own editor settings: the matrix opens from the toolbar command, each cell has its own size, theme, language,
# text size, state and input prompts, a click in a cell selects in all of them, an edit reaches all of them, off-screen cells pause, and a
# second editor finds the matrix the first one left. Prints "[MATRIX-TEST] PASS|FAIL ..." per check; exits with the number that failed.
#
#   run.sh [editor binary]     SHOTS=<dir> saves screenshots; LOOK=1 only takes the look pictures, of examples/jam_ui; KEEP=1 keeps the
#                              scratch copy and logs.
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
if [[ -n "${LOOK:-}" ]]; then
	cp -r "$ROOT/modules/html_ui/examples/jam_ui/." "$P/"
else
	cp -r "$HERE/project/." "$P/"
fi
cp -r "$HERE/driver/addons" "$P/addons"
SIZE="${SIZE:-1920x1080}"
sed -i 's#^\[editor_plugins\]##; /^enabled=/d' "$P/project.godot"
printf '\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/matrix_driver/plugin.cfg")\n' >> "$P/project.godot"
mkdir -p "$WORK/xdg"/{config,data,cache}
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
"$EDITOR" --headless --path "$P" --import >/dev/null 2>&1 || true

run() { # <pass> <log>
	MATRIX_TEST="$1" MATRIX_SHOTS="${SHOTS:-}" MATRIX_PAGE="${MATRIX_PAGE:-}" \
		timeout "${TIMEOUT:-300}" xvfb-run -a -s "-screen 0 ${SIZE}x24" \
		"$EDITOR" --editor --single-window --path "$P" --resolution "$SIZE" --position 0,0 --rendering-driver opengl3 > "$2" 2>&1
	grep -E "\[MATRIX-TEST\]|SCRIPT ERROR|Parse Error" "$2"
	if ! grep -q "SUMMARY" "$2"; then
		echo "FAIL the driver never finished (KEEP=1 keeps $2)"
		[[ -n "${KEEP:-}" ]] && echo "log: $2"
		exit 1
	fi
}

if [[ -n "${LOOK:-}" ]]; then
	MATRIX_PAGE="${MATRIX_PAGE:-res://screens/options.html}"
	run look "$WORK/look.log"
	exit 0
fi
run 1 "$WORK/first.log"
run 2 "$WORK/second.log"
FAILED=$(cat "$WORK/first.log" "$WORK/second.log" | grep -c "\[MATRIX-TEST\] FAIL")
[[ -n "${KEEP:-}" ]] && echo "work: $WORK"
echo "editor_matrix: $FAILED failed"
exit "$FAILED"
