#!/usr/bin/env bash
# Cost of tiled lights (phase 11, board task 546, webgpu_site/LIGHTING_2D_DESIGN.md §6.6) through the build queue: one bench job per
# row, "off" (rendering/2d/lighting/tiled_lights false, the baseline) against "on", the same editor, Forward+ on Vulkan, 1920x1080
# under Xvfb, no audio. The queue runs the pairs interleaved in random order and stops when the 95% interval is clear of zero or
# inside the threshold; report its lines unchanged (`bq wait <id>` shows them). Primary metric: gpu_med; cpu_med and frame_ms too.
#   EDITOR=<editor> MACHINE=media|chi|any ./run_tiled_media.sh        (prints the job ids; then `bq wait <id>` for each, in the background)
#   ROWS="..." replaces the rows. A row is the bench's arguments (main.gd): lights shadow occluders normal texture_scale selection oi.
# Rows (510 sprites; a texture_scale of 6 makes every light reach every sprite, so with more than 15 lights every item is over the limit):
#   15 lights: the setting's own cost when nothing is dropped (on does the same lights through the tile lists)
#   15 lights with 15 shadows over 60 occluders: the shadow cost dominates
#   40, 64 lights: "on" draws all of them, "off" draws 15 per item (different work by design: this is what the extra lights cost)
#   40 lights at scale 2: lights that reach part of the scene
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:?set EDITOR to the editor binary}"
MACHINE="${MACHINE:-media}"
BQ="${BQ:-/mnt/109313D2109313D2/applications/build-queue/bq}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
mkdir -p "$W/ed"; cp "$EDITOR" "$W/ed/godot"
for v in off on; do
	mkdir -p "$W/$v"; cp -r "$HERE"/main.gd "$HERE"/main.tscn "$HERE"/project.godot "$W/$v/"
done
printf '2d/lighting/tiled_lights=false\n' >> "$W/off/project.godot"
printf '2d/lighting/tiled_lights=true\n' >> "$W/on/project.godot"
# main.gd reads the setting from the project; the import pass makes the .godot folders so a run does not import.
XDG="$W/xdg"; mkdir -p "$XDG"
for v in off on; do XDG_CONFIG_HOME="$XDG/c" XDG_DATA_HOME="$XDG/d" XDG_CACHE_HOME="$XDG/k" "$W/ed/godot" --headless --path "$W/$v" --import > /dev/null 2>&1; done
ROWS_DEFAULT=("15 0 0 0 6 0 0" "15 1 60 0 6 0 0" "40 0 0 0 6 0 0" "64 0 0 0 6 0 0" "40 0 0 0 2 0 0")
if [[ -n "${ROWS:-}" ]]; then IFS=';' read -r -a ROW_LIST <<< "$ROWS"; else ROW_LIST=("${ROWS_DEFAULT[@]}"); fi
for row in "${ROW_LIST[@]}"; do
	cat > "$W/job.json" <<JSON
{
  "title": "Tiled lights, off against on: $row",
  "project": "godotwebgpu",
  "task": "546",
  "machine": "$MACHINE",
  "inputs": [
    { "from": "$W/ed", "to": "ed" },
    { "from": "$W/off", "to": "off" },
    { "from": "$W/on", "to": "on" }
  ],
  "variants": { "off": { "cwd": "off" }, "on": { "cwd": "on" } },
  "cmd": "../ed/godot --path . --rendering-driver vulkan --rendering-method forward_plus --audio-driver Dummy -- $row",
  "display": "1920x1080",
  "metrics": {
    "gpu_ms": { "regex": "gpu_med=([0-9.]+)", "unit": " ms" },
    "cpu_ms": { "regex": "cpu_med=([0-9.]+)", "unit": " ms" },
    "frame_ms": { "regex": "frame_ms=([0-9.]+)", "unit": " ms" }
  },
  "primary": "gpu_ms",
  "threshold": 2,
  "maxMinutes": 15
}
JSON
	"$BQ" submit "$W/job.json"
done
