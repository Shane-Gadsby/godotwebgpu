#!/usr/bin/env bash
# The Compatibility renderer compiles the contact-hardening 2D shadow code only for what a contact light's shadow reaches
# (board task 905): counts the canvas programs compiled, natively on OpenGL 3. It also checks that the setting for a fixed soft
# edge (board task 1003) compiles none of it and draws as a PCF13 light does.
#
#   run.sh [editor binary]
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${GL_CONTACT_XVFB:-}" ]]; then
	GL_CONTACT_XVFB=1 exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
work="$(mktemp -d)"
cp -r "$HERE/project" "$work/project"
mkdir -p "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
timeout 180 "$EDITOR" --path "$work/project" --rendering-method gl_compatibility --rendering-driver opengl3 --audio-driver Dummy >"$work/run.log" 2>&1
grep -E "^GLCONTACT|OpenGL API" "$work/run.log"
if ! grep -q "^GLCONTACT done, 0 failed" "$work/run.log"; then
	echo "failed; log: $work/run.log" >&2
	grep -m5 -A3 "ERROR" "$work/run.log" >&2
	exit 1
fi
