#!/usr/bin/env bash
# The UI kit's tests. Needs an editor built from this tree (EDITOR_BIN overrides bin/godot.linuxbsd.editor.x86_64).
#   tests/run.sh                  logic, screens, settings, remapping, navigation, languages, sizes (headless, about 1 minute)
#   tests/run.sh --pictures       also the golden pictures (a hidden display, Vulkan, sound to the silent sink)
#   tests/run.sh --update-goldens writes tests/golden/<style>/<name>.png from what the window shows: look at them, then commit
#   tests/run.sh --only=remap,fits   only the tests whose names contain one of these
#   modules/html_ui/tests/gallery/run.sh   every page of the kit in every state, as pictures (the gallery tier, task 656)
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../../.." && pwd)"
G="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
cd "$HERE/.."
if [[ " $* " == *" --pictures "* || " $* " == *" --update-goldens "* ]]; then
	SILENT=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
	{ [[ -x "$SILENT" ]] && pactl info >/dev/null 2>&1; } || SILENT="" # no PulseAudio server in a build-queue job (task 768)
	exec $SILENT xvfb-run -a -s "-screen 0 1920x1080x24" "$G" --path . --resolution 1280x720 --rendering-driver vulkan -s res://tests/run_tests.gd -- "$@"
fi
exec "$G" --headless --path . -s res://tests/run_tests.gd -- "$@"
