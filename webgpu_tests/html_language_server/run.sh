#!/usr/bin/env bash
# The HTML/CSS language server (board task 286, `godot --headless --html-language-server`) driven over standard input and output by a
# scripted LSP client: every method, bad input, the lifecycle, a burst of changes, and the timing of 3,000-line files. Needs only the
# editor binary (no window, no GPU, no browser); about 30 s. Usage: run.sh [godot editor binary] [run_tests.py options]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
shift || true
exec python3 "$HERE/run_tests.py" "$GODOT" "$@"
