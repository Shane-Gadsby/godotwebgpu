#!/usr/bin/env bash
# A thread that load()s an unimported glTF during the editor's first scan must not call the main-thread-only scene preview
# (upstream godotengine/godot#125745, issue #125614, board). The importer ran
# EditorInterface::make_scene_preview() on the loading thread: "Adding children to a node inside the SceneTree is only
# allowed from the main thread", process_events() and RenderingServer.draw() off the main thread (a frozen editor on
# Windows). A windowed editor under Xvfb (preview needs window_can_draw()): the project is imported once, .godot is
# deleted so the .import file stays without its output, then the editor opens it with a plugin that loads the model from
# a Thread. Passes on the load succeeding with no "main thread" error.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 30 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/models" "$WORK/addons/repro"
cp "$ROOT/tests/data/models/suzanne.glb" "$WORK/models/zz_target.glb"
cp "$HERE/plugin.gd" "$WORK/addons/repro/"
printf '[plugin]\nname="repro"\ndescription="threaded load"\nauthor="x"\nversion="1"\nscript="plugin.gd"\n' > "$WORK/addons/repro/plugin.cfg"
printf 'config_version=5\n[application]\nconfig/name="threaded_scene_import"\n' > "$WORK/project.godot"
timeout 120 "$GODOT" --headless --import --path "$WORK" > "$WORK/import.log" 2>&1
[[ -f "$WORK/models/zz_target.glb.import" ]] || { echo "FAIL: the import wrote no .import file"; tail "$WORK/import.log"; exit 1; }
printf 'config_version=5\n[application]\nconfig/name="threaded_scene_import"\n[editor_plugins]\nenabled=PackedStringArray("res://addons/repro/plugin.cfg")\n' > "$WORK/project.godot"
rm -rf "$WORK/.godot"

timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" -e --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
	> "$WORK/log" 2>&1
rc=$?
errors="$(grep -c 'only allowed from the main thread\|Thread::is_main_thread()\|can only be done on the main thread' "$WORK/log")"
if grep -q '^\[repro\] RESULT loaded' "$WORK/log" && [[ "$errors" == 0 ]]; then
	echo "PASS (loaded, exit $rc, no main thread errors)"
	exit 0
fi
echo "FAIL (exit $rc, $errors main thread errors)"
grep -m5 'ERROR\|repro' "$WORK/log"
exit 1
