#!/usr/bin/env bash
# The cost of Light2D.gi_contribute and of the LightOccluder2Ds in 2D GI (board task 592), as the body of a build queue job. Inputs in the
# job folder: project/ (bench/), editor_before and editor_after. BQ_VARIANT is <before|after>_<gi>_<lights>_<contribute>_<occluders>,
# for example after_half_12_1_0 (bench/main.gd says what each means).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${BQ_OUT:-$(mktemp -d)}"
mkdir -p "$OUT/config" "$OUT/data" "$OUT/cache"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
rm -rf "$OUT/project" && cp -r "$HERE/project" "$OUT/project"
IFS=_ read -r which gi lights contribute occluders <<<"${BQ_VARIANT:-after_half_0_0_0}"
editor="$HERE/editor_$which"
"$editor" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
timeout 300 "$editor" --path "$OUT/project" --rendering-driver vulkan --resolution 1280x720 --audio-driver Dummy -- --gi "$gi" --lights "$lights" --contribute "$contribute" --occluders "$occluders" 2>&1 | grep "^BENCH"
rm -rf "$OUT/config" "$OUT/data" "$OUT/cache" "$OUT/project"
