#!/usr/bin/env bash
# The strand pass's groom buffers (task 1199): strand_cache.gd with made-up grooms, in a window under Xvfb with the
# real card (Forward+; no MetaHuman export is needed), then the log for errors and for anything leaked at shutdown.
#
#   ./strand_cache.sh [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../lib/silent.sh"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/strand_cache.gd" "$WORK/"
cat > "$WORK/project.godot" <<'END'
config_version=5

[application]
config/name="strand-cache"
run/main_scene="res://main.tscn"

[display]
window/size/viewport_width=640
window/size/viewport_height=360

[rendering]
hair/strand_pass=true
END
cat > "$WORK/main.tscn" <<'END'
[gd_scene format=3]

[ext_resource type="Script" path="res://strand_cache.gd" id="1"]

[node name="Main" type="Node3D"]
script = ExtResource("1")
END
status=0
XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache" timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" \
	"$EDITOR" --verbose --path "$WORK" --rendering-driver vulkan >"$WORK/log.txt" 2>&1 || status=$?
grep -E "^STRANDCACHE" "$WORK/log.txt" || true
if ! grep -q "^STRANDCACHE done, 0 failed" "$WORK/log.txt"; then
	echo "FAIL: strand_cache.gd did not finish cleanly (exit $status)"
	status=1
fi
# Errors from the card, and RIDs or objects nobody freed.
if grep -E -A3 "^ERROR|SCRIPT ERROR|RID allocations|were leaked|resources still in use|Leaked instance|instances leaked" "$WORK/log.txt" | head -40 | grep .; then
	echo "FAIL: errors or leaks in the log"
	status=1
fi
[[ $status == 0 ]] && echo "PASS"
exit $status
