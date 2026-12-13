#!/usr/bin/env bash
# The device-check kit in a windowed editor under Xvfb: it drives its own pad, mouse and two-finger paths with injected input
# (selfcheck.gd) and prints SELFCHECK lines; exit 0 when none failed. Runs on a scratch copy, with a scratch user folder.
# EDITOR_BIN overrides the editor. SHOTS=<file.png> saves a screenshot of the page after the checks (SHOT_ONLY=1 skips the checks).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE" "$WORK/kit"
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config"
export KIT_EDITOR="$EDITOR" KIT_DIR="$WORK/kit" KIT_SHOT="${SHOTS:-}" KIT_SHOT_ONLY="${SHOT_ONLY:-}"
xvfb-run -a -s "-screen 0 800x1000x24" bash -c '
	unset WAYLAND_DISPLAY
	args=(--path "$KIT_DIR" --resolution 720x900 --position 0,0)
	if [[ -n "$KIT_SHOT_ONLY" ]]; then
		"$KIT_EDITOR" "${args[@]}" &
	else
		timeout "${KIT_TIMEOUT:-150}" "$KIT_EDITOR" "${args[@]}" -- --selfcheck > "$KIT_DIR/out.log" 2>&1 &
	fi
	pid=$!
	if [[ -n "$KIT_SHOT" ]]; then
		sleep "${KIT_SHOT_DELAY:-6}"
		import -window root "$KIT_SHOT"
		[[ -n "$KIT_SHOT_ONLY" ]] && kill $pid
	fi
	wait $pid
	exit $?
'
rc=$?
if [[ -f "$WORK/kit/out.log" ]]; then
	grep -E "^SELFCHECK|DEVICE_KIT|SCRIPT ERROR|ERROR:" "$WORK/kit/out.log" | cut -c1-300
fi
exit $rc
