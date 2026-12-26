#!/usr/bin/env bash
# HDR 2D blends in linear light on the Compatibility renderer (board task 920): project/main.gd draws every kind of 2D blend,
# 2D over 3D, 3D over a 2D background and an HDR viewport on a 3D quad, natively on Forward+ and Compatibility (hidden
# display), and with a WebGL 2 template also in real-GPU Chrome; each picture is compared with Forward+'s (~1 min).
#   run.sh [editor binary] [work dir]      TEMPLATE=<webgl template zip> adds the web runs
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
W="${2:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
mkdir -p "$W/config" "$W/data" "$W/cache" "$W/shots"
export XDG_CONFIG_HOME="$W/config" XDG_DATA_HOME="$W/data" XDG_CACHE_HOME="$W/cache"
rm -rf "$W/project" && cp -r "$HERE/project" "$W/project"
"$EDITOR" --headless --path "$W/project" --import >/dev/null 2>&1 || true
MODES="2d 3d canvas glow 3donly in3d"
for renderer in forward_plus gl_compatibility; do
	driver=vulkan
	[[ $renderer == gl_compatibility ]] && driver=opengl3
	for mode in $MODES; do
		rm -f "$W/shots/$renderer-$mode.png"
		timeout 120 xvfb-run -a -s "-screen 0 640x480x24" "$EDITOR" --path "$W/project" --rendering-driver $driver \
				--rendering-method $renderer --position 0,0 ++ $mode "$W/shots/$renderer-$mode.png" >"$W/shots/$renderer-$mode.log" 2>&1
		grep -E "^(ERROR|SCRIPT ERROR)|SHADER ERROR" "$W/shots/$renderer-$mode.log" | head -5
	done
done
web=""
if [[ -n "${TEMPLATE:-}" ]]; then
	PROJECT_DIR="$HERE/project" RESIZE_POLICY=2 "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_web.mjs" --dir "$W/export/site" --shots "$W/shots" --modes "$MODES" || exit 1
	web=webgl
fi
python3 "$HERE/check.py" "$W/shots" $MODES $web
rc=$?
echo "pictures in $W/shots"
exit $rc
