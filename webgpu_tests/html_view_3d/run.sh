#!/usr/bin/env bash
# HtmlView3D natively (Vulkan Forward+, windowed under Xvfb) and in a web export in real-GPU Chrome (board task 237): panels near and
# far (the mip chain), curved and lit, one behind the camera that must not draw until it is seen, and a click through the window's input.
#   run.sh [<editor binary>]   SHOTS=<folder> keeps a picture of each stage; BROWSER=firefox for Firefox. About a minute.
# Exports with bin/godot.web.template_release.wasm32.nothreads.zip (export_presets.cfg).
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
editor="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
source "$root/webgpu_tests/lib/silent.sh"
scratch="$(mktemp -d)"
trap 'rm -r "$scratch"' EXIT
export XDG_CONFIG_HOME="$scratch/config" XDG_DATA_HOME="$scratch/data"
shots_env=()
[ -n "${SHOTS:-}" ] && mkdir -p "$SHOTS" && shots_env=(SHOTS="$SHOTS")
status=0
"$editor" --headless --path "$here/project" --import >/dev/null 2>&1
env "${shots_env[@]}" xvfb-run -a -s "-screen 0 1280x720x24" timeout 60 "$editor" --path "$here/project" --resolution 1280x720 >"$scratch/native.log" 2>&1
fails=$(grep -c " FAIL \|SCRIPT ERROR" "$scratch/native.log")
if grep -q "PANEL done" "$scratch/native.log" && [ "$fails" = 0 ]; then
	echo "native: PASS ($(grep -c ' PASS ' "$scratch/native.log") checks)"
else
	echo "native: FAIL"
	grep "PANEL\|ERROR" "$scratch/native.log" | grep -v " PASS "
	status=1
fi
rm -rf "$here/export"
mkdir -p "$here/export"
"$editor" --headless --path "$here/project" --export-release Web "$here/export/index.html" >"$scratch/export.log" 2>&1
[ -f "$here/export/index.html" ] || { echo "export failed:"; tail -5 "$scratch/export.log"; exit 1; }
(cd "$here" && xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs --browser "${BROWSER:-chrome}" ${SHOTS:+--shots "$SHOTS"}) || status=1
exit $status
