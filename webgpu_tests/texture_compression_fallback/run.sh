#!/usr/bin/env bash
# VRAM-compressed textures in a preset that exports none of the project's VRAM formats (TextureFormatExportPlugin,
# webgpu_notes/TASKS.md 4.132). Imports a 2D texture, a normal map, an HDR texture, a 2D array, a cubemap and a 3D
# texture as "VRAM Compressed", exports the fixture for Linux with S3TC/BPTC (the control) and for the Web with both
# vram_texture_compression options off (a Linux preset refuses to export without a texture format), then runs both
# packs with the exported Linux template on lavapipe (software Vulkan) under Xvfb, checking every texture loads with
# its size and colours (the dummy renderer of --headless cannot read back layered or 3D textures). Without the plugin
# the "none" pack ships no texture data at all and every check fails.
# No GPU, about 30 s. Needs xvfb-run, lavapipe and this editor's Linux and Web export templates installed.
# Usage: run.sh [godot editor binary]   (default bin/godot.linuxbsd.editor.x86_64); KEEP=1 keeps the scratch folder.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
if [[ -n "${KEEP:-}" ]]; then echo "Scratch folder: $WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
P="$WORK/project"
mkdir -p "$P"
cp "$HERE/gen.gd" "$HERE/check.gd" "$P/"

cat > "$P/project.godot" <<'EOF'
config_version=5
[application]
config/name="texture_compression_fallback"
run/main_scene="res://main.tscn"
[rendering]
textures/vram_compression/import_s3tc_bptc=true
textures/vram_compression/import_etc2_astc=false
EOF
cat > "$P/main.tscn" <<'EOF'
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://check.gd" id="1"]
[node name="Main" type="Node"]
script = ExtResource("1")
EOF

import_file() { # <file> <importer> <type> <params...>
	local file="$1" importer="$2" type="$3"
	shift 3
	{
		printf '[remap]\nimporter="%s"\ntype="%s"\n[params]\ncompress/mode=2\nmipmaps/generate=true\n' "$importer" "$type"
		printf '%s\n' "$@"
	} > "$P/$file.import"
}
import_file tex2d.png texture CompressedTexture2D
import_file normal.png texture CompressedTexture2D compress/normal_map=1
import_file hdr.exr texture CompressedTexture2D compress/hdr_compression=2
import_file array.png 2d_array_texture CompressedTexture2DArray slices/horizontal=1 slices/vertical=2
import_file cube.png cubemap_texture CompressedCubemap slices/arrangement=2
import_file tex3d.png 3d_texture CompressedTexture3D slices/horizontal=1 slices/vertical=2

preset() { # <index> <name> <platform>
	printf '[preset.%s]\nname="%s"\nplatform="%s"\nrunnable=false\nexport_filter="all_resources"\nexport_path=""\n' "$1" "$2" "$3"
	printf 'include_filter=""\nexclude_filter=""\n[preset.%s.options]\n' "$1"
	if [[ "$3" == Linux ]]; then
		printf 'binary_format/architecture="x86_64"\nbinary_format/embed_pck=false\ntexture_format/s3tc_bptc=true\ntexture_format/etc2_astc=false\n'
	else
		printf 'vram_texture_compression/for_desktop=false\nvram_texture_compression/for_mobile=false\n'
		# Exported with --headless, which has no GPU device to bake shaders with.
		printf 'shader_baker/allow_unbaked=true\n'
	fi
}
{ preset 0 vram Linux; preset 1 none Web; } > "$P/export_presets.cfg"

timeout 120 "$GODOT" --headless --path "$P" -s gen.gd > "$WORK/gen.log" 2>&1
timeout 300 "$GODOT" --headless --path "$P" --import > "$WORK/import.log" 2>&1
for f in tex2d.png normal.png hdr.exr array.png cube.png tex3d.png; do
	grep -q 'path.s3tc\|path.bptc' "$P/$f.import" 2> /dev/null || {
		echo "FAIL $f was not imported VRAM-compressed (see $WORK/import.log)"
		tail -20 "$WORK/import.log"
		exit 1
	}
done

export_preset() { # <name> <output file>
	mkdir -p "$(dirname "$2")"
	timeout 300 "$GODOT" --headless --path "$P" --export-release "$1" "$2" > "$WORK/export_$1.log" 2>&1
}
export_preset vram "$WORK/vram/game.x86_64"
export_preset none "$WORK/none/index.html"
GAME="$WORK/vram/game.x86_64"
[[ -x "$GAME" ]] || { echo "FAIL the Linux export failed"; tail -20 "$WORK/export_vram.log"; exit 1; }

fail=0
for name in vram none; do
	# The release template takes no --main-pack, but loads <binary>.pck from beside itself.
	[[ $name == none && -f "$WORK/none/index.pck" ]] && cp "$WORK/none/index.pck" "$WORK/none/game.pck" && cp "$GAME" "$WORK/none/"
	if [[ ! -f "$WORK/$name/game.pck" ]]; then
		echo "FAIL $name: export failed"
		tail -20 "$WORK/export_$name.log"
		fail=1
		continue
	fi
	VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json timeout 120 xvfb-run -a -s "-screen 0 640x480x24" \
		"$WORK/$name/game.x86_64" --rendering-driver vulkan --audio-driver Dummy --resolution 64x64 > "$WORK/run_$name.log" 2>&1
	rc=$?
	sed -n "s/^RESULT /  [$name] /p" "$WORK/run_$name.log"
	if [[ $rc == 0 ]] && grep -q '^RESULT DONE PASS' "$WORK/run_$name.log"; then
		echo "PASS $name export: every texture loads with its colours"
	else
		echo "FAIL $name export (exit $rc, log $WORK/run_$name.log)"
		grep -i 'error' "$WORK/run_$name.log" | head -5
		fail=1
	fi
done
exit $fail
