#!/usr/bin/env bash
# A burst of text with new glyphs in one frame must not grow the device's staging memory (board task 536,
# webgpu_notes/TASKS.md). Native Vulkan, in a window under Xvfb on the real card: sixty labels with glyphs the atlases have never held are added in
# one frame, and the video memory that is neither a texture nor a buffer (the upload staging blocks, 256 KB each) is compared before
# and after. Before the fix it grew by 46 MB for this burst, now by 1.5 MB. The text must also be drawn (lit pixels), or the
# test proves nothing.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64; a template_release works too); about 15 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
LIMIT_MB="${LIMIT_MB:-5}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="text_atlas_staging"\n[display]\nwindow/size/viewport_width=1200\nwindow/size/viewport_height=720\nwindow/vsync/vsync_mode=0\n[rendering]\nrenderer/rendering_method="forward_plus"\n' > "$WORK/project.godot"
mkdir -p "$WORK/shots"
export XDG_CONFIG_HOME="$WORK/xdg/c" XDG_DATA_HOME="$WORK/xdg/d" XDG_CACHE_HOME="$WORK/xdg/k"
log="$WORK/run.log"
timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
	-s main.gd -- "shots=${SHOTS:-$WORK/shots}" > "$log" 2>&1
rc=$?
result="$(grep -o '^RESULT .*' "$log")"
other="$(sed -n 's/.*other_mb=\([-0-9.]*\).*/\1/p' <<< "$result")"
pixels="$(sed -n 's/.*pixels=\([0-9]*\).*/\1/p' <<< "$result")"
if [[ $rc == 0 && -n "$other" && "$pixels" -gt 5000 ]] && awk -v o="$other" -v l="$LIMIT_MB" 'BEGIN{exit !(o < l)}' && ! grep -q 'SCRIPT ERROR\|SHADER ERROR' "$log"; then
	echo "PASS: ${result#RESULT } (limit $LIMIT_MB MB)"
	exit 0
fi
echo "FAIL (exit $rc, limit $LIMIT_MB MB): ${result:-no result}"
grep -m5 'ERROR' "$log"
exit 1
