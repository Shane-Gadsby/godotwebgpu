#!/usr/bin/env bash
# Saving a script in the editor while an exported game is connected to its debugger (board task 482): the game has only
# tokens, so it must say once that it cannot reload, print no error, and go on. A project run from source still reloads.
# Headless, ~10 s. EDITOR_BIN overrides the editor, which also runs the exported pack.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
cp -r "$(dirname "$0")/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$WORK/run"
timeout 120 "$EDITOR" --headless --path "$WORK/project" --export-pack Linux "$WORK/game.pck" > "$WORK/export.log" 2>&1 || { tail -20 "$WORK/export.log"; exit 1; }
session() { # name port args...
	local name="$1" port="$2"
	shift 2
	DEBUG_PORT="$port" timeout 30 "$EDITOR" --headless --path "$WORK/project" -s debugger.gd > "$WORK/$name.debugger.log" 2>&1 &
	local debugger=$!
	for _ in $(seq 100); do grep -q listening "$WORK/$name.debugger.log" && break; sleep 0.05; done
	(cd "$WORK/run" && timeout 30 "$EDITOR" --headless "$@" --remote-debug "tcp://127.0.0.1:$port" > "$WORK/$name.log" 2>&1) || true
	wait "$debugger" || true
}
PORT=$((20000 + RANDOM % 20000))
session exported "$PORT" --main-pack "$WORK/game.pck" &
session source "$((PORT + 1))" --path "$WORK/project" --verbose &
wait
status=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; status=1; fi; }
check "the messages were sent" 'grep -q sent "$WORK/exported.debugger.log" && grep -q sent "$WORK/source.debugger.log"'
check "an exported game prints no error" '! grep -qE "ERROR|File not found" "$WORK/exported.log"'
check "it says once that its scripts are not reloaded" '[[ "$(grep -c "are not reloaded" "$WORK/exported.log")" == 1 ]]'
check "it goes on as before" 'grep -q "done, started=1" "$WORK/exported.log"'
check "a project run from source reloads its scripts" 'grep -q "GDScript: Reloading: res://main.gd" "$WORK/source.log"'
[[ "$status" == 0 ]] || grep -hE "ERROR|reload|GAME" "$WORK/exported.log" | head -20
exit "$status"
