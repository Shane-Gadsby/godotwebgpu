#!/usr/bin/env bash
# 2D shadows on the Compatibility renderer (task 902): a light draws only the occluders it reaches, and only when
# something it draws from changed. Exports ./project from a WebGL 2 template, loads it in real-GPU Chrome on a hidden
# display and counts the occluder draws a frame; then draws 16 changes natively (OpenGL 3), one after another, and each
# must give the same picture as the same changes made before the first frame (~3 min).
# REFERENCE=<editor binary from before a change> also compares those pictures with that binary's (needs python3 PIL).
#   webgpu_tests/gl_shadows_2d/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
W="$(realpath "$W")"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
FAILED=0
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@" || FAILED=1
[[ "$*" == *--counts-only* ]] && exit $FAILED

mkdir -p "$W/native/fresh" "$W/native/changed" "$W/xdg"
rm -rf "$W/native/project"
cp -r "$HERE/project" "$W/native/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"
timeout 120 "$EDITOR" --headless --path "$W/native/project" --import >"$W/native/import.log" 2>&1

native() { # <binary> <log> <user args>...
	local bin="$1" log="$2"
	shift 2
	timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$bin" --path "$W/native/project" \
		--rendering-driver opengl3 --audio-driver Dummy --resolution 640x360 -- "$@" >"$log" 2>&1
}

native "$EDITOR" "$W/native/changed.log" cases=1 shots="$W/native/changed"
for k in $(seq 0 16); do
	native "$EDITOR" "$W/native/fresh_$k.log" cases=1 fresh=$k shot="$W/native/fresh/$k.png"
	if cmp -s "$W/native/changed/$k.png" "$W/native/fresh/$k.png"; then
		echo "ok   native change $k: the same picture as made before the first frame"
	else
		echo "FAIL native change $k: the picture differs from the fresh one (or is missing)"
		FAILED=1
	fi
done
if [[ -n "${REFERENCE:-}" ]]; then
	mkdir -p "$W/native/reference"
	native "$REFERENCE" "$W/native/reference.log" cases=1 shots="$W/native/reference"
	# Not byte for byte: the atlas is sampled with linear filtering, so a texel at a shadow's edge blends with whatever is
	# behind it, an occluder a light does not draw any more because it cannot reach the light's rectangle (as Forward+ and
	# Mobile, which draw neither). That is under 250 single pixels here; a lost shadow is thousands.
	python3 -I - "$W/native/changed" "$W/native/reference" <<'PY' || FAILED=1
import sys
from PIL import Image, ImageChops
failed = False
for k in range(17):
    a, b = (Image.open(f"{d}/{k}.png").convert("RGB") for d in sys.argv[1:3])
    n = sum(1 for p in ImageChops.difference(a, b).getdata() if max(p))
    failed |= n > 400
    print(f"{'FAIL' if n > 400 else 'ok  '} native change {k}: {n} pixels differ from the reference binary's picture")
sys.exit(failed)
PY
fi
grep -h adapter "$W/native/changed.log"
exit $FAILED
