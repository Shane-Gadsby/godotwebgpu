#!/usr/bin/env bash
# Ray cost for spatial audio (board task 98, TASKS §2.70): project/main.gd on Box3D, Jolt and GodotPhysics3D, natively
# (headless editor binary) and in Chrome (nothreads and threads release web exports, real GPU adapter, under xvfb-run
# on Linux).
# Prints a table of microseconds a ray; results/<date>/{native,web}.jsonl keep the raw lines.
# Usage: run.sh [--native-only]   EDITOR_BIN overrides the editor; the web templates come from bin/.
# Needs `npm install` once in this folder (Playwright). Measures, never fails on a number: hits must match per set.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="$HERE/results/$(date +%F)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"
: > "$OUT/native.jsonl"
ENGINES=("Box3D Physics" "Jolt Physics" "GodotPhysics3D")

for engine in "${ENGINES[@]}"; do
	dir="$WORK/${engine// /_}"
	cp -r "$HERE/project" "$dir"
	sed -i "s|^3d/physics_engine=.*|3d/physics_engine=\"$engine\"|" "$dir/project.godot"
	# The copy lives outside the tree: point the preset's relative template paths at bin/.
	sed -i "s|\"\\(\\.\\./\\)*bin/|\"$ROOT/bin/|" "$dir/export_presets.cfg"
	echo "native: $engine"
	timeout 600 "$EDITOR" --headless --path "$dir" 2>&1 | sed -n 's/^AUDIO_RAYS {/{/p' >> "$OUT/native.jsonl"
	if [[ "${1:-}" != "--native-only" ]]; then
		"$EDITOR" --headless --path "$dir" --import >/dev/null 2>&1 || true
		for preset in Web Web-Threads; do
			ex="$WORK/exports/${engine// /_}-$preset"
			mkdir -p "$ex"
			"$EDITOR" --headless --path "$dir" --export-release "$preset" "$ex/index.html" >/dev/null 2>&1 || true
			[[ -f "$ex/index.html" ]] || { echo "web export $preset failed for $engine" >&2; exit 1; }
		done
	fi
done

if [[ "${1:-}" != "--native-only" ]]; then
	runner=(node "$HERE/run_web.mjs" "$WORK/exports" "$OUT/web.jsonl")
	if [[ "$(uname)" == Linux && -z "${DISPLAY_OK:-}" ]] && command -v xvfb-run >/dev/null; then
		xvfb-run -a -s "-screen 0 1280x720x24" "${runner[@]}"
	else
		"${runner[@]}"
	fi
fi
python3 "$HERE/table.py" "$OUT"
