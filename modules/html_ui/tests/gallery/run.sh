#!/usr/bin/env bash
# The gallery tier (task 656): every page of the UI kit (or of any folder) in every state, look, colour scheme and text scale of the
# standard set, as the editor's HTML Gallery dock shows them, each held against its golden picture. Needs an editor built from this tree
# (EDITOR_BIN overrides bin/godot.linuxbsd.editor.x86_64).
#   tests/gallery/run.sh                      headless, seconds: every cell is built (state held, look and scale applied, no engine error)
#   tests/gallery/run.sh --pictures           every cell drawn on a hidden display (Vulkan) and compared with its golden
#   tests/gallery/run.sh --update-goldens     writes the goldens from what the window shows: look at them, then commit
#   tests/gallery/run.sh --only=screens/menu  only the pages whose id contains one of these (comma separated)
#   tests/gallery/run.sh --matrix=all         every combination, not the standard set (the editor dock's full grid)
# Another project: PROJECT=/path/to/project tests/gallery/run.sh --root=res://ui --golden=res://tests/gallery/golden --kit=
# The goldens are the kit's own: kits/game_ui/tests/gallery/golden/<page>/<cell>.png, 640x360 (the page at 1280x720, halved). A
# failure writes the actual picture and a diff to user://gallery_output/<page>/ (HTML_UI_TEST_OUTPUT=<dir> moves it).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
G="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
PROJECT="${PROJECT:-$ROOT/modules/html_ui/kits/game_ui}"
cd "$PROJECT"
if [[ " $* " == *" --pictures "* || " $* " == *" --update-goldens "* ]]; then
	SILENT=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
	{ [[ -x "$SILENT" ]] && pactl info >/dev/null 2>&1; } || SILENT="" # no PulseAudio server in a build-queue job
	exec $SILENT xvfb-run -a -s "-screen 0 1920x1080x24" "$G" --path . --resolution 480x270 --rendering-driver vulkan -s "$HERE/gallery_run.gd" -- "$@"
fi
exec "$G" --headless --path . -s "$HERE/gallery_run.gd" -- "$@"
