#!/usr/bin/env bash
# The importer's virtual geometry by triangle count (rendering/virtual_geometry/import_above_triangles), through real
# headless imports. No display and no GPU.
#
#   ./import_default.sh [editor binary]
#   BEFORE=<editor without the feature> ./import_default.sh   also compares the imports with the setting at 0 byte for byte
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
fail=0
check() { if [[ "$2" == "$3" ]]; then echo "PASS $1"; else echo "FAIL $1 (got '$2', expected '$3')"; fail=1; fi; }

project() { # directory, threshold
	mkdir -p "$1"
	printf 'config_version=5\n\n[application]\nconfig/name="vgdefault"\n\n[rendering]\nvirtual_geometry/import_above_triangles=%s\n' "$2" >"$1/project.godot"
	cp "$WORK/gen/"*.glb "$HERE/import_default_check.gd" "$1/"
}
import_file() { # directory, name, extra [params] lines: an .import file as an earlier editor left it
	printf '[remap]\n\nimporter="scene"\nimporter_version=1\ntype="PackedScene"\nuid="uid://b8vgdefault%s"\n\n[deps]\n\nsource_file="res://%s.glb"\n\n[params]\n\n%b' "$2" "$2" "$3" >"$1/$2.glb.import"
}
per_mesh() { # file, value of generate/virtual_geometry
	printf '_subresources={\n"meshes": {\n"%s_Body": {\n"generate/virtual_geometry": %s\n}\n}\n}\n' "$1" "$2"
}
import() { "$EDITOR" --headless --path "$1" --import >"$1.log" 2>&1 || true; }
has_vg() { "$EDITOR" --headless --path "$1" -s res://import_default_check.gd -- "$2" 2>&1 | sed -n 's/^VGDEFAULT vg=\([a-z]*\).*/\1/p' | head -1; }
param() { sed -n "s|^meshes/auto_virtual_geometry=||p" "$1"; }

mkdir -p "$WORK/gen"
printf 'config_version=5\n\n[application]\nconfig/name="vggen"\n' >"$WORK/gen/project.godot"
cp "$HERE/import_default_gen.gd" "$WORK/gen/"
"$EDITOR" --headless --path "$WORK/gen" -s res://import_default_gen.gd >/dev/null 2>&1 || true
[[ -s "$WORK/gen/dense.glb" && -s "$WORK/gen/glass.glb" ]] || { echo "FAIL the test meshes were not written"; exit 1; }

# New files.
project "$WORK/on" 100000
project "$WORK/off" 0
import "$WORK/on"
import "$WORK/off"
check "a new 200,000 triangle mesh gets it at 100,000" "$(has_vg "$WORK/on" dense)" true
check "and not at 0" "$(has_vg "$WORK/off" dense)" false
check "a transparent mesh is skipped" "$(has_vg "$WORK/on" glass)" false
check "a new file has the option on" "$(param "$WORK/on/dense.glb.import")" true

# A file imported before the option: no meshes/auto_virtual_geometry, and a false stored for the mesh by the importer.
project "$WORK/old" 100000
import_file "$WORK/old" dense "$(per_mesh dense false)"
import "$WORK/old"
check "a file imported before the option keeps it off" "$(has_vg "$WORK/old" dense)" false
check "and says so in its import file" "$(param "$WORK/old/dense.glb.import")" false
sed -i 's|^meshes/auto_virtual_geometry=false|meshes/auto_virtual_geometry=true|' "$WORK/old/dense.glb.import"
rm -rf "$WORK/old/.godot"
import "$WORK/old"
check "once ticked, the old stored false means Default" "$(has_vg "$WORK/old" dense)" true

# The mesh's own option.
project "$WORK/disable" 100000
import_file "$WORK/disable" dense "meshes/auto_virtual_geometry=true\n$(per_mesh dense 2)"
import "$WORK/disable"
check "a mesh set to Disable keeps it off" "$(has_vg "$WORK/disable" dense)" false
project "$WORK/enable" 0
import_file "$WORK/enable" dense "$(per_mesh dense true)"
import "$WORK/enable"
check "a mesh ticked in an older editor keeps it, with the setting at 0" "$(has_vg "$WORK/enable" dense)" true

# Renderers without virtual geometry (Mobile, Compatibility, the web) draw the surface's own arrays: they are all there.
arrays_of() { "$EDITOR" --headless --path "$1" -s res://import_default_check.gd -- dense 2>&1 | sed -n 's/^VGDEFAULT .*arrays=\([0-9-]*\)$/\1/p' | head -1; }
check "the mesh's arrays are the same with and without it" "$(arrays_of "$WORK/on")" "$(arrays_of "$WORK/off")"

# A web export takes whole meshes and no virtual geometry data, so it is about the size it was.
for side in on off; do
	printf '[preset.0]\n\nname="Web"\nplatform="Web"\nexport_filter="all_resources"\nexclude_filter="*.gd"\n\n[preset.0.options]\n\nshader_baker/enabled=false\n' >"$WORK/$side/export_presets.cfg"
	"$EDITOR" --headless --path "$WORK/$side" --export-pack Web "$WORK/$side.pck" >"$WORK/$side-export.log" 2>&1 || true
done
on_size="$(stat -c %s "$WORK/on.pck" 2>/dev/null || echo 0)"
off_size="$(stat -c %s "$WORK/off.pck" 2>/dev/null || echo 0)"
echo "web pack: $on_size bytes with it, $off_size without"
check "the web export grows by less than a tenth" "$((off_size > 0 && on_size > 0 && on_size * 10 < off_size * 11))" 1

# With the setting at 0 the imported files are the ones an editor without the feature makes.
if [[ -n "${BEFORE:-}" ]]; then
	for name in plain ticked; do
		extra=""
		[[ $name == ticked ]] && extra="$(per_mesh dense true)"
		for side in before after; do
			project "$WORK/$name-$side" 0
			import_file "$WORK/$name-$side" dense "$extra"
		done
		"$BEFORE" --headless --path "$WORK/$name-before" --import >/dev/null 2>&1 || true
		import "$WORK/$name-after"
		for side in before after; do
			cp "$HERE/import_default_dump.gd" "$WORK/$name-$side/"
			"$EDITOR" --headless --path "$WORK/$name-$side" -s res://import_default_dump.gd >/dev/null 2>&1 || true
			# Resource ids and node ids are drawn at random on every import.
			sed -E 's/ (unique_id|uid)="?[a-z0-9:\/]*"?//g; s/\bid="[^"]*"/id=X/g; s/(Sub|Ext)Resource\("[^"]*"\)/\1Resource(X)/g' "$WORK/$name-$side/dump.tscn" >"$WORK/$name-$side.txt"
		done
		same=yes
		cmp -s "$WORK/$name-before.txt" "$WORK/$name-after.txt" || same=no
		[[ $(wc -c <"$WORK/$name-before.txt") -gt 100000 ]] || same="no dump"
		pages_before="$(cat "$WORK/$name-before"/.godot/imported/*.vgpages 2>/dev/null | md5sum || true)"
		pages_after="$(cat "$WORK/$name-after"/.godot/imported/*.vgpages 2>/dev/null | md5sum || true)"
		[[ "$pages_before" == "$pages_after" ]] || same="no: page file"
		check "setting 0, $name file: the imported scene and page file are the same" "$same" yes
	done
fi
exit $fail
