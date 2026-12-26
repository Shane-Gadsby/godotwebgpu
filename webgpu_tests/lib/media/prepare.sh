#!/usr/bin/env bash
# prepare.sh <dir> [<scene_smoketest/node_modules>]: makes <dir>/harness, a media job's copy of the timing harness. Take it
# into the job as {"from": "<dir>/harness", "to": "harness"} and run a variant as `bash harness/display.sh <command...>`.
# gl_perf/ comes along, so `node harness/gl_perf/frame.mjs` works in the job.
set -eu
[ $# -ge 1 ] || { echo "usage: prepare.sh <dir> [<node_modules with playwright>]" >&2; exit 2; }
tests="$(cd "$(dirname "$0")/../.." && pwd)"
modules="${2:-$tests/scene_smoketest/node_modules}"
[ -d "$modules/playwright" ] || { echo "prepare.sh: no playwright in $modules (npm install in webgpu_tests/scene_smoketest, or name a node_modules)" >&2; exit 2; }
h="$1/harness"
rm -rf "$h"
mkdir -p "$h/lib/media" "$h/scene_smoketest"
cp "$tests/lib/media/display.sh" "$h/"
cp "$tests/lib/media/probe.mjs" "$h/lib/media/"
cp "$tests/lib/launch.mjs" "$h/lib/"
cp "$tests/scene_smoketest/firefox_prefs.mjs" "$h/scene_smoketest/"
cp -r "$modules" "$h/scene_smoketest/node_modules"
cp -r "$tests/gl_perf" "$h/gl_perf"
rm -rf "$h/gl_perf/node_modules"
echo "$h"
