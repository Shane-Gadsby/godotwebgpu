#!/usr/bin/env bash
# Runs the kit's tests headless: tests/t.sh [only substring,...]  (--pictures etc. go through run.sh)
cd "$(dirname "$0")/.."
G="${EDITOR_BIN:-$(cd ../../../.. && pwd)/bin/godot.linuxbsd.editor.x86_64}"
ONLY="${1:+--only=$1}"
timeout 100 "$G" --headless --path . -s res://tests/run_tests.gd -- $ONLY > /tmp/kit_tests.$$ 2>&1
grep -v "^   at:\|leaked\|^Godot\|^$" /tmp/kit_tests.$$ | grep -v "^PASS" | head -${LINES_MAX:-60}
rm -f /tmp/kit_tests.$$
