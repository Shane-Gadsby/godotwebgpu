#!/usr/bin/env bash
# Chrome DevTools on the UI main screen (modules/html_ui/editor/cdp, TASKS board task 406 stage 1): a raw CDP client in Node drives the
# editor's listener while a windowed editor runs under Xvfb. Every implemented method, unknown methods, bad JSON, oversized and
# hostile input (frames, upgrade keys, Host, Origin), selection both ways and an edit of the source reaching the client.
# Prints "[CDP-TEST] PASS|FAIL <name>" per check and exits with the number that failed. Runs on a scratch copy of project/.
#
#   run.sh [editor binary]     EDITOR_BIN overrides the editor; CDP_TEST_PORT picks the port; KEEP=1 keeps the scratch copy.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
command -v node >/dev/null || { echo "SKIP -- node not installed"; exit 2; }
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/cdp" "$WORK/home"
# The user's editor settings are never touched: the editor's config, data and cache live in the scratch folder.
export XDG_CONFIG_HOME="$WORK/home/config" XDG_DATA_HOME="$WORK/home/data" XDG_CACHE_HOME="$WORK/home/cache"
export CDP_TEST_DIR="$WORK/cdp" CDP_TEST_PORT="${CDP_TEST_PORT:-$((20000 + RANDOM % 20000))}"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
export HERE WORK EDITOR
timeout "${TIMEOUT:-600}" xvfb-run -a -s "-screen 0 1600x1000x24" bash "$HERE/inner.sh"
CODE=$?
grep -E "SCRIPT ERROR|Parse Error|ERROR:.*(cdp|devtools)" "$WORK/editor.log" | head -5
[[ -n "${KEEP:-}" ]] && echo "kept: $WORK"
exit $CODE
