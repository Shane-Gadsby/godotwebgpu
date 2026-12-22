#!/usr/bin/env bash
# Makes modules/html_ui/style/ua_snapshot.bin again from the user-agent sheets (board task 556, style/ua_snapshot.h).
#
#   modules/html_ui/tests/ua_snapshot/regenerate.sh [editor binary]    (default bin/godot.linuxbsd.editor.x86_64, built with tests=yes)
#
# Run it after a change to style/ua_stylesheet.css, style/ua_media.css, style/properties.json, the quirks sheet in
# style/style_engine.cpp (ua_sheet_source()), or to anything that changes what the CSS parser or the style engine's indexing makes of
# them. Then rebuild: the build embeds the file, and says so when it is stale (the engine then parses the sheet, as it did before the
# snapshot, and the [UaSnapshot] unit tests fail). The editor that writes it may itself carry a stale snapshot: the file is made from
# a parse, never from the embedded bytes.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
editor="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
out="$root/modules/html_ui/style/ua_snapshot.bin"
GODOT_UA_SNAPSHOT_WRITE="$out" "$editor" --headless --test --test-case="*[Write] writes style/ua_snapshot.bin*" 2>&1 | grep -E "wrote|failed|ERROR" || true
ls -l "$out"
echo "Rebuild the editor and the templates so they embed it, then run: $editor --headless --test --test-case=\"*UaSnapshot*\""
