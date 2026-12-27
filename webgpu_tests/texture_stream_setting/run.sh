#!/bin/bash
# usage: run.sh <godot editor binary>
# rendering/textures/streaming/import_3d_textures_as_streamed, headless (~20 s): a project with textures set up as the
# editor leaves ones used in 3D is imported with the setting off, on and off again. Checks what each .import points at,
# that a material saved with the old type still loads, the opt-outs, and that nothing is imported twice.
# Prints CHECK lines and exits 1 when one fails.
set -u
B="$(realpath "$1")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
p="$work/project"
mkdir -p "$p"
failed=0

settings() { # <true|false>
	cat > "$p/project.godot" <<CFG
config_version=5

[application]
config/name="Texture stream setting"

[rendering]
textures/streaming/enabled=true
textures/streaming/import_3d_textures_as_streamed=$1
CFG
}
import() { timeout 200 "$B" --headless --path "$p" --import > "$work/import.log" 2>&1 || { echo "CHECK fail import: exit $?"; tail -20 "$work/import.log"; exit 1; }; grep -E "^(ERROR|SCRIPT ERROR)" "$work/import.log" | head; }
remap() { grep -E "^type=" "$p/$1.import" | cut -d'"' -f2; }
importer() { grep -E "^importer=" "$p/$1.import" | cut -d'"' -f2; }
check() { # <name> <got> <want>
	if [ "$2" = "$3" ]; then echo "CHECK ok $1: $2"; else echo "CHECK fail $1: got '$2', want '$3'"; failed=1; fi
}

settings false
cat > "$p/make.gd" <<'GD'
extends SceneTree
func _init() -> void:
	for n in ["wall", "kept", "limited", "flat"]:
		var img := Image.create_empty(256, 256, false, Image.FORMAT_RGB8)
		img.fill(Color(0.6, 0.4, 0.3))
		img.save_png("res://%s.png" % n)
	quit()
GD
"$B" --headless --path "$p" -s res://make.gd > /dev/null 2>&1
params() { # <file> <lines...>
	{ printf '[remap]\n\nimporter="texture"\n\n[params]\n\n'; printf '%s\n' "${@:2}"; } > "$p/$1.import"
}
params wall.png compress/mode=2 mipmaps/generate=true
params kept.png compress/mode=2 mipmaps/generate=true streaming/never_stream=true
params limited.png compress/mode=2 mipmaps/generate=true process/size_limit=128
params flat.png compress/mode=0 mipmaps/generate=false
cat > "$p/wall.tres" <<'RES'
[gd_resource type="StandardMaterial3D" load_steps=2 format=3]

[ext_resource type="CompressedTexture2D" path="res://wall.png" id="1"]

[resource]
albedo_texture = ExtResource("1")
RES
cat > "$p/load.gd" <<'GD'
extends SceneTree
func _init() -> void:
	var m: StandardMaterial3D = load("res://wall.tres")
	var t := m.albedo_texture if m != null else null
	print("LOADED %s %d" % [t.get_class() if t != null else "nothing", t.get_width() if t != null else 0])
	quit()
GD
loaded() { "$B" --headless --path "$p" -s res://load.gd 2>/dev/null | grep "^LOADED" | cut -d' ' -f2-; }

import
check off_type "$(remap wall.png)" CompressedTexture2D

settings true
import
check on_type "$(remap wall.png)" StreamedTexture2D
check on_keeps_importer "$(importer wall.png)" texture
check on_keeps_params "$(grep -c '^compress/mode=2' "$p/wall.png.import")" 1
check on_material_loads "$(loaded)" "StreamedTexture2D 256"
check never_stream "$(remap kept.png)" CompressedTexture2D
check size_limit "$(remap limited.png)" CompressedTexture2D
check two_dimensional "$(remap flat.png)" CompressedTexture2D
stamp() { stat -c %Y.%y "$p"/.godot/imported/*.md5 | md5sum; }
before="$(stamp)"
sleep 1
import
check no_reimport_loop "$(stamp)" "$before"

settings false
import
check off_again_type "$(remap wall.png)" CompressedTexture2D
check off_again_loads "$(loaded)" "CompressedTexture2D 256"

[ "$failed" = 0 ] && echo PASS || echo FAIL
exit "$failed"
