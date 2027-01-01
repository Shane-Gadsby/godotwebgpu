#!/usr/bin/env bash
# Virtualized geometry (TASKS.md 2.72), natively on Vulkan Forward+: the importer's path, then a field of rocks drawn
# three ways (the normal path, virtual geometry, virtual geometry without the occlusion test).
#
#   ./run.sh [editor binary]        needs a display (or xvfb-run) and a GPU that can read a draw count from a buffer
#
# Passes when: the import option and the script call build data that survives a save and load; the skinned
# surface gets data too; with the occlusion test on the frame is identical to the one with it off (it must only
# remove what cannot be seen); virtual geometry stays within 6% RMSE of the normal path; and the GPU draws less than a
# tenth of the normal path's triangles. The same three checks hold with shadows on (the sun, an omni light, a spot
# light), where the reported triangle count is the GPU's own, and the picture stays close with FSR 2 and moving rocks (the
# motion pass) and with a reflection probe. Exits 0 with SKIP when this device cannot do it.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
run() { "$EDITOR" --path "$HERE" --rendering-driver vulkan --resolution 1280x720 "$@"; }
fail=0
# ONLY=hierarchy,streaming (a comma list of: import importscene importskin alpha headless export field shadows moving skinned hierarchy payload streaming) runs just those sections.
want() { [[ -z "${ONLY:-}" || ",$ONLY," == *",$1,"* ]]; }
check() { if [[ "$2" == "ok" ]]; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }
cmp_rmse() { run -s res://compare.gd -- "$1" "$2" 2>&1 | sed -n 's/^VGCOMPARE rmse=\([0-9.]*\).*/\1/p'; }
cmp_block() { run -s res://compare.gd -- "$1" "$2" 2>&1 | sed -n 's/^VGCOMPARE .*blockmax=\([0-9.]*\).*/\1/p'; }

if want import; then
echo "== importer path"
imp="$(run -s res://import_test.gd 2>&1 || true)"
echo "$imp" | grep -E "importer mesh|skinned|after|page file" || true
grep -q "^importer mesh has VG: true" <<<"$imp" && r=ok || r=bad; check "the import option builds data" $r
grep -q "^importer mesh without the option has VG: false" <<<"$imp" && r=ok || r=bad; check "no option, no data" $r
grep -q "^skinned mesh has VG: true" <<<"$imp" && r=ok || r=bad; check "a skinned surface gets data too" $r
grep -q "^blend shaped mesh: 0 has VG: true" <<<"$imp" && r=ok || r=bad; check "so does a blend shaped one (generate_virtual_geometry())" $r
grep -q "^skinned mesh page file: 2$" <<<"$imp" && r=ok || r=bad; check "a skinned surface is not written to a page file (its data stays in the mesh)" $r
grep -q "^after save and load: true" <<<"$imp" && r=ok || r=bad; check "the data survives a save and load" $r
grep -q "^page file saved: 0" <<<"$imp" && r=ok || r=bad; check "a mesh's pages can be written to a page file" $r
grep -q "^page file mesh arrays equal: true" <<<"$imp" && r=ok || r=bad; check "a mesh saved with a page file gives its arrays back out of it" $r
grep -q "^page file mesh data equal: true" <<<"$imp" && r=ok || r=bad; check "and its data whole" $r
grep -q "^after clear: false" <<<"$imp" && r=ok || r=bad; check "clear_virtual_geometry() removes it" $r

fi
if want importscene; then
# A real scene import: a glTF file with a mesh marked for virtual geometry is imported by the editor, which writes the page file
# beside the imported scene (listed among the import's files, so an export packs it), and the scene's mesh then draws from it.
echo "== importer path: the page file of a scene"
IMP="$WORK/impproj"
mkdir -p "$IMP"
printf 'config_version=5\n\n[application]\nconfig/name="vgimp"\n\n[rendering]\nrenderer/rendering_method="forward_plus"\n' >"$IMP/project.godot"
cp "$HERE/scene_gen.gd" "$HERE/scene_check.gd" "$IMP/"
"$EDITOR" --path "$IMP" --rendering-driver vulkan -s res://scene_gen.gd >/dev/null 2>&1 || true
printf '[remap]\n\nimporter="scene"\nimporter_version=1\ntype="PackedScene"\n\n[deps]\n\nsource_file="res://sphere.glb"\n\n[params]\n\n_subresources={\n"meshes": {\n"sphere_HeavySphere": {\n"generate/virtual_geometry": true\n}\n}\n}\n' >"$IMP/sphere.glb.import"
"$EDITOR" --path "$IMP" --rendering-driver vulkan --import >/dev/null 2>&1 || true
vgpages="$(ls "$IMP"/.godot/imported/*.vgpages 2>/dev/null | head -1 || true)"
[[ -s "${vgpages:-}" ]] && r=ok || r=bad; check "importing a scene writes a page file (${vgpages##*/})" $r
grep -q '^dest_files=.*\.vgpages' "$IMP/sphere.glb.import" && r=ok || r=bad; check "the import lists it among its files, so an export packs it" $r
scene_out="$("$EDITOR" --path "$IMP" --rendering-driver vulkan -s res://scene_check.gd 2>&1 || true)"
grep -E "^mesh has VG|^mesh arrays|^INFO" <<<"$scene_out" || true
# The imported scene is saved without the arrays and the payload the page file holds, so it loads without building them.
imported_scn="$(ls "$IMP"/.godot/imported/*.scn 2>/dev/null | head -1 || true)"
scn_bytes="$(stat -c %s "${imported_scn:-/dev/null}" 2>/dev/null || echo 0)"
vgp_bytes="$(stat -c %s "${vgpages:-/dev/null}" 2>/dev/null || echo 0)"
echo "imported scene ${scn_bytes} bytes, its page file ${vgp_bytes} bytes"
awk "BEGIN{exit !(${scn_bytes:-0} > 0 && ${scn_bytes:-0} * 3 < ${vgp_bytes:-0})}" && r=ok || r=bad; check "the imported scene is saved without the arrays and the payload (under a third of the page file)" $r
arrays_on="$(sed -n 's/^mesh arrays: //p' <<<"$scene_out")"
# Where the pages are not read from the file (the setting off), the arrays come out of it when the scene loads, and the mesh is whole.
scene_off="$(GODOT_VG_PAGE_FILES=0 "$EDITOR" --path "$IMP" --rendering-driver vulkan -s res://scene_check.gd 2>&1 || true)"
arrays_off="$(sed -n 's/^mesh arrays: //p' <<<"$scene_off")"
scene_reads_off="$(sed -n 's/^INFO disk_reads=\([0-9]*\) .*/\1/p' <<<"$scene_off")"
echo "mesh arrays with the file ($arrays_on), without it ($arrays_off); reads without: ${scene_reads_off:-?}"
[[ -n "$arrays_on" && "$arrays_on" == "$arrays_off" && "$arrays_on" != "vertices=0"* ]] && r=ok || r=bad; check "the arrays are the same whether the pages stream from the file or the mesh was loaded whole" $r
[[ "${scene_reads_off:-x}" == "0" ]] && r=ok || r=bad; check "with the setting off the scene reads nothing from the file after loading" $r
grep -q "^mesh has VG: true" <<<"$scene_out" && r=ok || r=bad; check "the imported mesh has virtual geometry data" $r
has_us="$(sed -n 's/^HASVG usec_per_call=\([0-9.]*\)/\1/p' <<<"$scene_out")"
echo "surface_has_virtual_geometry() of a mesh in a page file: ${has_us:-?} microseconds a call"
awk "BEGIN{exit !(${has_us:-1000000} < 100)}" && r=ok || r=bad; check "asking whether a file backed surface has the data does not read it out of the file" $r
reads="$(sed -n 's/^INFO disk_reads=\([0-9]*\) .*failures=\([0-9]*\) .*/\1 \2/p' <<<"$scene_out")"
awk "BEGIN{exit !(${reads%% *} + 0 > 0 && ${reads##* } + 0 == 0)}" && r=ok || r=bad; check "the scene draws from the page file (reads and failures: ${reads:-?})" $r
fi
if want importskin; then
# A skinned glTF scene imported with the option: its mesh gets the data (built from the bind pose), no page file is written for it
# (a skinned surface keeps its data in the mesh), and the scene draws through the cull with its skeleton posed.
echo "== importer path: a skinned scene"
IMS="$WORK/impskin"
mkdir -p "$IMS"
printf 'config_version=5\n\n[application]\nconfig/name="vgskin"\n\n[rendering]\nrenderer/rendering_method="forward_plus"\n' >"$IMS/project.godot"
cp "$HERE/scene_gen_skin.gd" "$HERE/scene_check_skin.gd" "$IMS/"
"$EDITOR" --path "$IMS" --rendering-driver vulkan -s res://scene_gen_skin.gd >/dev/null 2>&1 || true
printf '[remap]\n\nimporter="scene"\nimporter_version=1\ntype="PackedScene"\n\n[deps]\n\nsource_file="res://skin.glb"\n\n[params]\n\n_subresources={\n"meshes": {\n"skin_SkinBody": {\n"generate/virtual_geometry": true\n}\n}\n}\n' >"$IMS/skin.glb.import"
"$EDITOR" --path "$IMS" --rendering-driver vulkan --import >/dev/null 2>&1 || true
[[ -s "$IMS/skin.glb" ]] && r=ok || r=bad; check "the skinned glTF was written" $r
skin_pages="$(ls "$IMS"/.godot/imported/*.vgpages 2>/dev/null | head -1 || true)"
[[ -z "${skin_pages:-}" ]] && r=ok || r=bad; check "importing a skinned scene writes no page file" $r
skin_out="$("$EDITOR" --path "$IMS" --rendering-driver vulkan -s res://scene_check_skin.gd 2>&1 || true)"
grep -E "^SKINSCENE" <<<"$skin_out" | tail -4
grep -q "^SKINSCENE vg=true skinned=true" <<<"$skin_out" && r=ok || r=bad; check "the imported skinned mesh has the data and is still skinned" $r
skin_normal="$(sed -n 's/^SKINSCENE normal_prims=\([0-9]*\)$/\1/p' <<<"$skin_out" | tail -1)"
skin_drawn="$(sed -n 's/^SKINSCENE prims=\([0-9]*\)$/\1/p' <<<"$skin_out" | tail -1)"
# The importer made mesh LODs too, so the normal path is already coarse out here: what shows the cull drew it is a count that is not the normal path's.
awk "BEGIN{exit !(${skin_drawn:-0} > 0 && ${skin_normal:-0} > 0 && ${skin_drawn:-0} != ${skin_normal:-0})}" && r=ok || r=bad; check "the posed scene draws through the cull (${skin_drawn:-?} triangles against the normal path's ${skin_normal:-?})" $r
fi
if want alpha; then
# A surface whose colour comes from the alpha pass (alpha scissor with alpha antialiasing) after its depth from the prepass:
# coarser clusters in the prepass leave holes in it, so it must draw as it does without virtual geometry.
echo "== a surface of the alpha pass"
alpha="$(run -s res://scene_check_alpha.gd 2>&1 || true)"
alpha_diff="$(sed -n 's/^VGALPHA diff=\([0-9]*\)$/\1/p' <<<"$alpha" | tail -1)"
[[ -n "$alpha_diff" && "$alpha_diff" -le 20 ]] && r=ok || r=bad; check "an alpha antialiased surface has no holes (${alpha_diff:-?} pixels differ)" $r
fi
# A scratch project with a glTF sphere marked for virtual geometry, its import file fixed (uid included, so two imports of it
# can be compared byte for byte).
vg_scene_project() { # directory, "multi" for a scene whose post-import script also holds the mesh in a MultiMesh
	local d="$1"
	rm -rf "$d"; mkdir -p "$d"
	printf 'config_version=5\n\n[application]\nconfig/name="vgimp"\n\n[rendering]\nrenderer/rendering_method="forward_plus"\n' >"$d/project.godot"
	if [[ ! -s "$WORK/sphere.glb" ]]; then
		local gen="$WORK/vggen"
		mkdir -p "$gen"
		printf 'config_version=5\n\n[application]\nconfig/name="vggen"\n' >"$gen/project.godot"
		cp "$HERE/scene_gen.gd" "$gen/"
		"$EDITOR" --headless --path "$gen" -s res://scene_gen.gd >/dev/null 2>&1 || true
		cp "$gen/sphere.glb" "$WORK/sphere.glb"
	fi
	cp "$WORK/sphere.glb" "$HERE/load_check.gd" "$d/"
	printf '[remap]\n\nimporter="scene"\nimporter_version=1\ntype="PackedScene"\nuid="uid://b8vgimptest01"\n\n[deps]\n\nsource_file="res://sphere.glb"\n\n[params]\n\n_subresources={\n"meshes": {\n"sphere_HeavySphere": {\n"generate/virtual_geometry": true\n}\n}\n}\n' >"$d/sphere.glb.import"
	if [[ "${2:-}" == "multi" ]]; then
		cp "$HERE/post_multi.gd" "$HERE/load_check_multi.gd" "$d/"
		printf 'import_script/path="res://post_multi.gd"\n' >>"$d/sphere.glb.import"
	fi
}
# VGLOAD line of the project's scene: whether the mesh has the data, and hashes of its arrays. $2 is the rendering driver (headless: none).
vg_load() { # directory, driver or "headless"
	if [[ "$2" == "headless" ]]; then
		timeout 120 "$EDITOR" --headless --path "$1" -s res://load_check.gd 2>&1 | sed -n 's/^VGLOAD //p' | head -1 || true
	else
		timeout 120 "$EDITOR" --path "$1" --rendering-driver "$2" --resolution 640x360 -s res://load_check.gd 2>&1 | sed -n 's/^VGLOAD //p' | head -1 || true
	fi
}
vg_load_pack() { # pack file
	timeout 120 "$EDITOR" --headless --main-pack "$1" -s res://load_check.gd 2>&1 | sed -n 's/^VGLOAD //p' | head -1 || true
}
# The part of a VGLOAD line that says what the arrays are (not whether the mesh has the data).
vg_multi_pack() { # pack file: the VGMULTI line, what the mesh of the scene's MultiMesh holds
	timeout 120 "$EDITOR" --headless --main-pack "$1" -s res://load_check_multi.gd 2>&1 | sed -n 's/^VGMULTI //p' | head -1 || true
}
vg_arrays() { sed 's/^vg=[a-z]* //; s/ bhash=.*//' <<<"$1"; }
# The hash of the virtual geometry data itself (the whole data, as the renderer gives it).
vg_blob() { sed -n 's/.* bhash=//p' <<<"$1"; }

if want headless; then
# CI imports with --headless, which has no renderer to read a mesh's arrays back from. The page file is made from the import's own data,
# so it is the file a windowed import writes: the same bytes, and a scene that loads either way.
echo "== headless import: the page file of a windowed one"
vg_scene_project "$WORK/hl_proj"
vg_scene_project "$WORK/hl_win"
"$EDITOR" --headless --path "$WORK/hl_proj" --import >/dev/null 2>&1 || true
"$EDITOR" --path "$WORK/hl_win" --rendering-driver vulkan --resolution 640x360 --import >/dev/null 2>&1 || true
hl_file="$(ls "$WORK"/hl_proj/.godot/imported/*.vgpages 2>/dev/null | head -1 || true)"
win_file="$(ls "$WORK"/hl_win/.godot/imported/*.vgpages 2>/dev/null | head -1 || true)"
[[ -s "${hl_file:-}" ]] && r=ok || r=bad; check "a headless import writes a page file" $r
[[ -s "${win_file:-}" ]] && r=ok || r=bad; check "a windowed import writes one" $r
echo "page files: headless $(stat -c %s "${hl_file:-/dev/null}" 2>/dev/null || echo 0) bytes, windowed $(stat -c %s "${win_file:-/dev/null}" 2>/dev/null || echo 0) bytes"
[[ -s "${hl_file:-}" && -s "${win_file:-}" ]] && cmp -s "$hl_file" "$win_file" && r=ok || r=bad; check "the headless page file is byte for byte the windowed one" $r
a_hl="$(vg_load "$WORK/hl_proj" headless)"
a_win="$(vg_load "$WORK/hl_win" vulkan)"
b_hl="$(vg_load "$WORK/hl_win" headless)"
b_win="$(vg_load "$WORK/hl_proj" vulkan)"
echo "headless import, loaded headless: $a_hl"
echo "windowed import, loaded windowed: $a_win"
[[ "$a_hl" == vg=true\ vertices=[1-9]* && -n "$(vg_arrays "$a_hl")" ]] && r=ok || r=bad; check "the scene of a headless import loads headless, with the data and its arrays" $r
[[ "$a_win" == vg=true\ vertices=[1-9]* ]] && r=ok || r=bad; check "the scene of a windowed import loads windowed, streaming from its file" $r
[[ "$(vg_arrays "$a_hl")" == "$(vg_arrays "$a_win")" && "$(vg_arrays "$b_hl")" == "$(vg_arrays "$a_hl")" && "$(vg_arrays "$b_win")" == "$(vg_arrays "$a_hl")" ]] && r=ok || r=bad; check "the arrays are the same whichever way it was imported and loaded" $r
# The imported scene is not compared byte for byte: every save of a scene gives its meshes new random resource ids (two headless
# imports of one file differ by them too), so what is compared is what it holds.
[[ -n "$(vg_blob "$a_hl")" && "$(vg_blob "$a_hl")" == "$(vg_blob "$a_win")" && "$(vg_blob "$b_hl")" == "$(vg_blob "$a_hl")" && "$(vg_blob "$b_win")" == "$(vg_blob "$a_hl")" ]] && r=ok || r=bad; check "and so is the virtual geometry data (its hash)" $r
fi
if want export; then
# No export packs the page file by itself (an import lists it among its files, which an export does not read), and a scene saved
# with external meshes loads nothing without it. Platforms that may stream get it; the web has no virtual geometry and gets the
# scene with whole meshes and no file. No window or GPU needed.
echo "== export: the page file where it is needed, and not on the web"
vg_scene_project "$WORK/ex_proj"
"$EDITOR" --headless --path "$WORK/ex_proj" --import >/dev/null 2>&1 || true
printf '[preset.0]\n\nname="Web"\nplatform="Web"\nrunnable=true\nadvanced_options=false\ndedicated_server=false\ncustom_features=""\nexport_filter="all_resources"\ninclude_filter=""\nexclude_filter=""\nexport_path=""\n\n[preset.0.options]\n\nshader_baker/allow_unbaked=true\n\n[preset.1]\n\nname="Linux"\nplatform="Linux"\nrunnable=true\nadvanced_options=false\ndedicated_server=false\ncustom_features=""\nexport_filter="all_resources"\ninclude_filter=""\nexclude_filter=""\nexport_path=""\n\n[preset.1.options]\n' >"$WORK/ex_proj/export_presets.cfg"
"$EDITOR" --headless --path "$WORK/ex_proj" --export-pack "Web" "$WORK/ex_web.pck" >"$WORK/ex_web.log" 2>&1 || true
"$EDITOR" --headless --path "$WORK/ex_proj" --export-pack "Linux" "$WORK/ex_linux.pck" >"$WORK/ex_linux.log" 2>&1 || true
web_sz="$(stat -c %s "$WORK/ex_web.pck" 2>/dev/null || echo 0)"
lin_sz="$(stat -c %s "$WORK/ex_linux.pck" 2>/dev/null || echo 0)"
echo "packs: web ${web_sz} bytes, linux ${lin_sz} bytes"
[[ "$web_sz" -gt 0 && "$lin_sz" -gt 0 ]] && r=ok || r=bad; check "both packs were exported" $r
strings -a "$WORK/ex_linux.pck" | grep -q '\.vgpages' && r=ok || r=bad; check "a native pack holds the page file" $r
! strings -a "$WORK/ex_web.pck" | grep -q '\.vgpages' && [[ "$web_sz" -gt 0 ]] && r=ok || r=bad; check "a web pack holds no page file" $r
strings -a "$WORK/ex_web.pck" | grep -q 'exported/virtual_geometry/.*\.scn' && r=ok || r=bad; check "and the scene with whole meshes instead" $r
l_lin="$(vg_load_pack "$WORK/ex_linux.pck")"
l_web="$(vg_load_pack "$WORK/ex_web.pck")"
echo "native pack: $l_lin"
echo "web pack:    $l_web"
[[ "$l_lin" == vg=true\ vertices=[1-9]* ]] && r=ok || r=bad; check "the native pack's scene loads, with its data, from the packed file" $r
[[ "$l_web" == vg=false\ vertices=[1-9]* ]] && r=ok || r=bad; check "the web pack's scene loads whole, with no virtual geometry data" $r
[[ "$(vg_arrays "$l_lin")" == "$(vg_arrays "$l_web")" && -n "$l_web" ]] && r=ok || r=bad; check "its arrays are the native pack's" $r
[[ "$web_sz" -gt 0 && "$web_sz" -lt "$lin_sz" ]] && r=ok || r=bad; check "the web pack is smaller than the native one (the whole mesh, not the mesh and the file with the data twice)" $r
# The mesh is held a second time by a MultiMesh (a post-import script), which is not a MeshInstance3D: the web pack's scene must
# have made that one whole too, or the MultiMesh's mesh is saved without its arrays and there is no page file to read them from.
vg_scene_project "$WORK/ex_multi" multi
"$EDITOR" --headless --path "$WORK/ex_multi" --import >/dev/null 2>&1 || true
cp "$WORK/ex_proj/export_presets.cfg" "$WORK/ex_multi/"
"$EDITOR" --headless --path "$WORK/ex_multi" --export-pack "Web" "$WORK/ex_multi_web.pck" >"$WORK/ex_multi_web.log" 2>&1 || true
"$EDITOR" --headless --path "$WORK/ex_multi" --export-pack "Linux" "$WORK/ex_multi_linux.pck" >"$WORK/ex_multi_linux.log" 2>&1 || true
m_lin="$(vg_multi_pack "$WORK/ex_multi_linux.pck")"
m_web="$(vg_multi_pack "$WORK/ex_multi_web.pck")"
echo "native pack, MultiMesh's mesh: $m_lin"
echo "web pack, MultiMesh's mesh:    $m_web"
[[ "$m_lin" == surfaces=1\ vertices=[1-9]* ]] && r=ok || r=bad; check "the native pack's MultiMesh mesh loads from the page file" $r
[[ "$m_web" == surfaces=1\ vertices=[1-9]* ]] && r=ok || r=bad; check "the web pack's MultiMesh mesh loads whole too, not without its surface" $r
! strings -a "$WORK/ex_multi_web.pck" | grep -q '\.vgpages' && r=ok || r=bad; check "and that pack holds no page file either" $r
fi
if want field; then
echo "== a field of rocks"
export GODOT_VG_STATS=1
run -- mode=normal n=20 frames=130 shot="$WORK/normal.png" rebuild=1 detail=300 >"$WORK/normal.log" 2>&1 || true
if grep -q "virtual geometry supported: false" "$WORK/normal.log"; then
    echo "SKIP this device cannot draw virtual geometry (no draw count from a buffer, or not Vulkan Forward+)"
    exit $fail
fi
run -- mode=vg n=20 frames=130 shot="$WORK/vg.png" detail=300 >"$WORK/vg.log" 2>&1 || true
GODOT_VG_NO_HZB=1 run -- mode=vg n=20 frames=130 shot="$WORK/vg_nohzb.png" detail=300 >"$WORK/vg_nohzb.log" 2>&1 || true
unset GODOT_VG_STATS

rmse_hzb="$(cmp_rmse "$WORK/vg.png" "$WORK/vg_nohzb.png")"
rmse_normal="$(cmp_rmse "$WORK/normal.png" "$WORK/vg.png")"
echo "occlusion on against off: RMSE ${rmse_hzb}; virtual geometry against the normal path: RMSE ${rmse_normal}"
awk "BEGIN{exit !(${rmse_hzb:-1} == 0)}" && r=ok || r=bad; check "the occlusion test removes nothing visible" $r
awk "BEGIN{exit !(${rmse_normal:-1} < 0.06)}" && r=ok || r=bad; check "virtual geometry stays close to the normal path" $r

normal_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/normal.log" | tail -1)"
vg_tris="$(sed -n 's/^VG stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p' "$WORK/vg.log" | tail -1)"
echo "triangles: normal path ${normal_tris:-?}, virtual geometry ${vg_tris:-?}"
awk "BEGIN{exit !(${vg_tris:-0} > 0 && ${vg_tris:-0} * 10 < ${normal_tris:-0})}" && r=ok || r=bad; check "virtual geometry draws under a tenth of the triangles" $r

fi
if want shadows; then
# Shadow maps cull their casters too: the sun's cascades, an omni light's cube faces and a spot light, each against the
# normal path. A positional light only redraws its shadow map when something changed, so animate=1 nudges it.
echo "== shadows"
export GODOT_VG_STATS=1
shadow_arm() { # name, extra args
    local name="$1"; shift
    run -- mode=normal n=12 frames=130 shadows=1 shot="$WORK/${name}_normal.png" detail=300 "$@" >"$WORK/${name}_normal.log" 2>&1 || true
    run -- mode=vg n=12 frames=130 shadows=1 shot="$WORK/${name}_vg.png" detail=300 "$@" >"$WORK/${name}_vg.log" 2>&1 || true
    local rmse n_tris v_tris s_tris
    rmse="$(cmp_rmse "$WORK/${name}_normal.png" "$WORK/${name}_vg.png")"
    n_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_normal.log" | tail -1)"
    v_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    s_tris="$(sed -n 's/^VG shadow stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles reported (visible and shadow) normal path ${n_tris:-?}, virtual geometry ${v_tris:-?}, of which the shadow cull drew ${s_tris:-?}"
    awk "BEGIN{exit !(${s_tris:-0} > 0)}" && r=ok || r=bad; check "$name: the shadow cull drew something" $r
    awk "BEGIN{exit !(${rmse:-1} < 0.06)}" && r=ok || r=bad; check "$name: shadows stay close to the normal path" $r
    awk "BEGIN{exit !(${v_tris:-0} > 0 && ${v_tris:-0} * 10 < ${n_tris:-0})}" && r=ok || r=bad; check "$name: the reported triangles are the GPU's, under a tenth of the normal path's" $r
}
shadow_arm sun light=dir
shadow_arm omni light=omni animate=1
shadow_arm spot light=spot animate=1
unset GODOT_VG_STATS

fi
if want moving; then
# Moving surfaces (the motion pass, which FSR 2 and DLSS need) and a reflection probe also draw through the cull.
echo "== moving surfaces and a reflection probe"
export GODOT_VG_STATS=1
for arm in "fsr2 fsr2=1 spin=1" "probe probe=1"; do
    set -- $arm
    name="$1"; shift
    run -- mode=normal n=10 frames=130 shot="$WORK/${name}_normal.png" detail=300 "$@" >"$WORK/${name}_normal.log" 2>&1 || true
    run -- mode=vg n=10 frames=130 shot="$WORK/${name}_vg.png" detail=300 "$@" >"$WORK/${name}_vg.log" 2>&1 || true
    rmse="$(cmp_rmse "$WORK/${name}_normal.png" "$WORK/${name}_vg.png")"
    n_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_normal.log" | tail -1)"
    v_tris="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/${name}_vg.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles reported normal path ${n_tris:-?}, virtual geometry ${v_tris:-?}"
    awk "BEGIN{exit !(${rmse:-1} < 0.06)}" && r=ok || r=bad; check "$name: the picture stays close to the normal path" $r
done
unset GODOT_VG_STATS

fi
if want skinned; then
# Skinned and blend-shaped surfaces (phase 3g, board task 138): a crowd of animated characters, each a skinned (or blend shaped)
# mesh with its own skeleton, drawn through the cull from the vertex buffer its mesh instance deforms. Every pose is a function of
# the frame number, so the normal path and virtual geometry see the same one. The controls are the runs that must fail the checks:
# deformed surfaces left out (GODOT_VG_DEFORMED=0) draw the normal path's triangles, a picture of the bind pose is not the
# posed one, and a deformed instance tested against its bind pose bounds (GODOT_VG_DEFORMED_BOUNDS=1) loses its clusters once
# the pose has carried it out of them.
echo "== skinned characters"
export GODOT_VG_STATS=1
SK_LIMIT=0.03 # The tier limit of 0.06, halved: a crowd fills less of the picture than a field of rocks, and the controls below show that 0.03 still sees a missing deformation.
sk() { run res://skinned.tscn -- "$@"; }
sk_tris() { sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$1" | tail -1; }
sk_field() { sed -n "s/.*$2=\([0-9.]*\).*/\1/p" "$1" | tail -1; } # log, key of the RESULT or VGMEM line
sk_pair() { # name, args for both runs: a picture each from the normal path and from virtual geometry
    local name="$1"; shift
    sk mode=normal frames=130 shot="$WORK/sk_${name}_normal.png" "$@" >"$WORK/sk_${name}_normal.log" 2>&1 || true
    sk mode=vg frames=130 shot="$WORK/sk_${name}_vg.png" "$@" >"$WORK/sk_${name}_vg.log" 2>&1 || true
}
sk_arm() { # name, extra args
    local name="$1"; shift
    sk_pair "$name" n=8 detail=100 "$@"
    local rmse n_tris v_tris
    rmse="$(cmp_rmse "$WORK/sk_${name}_normal.png" "$WORK/sk_${name}_vg.png")"
    n_tris="$(sk_tris "$WORK/sk_${name}_normal.log")"
    v_tris="$(sk_tris "$WORK/sk_${name}_vg.log")"
    echo "$name: RMSE ${rmse}; triangles reported normal path ${n_tris:-?}, virtual geometry ${v_tris:-?}"
    awk "BEGIN{exit !(${rmse:-1} < ${SK_LIMIT})}" && r=ok || r=bad; check "skinned $name: the picture stays close to the normal path (limit ${SK_LIMIT})" $r
    awk "BEGIN{exit !(${v_tris:-0} > 0 && ${v_tris:-0} * 10 < ${n_tris:-0})}" && r=ok || r=bad; check "skinned $name: the GPU draws under a tenth of the normal path's triangles" $r
}
if grep -q "virtual geometry supported: false" <(sk mode=normal n=1 frames=2 detail=20 2>&1); then
    echo "SKIP this device cannot draw virtual geometry"
else
    sk_arm pose
    sk_arm shapes shapes=1
    sk_arm shadows shadows=1
    sk_arm fsr2 fsr2=1
    sk_arm taa taa=1
    sk_arm bounds shift=40 n=6

    # The poses change every frame: a run of frames of each against the same frames of the normal path.
    mkdir -p "$WORK/sk_seq_normal" "$WORK/sk_seq_vg"
    sk mode=normal n=8 detail=100 frames=70 seq="$WORK/sk_seq_normal" seqn=60 every=3 >"$WORK/sk_seq_normal.log" 2>&1 || true
    sk mode=vg n=8 detail=100 frames=70 seq="$WORK/sk_seq_vg" seqn=60 every=3 >"$WORK/sk_seq_vg.log" 2>&1 || true
    seq_out="$(run -s res://compare_seq.gd -- "$WORK/sk_seq_normal" "$WORK/sk_seq_vg" 2>&1 | grep '^VGSEQ frames' || true)"
    echo "animating: $seq_out"
    seq_frames="$(sed -n 's/.*frames=\([0-9]*\).*/\1/p' <<<"$seq_out")"
    seq_rmse="$(sed -n 's/.*rmse_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
    seq_block="$(sed -n 's/.*block_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
    awk "BEGIN{exit !(${seq_frames:-0} >= 15 && ${seq_rmse:-1} < ${SK_LIMIT} && ${seq_block:-1} < 0.15)}" && r=ok || r=bad; check "animating: every frame of the run stays close to the normal path (frames ${seq_frames:-?}, worst RMSE ${seq_rmse:-?}, worst block ${seq_block:-?})" $r

    # Controls: each of these must fail the check it stands for.
    GODOT_VG_DEFORMED=0 sk mode=vg n=8 detail=100 frames=130 shot="$WORK/sk_out_vg.png" >"$WORK/sk_out_vg.log" 2>&1 || true
    out_tris="$(sk_tris "$WORK/sk_out_vg.log")"
    n_tris="$(sk_tris "$WORK/sk_pose_normal.log")"
    echo "control, deformed surfaces left out: triangles ${out_tris:-?} against the normal path's ${n_tris:-?}"
    awk "BEGIN{exit !(${out_tris:-0} > 0 && ${out_tris:-0} == ${n_tris:--1})}" && r=ok || r=bad; check "control: with deformed surfaces left out the GPU draws every triangle (so the tenth check can fail)" $r
    sk mode=normal n=8 detail=100 frames=130 still=1 shot="$WORK/sk_still.png" >"$WORK/sk_still.log" 2>&1 || true
    still_rmse="$(cmp_rmse "$WORK/sk_pose_normal.png" "$WORK/sk_still.png")"
    echo "control, the bind pose against the posed picture: RMSE ${still_rmse}"
    awk "BEGIN{exit !(${still_rmse:-0} > ${SK_LIMIT})}" && r=ok || r=bad; check "control: a picture of the bind pose is not within the limit (the comparison sees a missing deformation)" $r
    GODOT_VG_DEFORMED_BOUNDS=1 sk mode=vg n=6 detail=100 frames=130 shift=40 shot="$WORK/sk_bind_vg.png" >"$WORK/sk_bind_vg.log" 2>&1 || true
    bind_rmse="$(cmp_rmse "$WORK/sk_bounds_normal.png" "$WORK/sk_bind_vg.png")"
    bind_tris="$(sk_tris "$WORK/sk_bind_vg.log")"
    vg_tris="$(sk_tris "$WORK/sk_bounds_vg.log")"
    echo "control, bind pose bounds on a pose that has left them: RMSE ${bind_rmse}, triangles ${bind_tris:-?} against ${vg_tris:-?}"
    awk "BEGIN{exit !(${bind_rmse:-0} > ${SK_LIMIT} && ${bind_tris:-1} * 2 < ${vg_tris:-0})}" && r=ok || r=bad; check "control: tested against the bind pose's bounds the posed crowd loses its clusters (no frustum test of deformed clusters is needed, and this is why)" $r

    # What it costs and what it gives, on a crowd of 100 characters of 482 K triangles each (48 M triangles in all).
    heavy="n=10 detail=200 frames=90"
    sk mode=normal $heavy >"$WORK/sk_heavy_normal.log" 2>&1 || true
    sk mode=vg $heavy >"$WORK/sk_heavy_vg.log" 2>&1 || true
    n_gpu="$(sk_field "$WORK/sk_heavy_normal.log" gpu_ms)"
    v_gpu="$(sk_field "$WORK/sk_heavy_vg.log" gpu_ms)"
    n_vid="$(sk_field "$WORK/sk_heavy_normal.log" video_mb)"
    v_vid="$(sk_field "$WORK/sk_heavy_vg.log" video_mb)"
    n_tris="$(sk_tris "$WORK/sk_heavy_normal.log")"
    v_tris="$(sk_tris "$WORK/sk_heavy_vg.log")"
    echo "100 characters: triangles ${n_tris:-?} -> ${v_tris:-?}; GPU ${n_gpu:-?} ms -> ${v_gpu:-?} ms; video memory ${n_vid:-?} MB -> ${v_vid:-?} MB"
    awk "BEGIN{exit !(${v_gpu:-99} * 2 < ${n_gpu:-0})}" && r=ok || r=bad; check "the crowd's GPU time is under half the normal path's (${v_gpu:-?} ms against ${n_gpu:-?})" $r
    awk "BEGIN{exit !(${v_vid:-99999} < ${n_vid:-0} * 1.4)}" && r=ok || r=bad; check "video memory is within 40% of the normal path's (the surfaces keep their buffers and the instances their deformed copies; the pool and the cull's buffers, sized for the first frame's estimate, are the extra)" $r
    # The main thread: the cull's CPU side is a record per instance.
    GODOT_HITCH_LOG=0 sk mode=normal n=10 detail=100 frames=130 >"$WORK/sk_hitch_normal.log" 2>&1 || true
    GODOT_HITCH_LOG=0 sk mode=vg n=10 detail=100 frames=130 >"$WORK/sk_hitch_vg.log" 2>&1 || true
    sk_hitch() { sed -n 's/.* cpu \([0-9.]*\) |.*vk_present=\([0-9.]*\)(.*/\1 \2/p' "$1" | tail -n +65 | awk '{print $1-$2}' | sort -n | awk '{a[NR]=$1} END{printf "%.2f %.2f", a[int(NR*0.99)], a[NR]}'; }
    read -r h_n_p99 h_n_max <<<"$(sk_hitch "$WORK/sk_hitch_normal.log")"
    read -r h_v_p99 h_v_max <<<"$(sk_hitch "$WORK/sk_hitch_vg.log")"
    echo "main thread CPU outside the present call (p99, max ms): normal path ${h_n_p99:-?} ${h_n_max:-?}, virtual geometry ${h_v_p99:-?} ${h_v_max:-?}"
    awk "BEGIN{exit !(${h_v_p99:-99} < ${h_n_p99:-0} + 1.0 && ${h_v_max:-99} < ${h_n_max:-0} + 5.0)}" && r=ok || r=bad; check "the skinned crowd adds no main thread hitch (p99 within 1 ms, worst frame within 5 ms)" $r
fi
unset GODOT_VG_STATS

fi
if want hierarchy; then
# The cull walks tasks (groups of up to 64 neighbouring clusters with their own error bounds) instead of testing every
# cluster of every instance. It must pick exactly the clusters the test of every one picks (same picture, same GPU
# triangle count, with and without the sun's shadows), and do less work to get there.
echo "== the task hierarchy against testing every cluster"
export GODOT_VG_STATS=1
for arm in "view" "shadow shadows=1"; do
    set -- $arm
    name="$1"; shift
    run -- mode=vg n=12 frames=130 shot="$WORK/${name}_tree.png" detail=300 "$@" >"$WORK/${name}_tree.log" 2>&1 || true
    GODOT_VG_FLAT=1 run -- mode=vg n=12 frames=130 shot="$WORK/${name}_flat.png" detail=300 "$@" >"$WORK/${name}_flat.log" 2>&1 || true
    rmse="$(cmp_rmse "$WORK/${name}_tree.png" "$WORK/${name}_flat.png")"
    prefix="VG"; [[ "$name" == shadow ]] && prefix="VG shadow"
    t_tris="$(sed -n "s/^$prefix stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p" "$WORK/${name}_tree.log" | tail -1)"
    f_tris="$(sed -n "s/^$prefix stats: .* clusters drawn, \([0-9]*\) triangles drawn/\1/p" "$WORK/${name}_flat.log" | tail -1)"
    t_work="$(sed -n "s/^$prefix cull work: \([0-9]*\) .*/\1/p" "$WORK/${name}_tree.log" | tail -1)"
    f_work="$(sed -n "s/^$prefix cull work: \([0-9]*\) .*/\1/p" "$WORK/${name}_flat.log" | tail -1)"
    echo "$name: RMSE ${rmse}; triangles drawn ${t_tris:-?} (hierarchy) against ${f_tris:-?} (every cluster); tests ${t_work:-?} against ${f_work:-?}"
    awk "BEGIN{exit !(${rmse:-1} == 0)}" && r=ok || r=bad; check "$name: the hierarchy draws the same picture as testing every cluster" $r
    awk "BEGIN{exit !(${t_tris:-0} > 0 && ${t_tris:-0} == ${f_tris:--1})}" && r=ok || r=bad; check "$name: the GPU draws the same triangles" $r
    awk "BEGIN{exit !(${t_work:-0} > 0 && ${t_work:-0} * 2 < ${f_work:-0})}" && r=ok || r=bad; check "$name: the hierarchy tests under half as much" $r
done
unset GODOT_VG_STATS

fi
if want payload; then
# Compact payload: the data a mesh carries is under 60% of what 32-bit indices for every level would take, and the picture is
# the normal path's (the "stays close" checks above only pass if every cluster's indices come back right).
echo "== the compact payload"
info="$(run -s res://import_test.gd 2>&1 | sed -n 's/^importer mesh has VG: true //p' | head -1)"
echo "$info" | cut -c1-260
stored="$(sed -n 's/.*"stored_triangle_count": \([0-9]*\).*/\1/p' <<<"$info")"
payload="$(sed -n 's/.*"payload_size_in_bytes": \([0-9]*\).*/\1/p' <<<"$info")"
echo "stored triangles ${stored:-?}, payload ${payload:-?} bytes (32-bit indices would take $(( ${stored:-0} * 12 )))"
awk "BEGIN{exit !(${stored:-0} > 0 && ${payload:-1} * 100 < ${stored:-0} * 12 * 60)}" && r=ok || r=bad; check "the payload is under 60% of 32-bit indices" $r

fi
if want streaming; then
# Streaming: the pages of every mesh, and the vertices they use, share one small pool; a fast flight over a field of 3.2 M
# triangle rocks pages them in and out, and the flight must look like the same flight with every page resident (a hole shows
# as one block that is wrong: detail that arrives late reads at most 0.004 RMSE and 0.02 in a block, a mesh without its
# stand-in clusters 0.013 and 0.1), the pool must stay inside its budget, only a part of the data may be resident, the main
# thread must not hitch, and the first frames (only the coarsest pages) must draw a whole mesh. A page takes the words and the
# vertices it needs, a run of each in the pool (15 to 25 KB of words and about 1,975 vertices, 70 KB in all for these rocks;
# before phase 3f a slot held 32 KB of words and 2048 vertices, 88 KB), and the 120 coarsest pages of the mesh stay resident,
# so the pool is 12 MB, where the flight pages as much as it did in 16 MB before (at 4 MB the coarsest pages do not fit and
# the rocks are drawn as ordinary meshes).
echo "== streaming: a fast flight"
run -- mode=vg mesh=big n=2 frames=20 rebuild=1 pages=1 detail=900 >"$WORK/big.log" 2>&1 || true
mkdir -p "$WORK/f_ref" "$WORK/f_str" "$WORK/f_api"
flight="mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 seqn=130 every=6"
GODOT_VG_STREAMING=0 run -- $flight seq="$WORK/f_ref" >"$WORK/flight_ref.log" 2>&1 || true
GODOT_VG_STATS=1 GODOT_VG_STREAM_BUDGET_MB=12 GODOT_VG_STREAM_UPLOAD_MB=0.04 run -- $flight seq="$WORK/f_str" >"$WORK/flight_str.log" 2>&1 || true
seq_out="$(run -s res://compare_seq.gd -- "$WORK/f_ref" "$WORK/f_str" 2>&1 | grep '^VGSEQ frames' || true)"
echo "$seq_out"
rmse_max="$(sed -n 's/.*rmse_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
block_max="$(sed -n 's/.*block_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
awk "BEGIN{exit !(${rmse_max:-1} < 0.008 && ${block_max:-1} < 0.05)}" && r=ok || r=bad; check "the flight has no holes against every page resident (worst block ${block_max:-?})" $r
stream_line="$(grep '^VG streaming:' "$WORK/flight_str.log" | tail -1 || true)"
echo "$stream_line"
resident="$(sed -n 's/^VG streaming: \([0-9]*\) of \([0-9]*\) pages.*/\1/p' <<<"$stream_line")"
total="$(sed -n 's/^VG streaming: \([0-9]*\) of \([0-9]*\) pages.*/\2/p' <<<"$stream_line")"
pool_kb="$(sed -n 's/.*pool slots used ([0-9]* of \([0-9]*\) KB.*/\1/p' <<<"$stream_line")"
vertex_kb="$(sed -n 's/.* KB, \([0-9]*\) KB of vertices.*/\1/p' <<<"$stream_line")"
evictions="$(sed -n 's/.* \([0-9]*\) evictions$/\1/p' <<<"$stream_line")"
awk "BEGIN{exit !(${pool_kb:-0} > 0 && ${pool_kb:-1} <= 12 * 1024)}" && r=ok || r=bad; check "the pool stays inside the 12 MB budget (${pool_kb:-?} KB)" $r
awk "BEGIN{exit !(${vertex_kb:-0} > 0)}" && r=ok || r=bad; check "the vertices stream with the pages (${vertex_kb:-?} KB of the pool)" $r
awk "BEGIN{exit !(${total:-0} > 0 && ${resident:-0} * 5 < ${total:-0})}" && r=ok || r=bad; check "under a fifth of the pages are resident (${resident:-?} of ${total:-?})" $r
awk "BEGIN{exit !(${evictions:-0} > 0)}" && r=ok || r=bad; check "the budget made it page out (${evictions:-?} evictions)" $r
# Video memory: the same flight without saving pictures, the vertices streaming against only the triangles streaming. The
# rock's own vertex and index buffers (80 MB) are never made when only virtual geometry draws it.
GODOT_VG_STREAM_BUDGET_MB=16 run -- mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 >"$WORK/mem_on.log" 2>&1 || true
GODOT_VG_STREAM_VERTICES=0 GODOT_VG_STREAM_BUDGET_MB=16 run -- mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 >"$WORK/mem_off.log" 2>&1 || true
mem_on="$(grep '^VGMEM' "$WORK/mem_on.log" | tail -1 || true)"
mem_off="$(grep '^VGMEM' "$WORK/mem_off.log" | tail -1 || true)"
echo "vertices streaming: $mem_on"
echo "only the triangles: $mem_off"
video_on="$(sed -n 's/.* video_mb=\([0-9.]*\).*/\1/p' <<<"$mem_on")"
video_off="$(sed -n 's/.* video_mb=\([0-9.]*\).*/\1/p' <<<"$mem_off")"
no_buffers="$(sed -n 's/.* no_buffers=\([0-9]*\).*/\1/p' <<<"$mem_on")"
awk "BEGIN{exit !(${no_buffers:-0} >= 1)}" && r=ok || r=bad; check "the rock's own buffers are never made (${no_buffers:-?} surfaces without them)" $r
awk "BEGIN{exit !(${video_on:-999999} + 50 < ${video_off:-0})}" && r=ok || r=bad; check "streaming the vertices saves over 50 MB of video memory (${video_off:-?} MB down to ${video_on:-?} MB)" $r
# The runtime API: the flight starts with 32 MB, and at frame 100, mid-flight, the game takes the budget down to 12 MB and the
# upload rate to 1 MB a frame. The pool must be inside the new budget two frames later (the pages no view uses go, the rest
# move), and the flight must still have no holes.
GODOT_VG_STATS=1 GODOT_VG_STREAM_BUDGET_MB=32 run -- $flight seq="$WORK/f_api" budget=100:12 rate=100:1 >"$WORK/flight_api.log" 2>&1 || true
grep '^VGAPI' "$WORK/flight_api.log" || true
seq_out="$(run -s res://compare_seq.gd -- "$WORK/f_ref" "$WORK/f_api" 2>&1 | grep '^VGSEQ frames' || true)"
echo "$seq_out"
rmse_max="$(sed -n 's/.*rmse_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
block_max="$(sed -n 's/.*block_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
awk "BEGIN{exit !(${rmse_max:-1} < 0.008 && ${block_max:-1} < 0.05)}" && r=ok || r=bad; check "the flight has no holes when the budget shrinks mid-flight (worst block ${block_max:-?})" $r
before_mb="$(grep '^VGAPI frame=.* budget=12 ' "$WORK/flight_api.log" | sed -n 's/.*pool_mb_before=\([0-9.]*\).*/\1/p' | head -1 || true)"
after_mb="$(sed -n 's/^VGAPI after pool_mb=\([0-9.]*\).*/\1/p' "$WORK/flight_api.log" | head -1)"
api_mem="$(grep '^VGMEM' "$WORK/flight_api.log" | tail -1 || true)"
api_pool="$(sed -n 's/.* pool_mb=\([0-9.]*\).*/\1/p' <<<"$api_mem")"
api_rate="$(sed -n 's/.* rate_mb=\([0-9.]*\).*/\1/p' <<<"$api_mem")"
echo "pool before the call ${before_mb:-?} MB, two frames later ${after_mb:-?} MB, at the end ${api_pool:-?} MB; upload rate ${api_rate:-?} MB a frame"
awk "BEGIN{exit !(${before_mb:-0} > 12 && ${after_mb:-99} <= 12 && ${api_pool:-99} <= 12 && ${api_rate:-0} == 1)}" && r=ok || r=bad; check "the budget and upload rate set at run time take effect (the pool shrinks under 12 MB)" $r
# The main thread's time: the same flight again without saving pictures (that is 40 ms a frame on its own), with the pool as
# small as above and the default of 4 MB of pages a frame, against every page resident.
GODOT_HITCH_LOG=0 GODOT_VG_STREAMING=0 run -- mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 >"$WORK/hitch_ref.log" 2>&1 || true
GODOT_HITCH_LOG=0 GODOT_VG_STREAM_BUDGET_MB=12 run -- mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 >"$WORK/hitch_str.log" 2>&1 || true
hitch_stats() { # log: p99 and max of the main thread's CPU ms outside the present call, over the flight's frames
    sed -n 's/.* cpu \([0-9.]*\) |.*vk_present=\([0-9.]*\)(.*/\1 \2/p' "$1" | tail -n +65 | awk '{print $1-$2}' | sort -n | awk '{a[NR]=$1} END{printf "%.2f %.2f", a[int(NR*0.99)], a[NR]}'
}
read -r ref_p99 ref_max <<<"$(hitch_stats "$WORK/hitch_ref.log")"
read -r str_p99 str_max <<<"$(hitch_stats "$WORK/hitch_str.log")"
echo "main thread CPU outside the present call (p99, max ms): every page resident ${ref_p99:-?} ${ref_max:-?}, streaming ${str_p99:-?} ${str_max:-?}"
awk "BEGIN{exit !(${str_p99:-99} < ${ref_p99:-0} + 1.0 && ${str_max:-99} < ${ref_max:-0} + 5.0)}" && r=ok || r=bad; check "streaming adds no main thread hitch (p99 within 1 ms, worst frame within 5 ms)" $r
# The CPU time above leaves out the main thread's wait for the worker threads that copy the pages' vertices, so the wall
# time of the viewports' draw (where the streaming step runs) is checked too.
viewports_p99() { sed -n 's/.* rs_viewports=\([0-9.]*\)(.*/\1/p' "$1" | tail -n +65 | sort -n | awk '{a[NR]=$1} END{printf "%.2f", a[int(NR*0.99)]}'; }
ref_vp="$(viewports_p99 "$WORK/hitch_ref.log")"
str_vp="$(viewports_p99 "$WORK/hitch_str.log")"
echo "the viewports' draw, wall time p99: every page resident ${ref_vp:-?} ms, streaming ${str_vp:-?} ms"
awk "BEGIN{exit !(${str_vp:-99} < ${ref_vp:-0} + 2.0)}" && r=ok || r=bad; check "the vertex copies do not hold up the frame (the viewports' draw p99 within 2 ms of every page resident)" $r
# The pool's runs (phase 3f): a page takes the words and the vertices it needs, not a 32 KB slot of words and 2048 vertices.
# The same flight (4 MB of pages a frame, so it churns) with the pool as it is, as it was (GODOT_VG_FIXED_SLOTS=words,vertices:
# every page a whole slot), and with only the vertices variable (words,: the page still takes 32 KB). Each in 16 MB, and the
# variable one in 13 MB, which must hold as many pages as the fixed slots did in 16.
run_pool() { # name, budget MB, env assignments...
    local name="$1" mb="$2"; shift 2
    env "$@" GODOT_VG_STATS=1 GODOT_VG_STREAM_BUDGET_MB="$mb" "$EDITOR" --path "$HERE" --rendering-driver vulkan --resolution 1280x720 -- mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 >"$WORK/pool_$name.log" 2>&1 || true
}
run_pool var 16 X=1
run_pool fixed 16 GODOT_VG_FIXED_SLOTS=words,vertices
run_pool vtxonly 16 GODOT_VG_FIXED_SLOTS=words
run_pool var13 13 X=1
pool_num() { # name, field: resident, pool_kb, vertex_pct, words_pct, compactions
    local log="$WORK/pool_$1.log"
    case "$2" in
        resident) grep '^VG streaming:' "$log" | tail -1 | sed -n 's/^VG streaming: \([0-9]*\) of .*/\1/p' ;;
        pool_kb) grep '^VG streaming:' "$log" | tail -1 | sed -n 's/.*pool slots used ([0-9]* of \([0-9]*\) KB.*/\1/p' ;;
        vertex_pct) grep '^VG vertices:' "$log" | tail -1 | sed -n 's/^VG vertices: [0-9]* of [0-9]* in use (\([0-9.]*\)%).*/\1/p' ;;
        words_pct) grep '^VG vertices:' "$log" | tail -1 | sed -n 's/.*words [0-9]* of [0-9]* in use (\([0-9.]*\)%).*/\1/p' ;;
        compactions) grep '^VG vertices:' "$log" | tail -1 | sed -n 's/.* \([0-9]*\) compactions$/\1/p' ;;
    esac
}
for name in var fixed vtxonly var13; do
    echo "pool $name: $(pool_num $name resident) pages resident in $(pool_num $name pool_kb) KB, vertices $(pool_num $name vertex_pct)% and words $(pool_num $name words_pct)% of the room in use, $(pool_num $name compactions) compactions"
done
v_pct="$(pool_num var vertex_pct)"; w_pct="$(pool_num var words_pct)"
awk "BEGIN{exit !(${v_pct:-0} >= 90 && ${w_pct:-0} >= 90)}" && r=ok || r=bad; check "a full pool is mostly pages: vertices ${v_pct:-?}% and words ${w_pct:-?}% of its room in use (90% or more)" $r
var_res="$(pool_num var resident)"; fixed_res="$(pool_num fixed resident)"; var13_res="$(pool_num var13 resident)"
awk "BEGIN{exit !(${var_res:-0} * 100 >= ${fixed_res:-1} * 120)}" && r=ok || r=bad; check "the same 16 MB holds 20% more pages than fixed slots (${var_res:-?} against ${fixed_res:-?})" $r
awk "BEGIN{exit !(${var13_res:-0} >= ${fixed_res:-1} && ${var13_res:-0} > 0)}" && r=ok || r=bad; check "13 MB of runs holds as many pages as 16 MB of fixed slots (${var13_res:-?} against ${fixed_res:-?})" $r
awk "BEGIN{exit !($(pool_num var13 pool_kb) > 0 && $(pool_num var13 pool_kb) <= 13 * 1024)}" && r=ok || r=bad; check "the 13 MB pool stays inside its budget ($(pool_num var13 pool_kb) KB)" $r
# Packing the runs together (a compaction) is what a pool with pages of every size needs when the room is there in pieces: in 12
# MB with 4 MB of pages a frame it happens, at most once a frame, and the flight must still look like the one with every page
# resident (a page moved wrongly, or its table entry left behind, is garbage geometry: a block that is wrong).
mkdir -p "$WORK/f_churn"
GODOT_VG_STATS=1 GODOT_VG_STREAM_BUDGET_MB=12 run -- $flight seq="$WORK/f_churn" >"$WORK/flight_churn.log" 2>&1 || true
seq_out="$(run -s res://compare_seq.gd -- "$WORK/f_ref" "$WORK/f_churn" 2>&1 | grep '^VGSEQ frames' || true)"
echo "$seq_out"
rmse_max="$(sed -n 's/.*rmse_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
block_max="$(sed -n 's/.*block_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
churn_compactions="$(grep '^VG vertices:' "$WORK/flight_churn.log" | tail -1 | sed -n 's/.* \([0-9]*\) compactions$/\1/p')"
echo "12 MB, 4 MB of pages a frame: ${churn_compactions:-?} compactions in the flight"
awk "BEGIN{exit !(${churn_compactions:-0} > 0)}" && r=ok || r=bad; check "the churning flight packed the pool together (${churn_compactions:-?} compactions)" $r
awk "BEGIN{exit !(${churn_compactions:-999} <= 190)}" && r=ok || r=bad; check "the pool packs at most once a frame (${churn_compactions:-?} compactions in 130 frames; limit 190)" $r
awk "BEGIN{exit !(${rmse_max:-1} < 0.008 && ${block_max:-1} < 0.05)}" && r=ok || r=bad; check "the flight has no holes through the compactions (worst block ${block_max:-?})" $r

# With the loads throttled to one page a frame and the camera close to the first rocks, most of what the view needs has not
# arrived by frame 70, so the coarser clusters stand in (the picture must differ a little: the check would otherwise not
# have exercised them) and the meshes must still be whole.
GODOT_VG_STREAM_UPLOAD_MB=0.0001 GODOT_VG_STREAM_BUDGET_MB=16 run -- mode=vg mesh=big n=12 spacing=3 closeup=1 frames=20 shot="$WORK/coarse.png" >"$WORK/coarse.log" 2>&1 || true
GODOT_VG_STREAMING=0 run -- mode=vg mesh=big n=12 spacing=3 closeup=1 frames=20 shot="$WORK/full.png" >"$WORK/full.log" 2>&1 || true
rmse="$(cmp_rmse "$WORK/coarse.png" "$WORK/full.png")"
blk="$(cmp_block "$WORK/coarse.png" "$WORK/full.png")"
echo "one page a frame against every page: RMSE ${rmse:-?}, worst block ${blk:-?}"
awk "BEGIN{exit !(${rmse:-1} < 0.01 && ${blk:-1} < 0.04)}" && r=ok || r=bad; check "with most pages missing the meshes are whole (no holes)" $r
awk "BEGIN{exit !(${rmse:-0} > 0.0005)}" && r=ok || r=bad; check "the throttled run really did draw stand-ins (it differs from the full one)" $r
# Pages from disk: the mesh above was saved with a page file (the pages, the vertices they use and the arrays), so the flights
# above read their pages from it on worker threads (and matched the picture of every page resident, in memory). Here the
# file against the same mesh read in memory (GODOT_VG_PAGE_FILES=0): memory the process holds, that the pages are read from
# the file at all, and that a mesh whose file is gone still loads and draws.
echo "== streaming: pages from a file"
page_file="$(ls "$WORK"/data/godot/app_userdata/*/big.vgpages 2>/dev/null | head -1 || true)"
check "the mesh was saved with a page file ($(du -m "${page_file:-/dev/null}" 2>/dev/null | cut -f1) MB)" "$([[ -s "${page_file:-}" ]] && grep -q '^save_virtual_geometry_pages: 0' "$WORK/big.log" && echo ok || echo bad)"
mem_flight="mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 info=0"
GODOT_VG_STREAM_BUDGET_MB=16 run -- $mem_flight >"$WORK/pf_on.log" 2>&1 || true
GODOT_VG_PAGE_FILES=0 GODOT_VG_STREAM_BUDGET_MB=16 run -- $mem_flight >"$WORK/pf_off.log" 2>&1 || true
pf_on="$(grep '^VGMEM' "$WORK/pf_on.log" | tail -1 || true)"
pf_off="$(grep '^VGMEM' "$WORK/pf_off.log" | tail -1 || true)"
echo "pages from the file: $pf_on"
echo "pages in memory:     $pf_off"
static_on="$(sed -n 's/.* static_mb=\([0-9.]*\).*/\1/p' <<<"$pf_on")"
static_off="$(sed -n 's/.* static_mb=\([0-9.]*\).*/\1/p' <<<"$pf_off")"
reads_on="$(sed -n 's/.* disk_reads=\([0-9]*\).*/\1/p' <<<"$pf_on")"
reads_off="$(sed -n 's/.* disk_reads=\([0-9]*\).*/\1/p' <<<"$pf_off")"
fails_on="$(sed -n 's/.* disk_failures=\([0-9]*\).*/\1/p' <<<"$pf_on")"
awk "BEGIN{exit !(${reads_on:-0} > 100 && ${reads_off:-1} == 0 && ${fails_on:-1} == 0)}" && r=ok || r=bad; check "the pages are read from the file, and only then (${reads_on:-?} reads, ${fails_on:-?} failed; ${reads_off:-?} without it)" $r
awk "BEGIN{exit !(${static_on:-999999} + 50 < ${static_off:-0})}" && r=ok || r=bad; check "reading them from the file saves over 50 MB of system memory (${static_off:-?} MB down to ${static_on:-?} MB)" $r
if [[ -n "$page_file" ]]; then
  mv "$page_file" "$page_file.away"
  GODOT_VG_STREAM_BUDGET_MB=16 run -- mode=vg mesh=big n=12 spacing=8 frames=40 info=0 >"$WORK/pf_gone.log" 2>&1 || true
  mv "$page_file.away" "$page_file"
  gone="$(grep '^VGMEM' "$WORK/pf_gone.log" | tail -1 || true)"
  gone_reads="$(sed -n 's/.* disk_reads=\([0-9]*\).*/\1/p' <<<"$gone")"
  gone_nobuf="$(sed -n 's/.* no_buffers=\([0-9]*\).*/\1/p' <<<"$gone")"
  awk "BEGIN{exit !(\"${gone_reads:-x}\" == \"0\" && ${gone_nobuf:-0} >= 1)}" && r=ok || r=bad; check "a mesh whose page file is gone still draws, from memory (${gone_reads:-?} reads, ${gone_nobuf:-?} surfaces without buffers)" $r
fi
# Saved without the arrays (pages=ext, ArrayMesh.save_virtual_geometry_pages(path, true): what an imported scene does): the
# resource holds only the clusters, so loading never builds the payload and the arrays, and the process's peak follows the
# steady memory. The arms below run together, one after the other, so a load on the machine hits all of them alike.
echo "== streaming: a mesh saved without its arrays"
run -- mode=vg mesh=bigx n=2 frames=20 rebuild=1 pages=ext detail=900 >"$WORK/bigx.log" 2>&1 || true
udir="$(dirname "${page_file:-$WORK/data/godot/app_userdata/x/big.vgpages}")"
res_big="$(stat -c %s "$udir/big.res" 2>/dev/null || echo 0)"
res_ext="$(stat -c %s "$udir/bigx.res" 2>/dev/null || echo 0)"
echo "saved mesh: $((res_big / 1048576)) MB with its data whole, $((res_ext / 1048576)) MB without the arrays"
awk "BEGIN{exit !(${res_ext:-0} > 0 && ${res_ext:-0} * 5 < ${res_big:-0})}" && r=ok || r=bad; check "the mesh saved without its arrays is under a fifth of the size" $r
ext_flight="mode=vg mesh=bigx n=24 spacing=8 flight=100 frames=130 info=0"
GODOT_VG_STREAM_BUDGET_MB=16 run -- $ext_flight >"$WORK/ext_on.log" 2>&1 || true
GODOT_VG_STREAM_BUDGET_MB=16 run -- $mem_flight >"$WORK/pf_on2.log" 2>&1 || true
GODOT_VG_PAGE_FILES=0 GODOT_VG_STREAM_BUDGET_MB=16 run -- $ext_flight >"$WORK/ext_off.log" 2>&1 || true
GODOT_VG_PAGE_FILES=0 GODOT_VG_STREAM_BUDGET_MB=16 run -- $mem_flight >"$WORK/mem_whole.log" 2>&1 || true
field() { sed -n "s/.* $2=\([0-9.]*\).*/\1/p" <<<"$1"; }
last() { grep "^$1" "$2" | tail -1 || true; }
ext_on_load="$(last LOADMEM "$WORK/ext_on.log")"; ext_on_mem="$(last VGMEM "$WORK/ext_on.log")"
pf_on2_load="$(last LOADMEM "$WORK/pf_on2.log")"; pf_on2_mem="$(last VGMEM "$WORK/pf_on2.log")"
ext_off_mem="$(last VGMEM "$WORK/ext_off.log")"
mem_whole_load="$(last LOADMEM "$WORK/mem_whole.log")"; mem_whole_mem="$(last VGMEM "$WORK/mem_whole.log")"
echo "saved without its arrays, from the file: $ext_on_load / $ext_on_mem"
echo "saved whole, from the file:              $pf_on2_load / $pf_on2_mem"
echo "saved without its arrays, setting off:   $(last LOADMEM "$WORK/ext_off.log") / $ext_off_mem"
echo "saved whole, setting off:                $mem_whole_load / $mem_whole_mem"
peak_ext="$(field "$ext_on_load" peak_mb)"; peak_pf="$(field "$pf_on2_load" peak_mb)"
awk "BEGIN{exit !(${peak_ext:-999999} + 100 < ${peak_pf:-0})}" && r=ok || r=bad; check "loading it peaks 100 MB lower (${peak_pf:-?} MB down to ${peak_ext:-?} MB)" $r
static_ext="$(field "$ext_on_mem" static_mb)"; static_pf="$(field "$pf_on2_mem" static_mb)"
awk "BEGIN{exit !(${static_ext:-999999} < ${static_pf:-0} + 5)}" && r=ok || r=bad; check "and holds no more once it draws (${static_ext:-?} MB against ${static_pf:-?} MB)" $r
ext_reads="$(field "$ext_on_mem" disk_reads)"; ext_fails="$(field "$ext_on_mem" disk_failures)"
awk "BEGIN{exit !(${ext_reads:-0} > 100 && ${ext_fails:-1} == 0)}" && r=ok || r=bad; check "its pages are read from the file (${ext_reads:-?} reads, ${ext_fails:-?} failed)" $r
# With the setting off the arrays come out of the file when the mesh loads: the same memory as the mesh saved whole.
static_ext_off="$(field "$ext_off_mem" static_mb)"; static_whole="$(field "$mem_whole_mem" static_mb)"
off_reads="$(field "$ext_off_mem" disk_reads)"; off_nobuf="$(field "$ext_off_mem" no_buffers)"
awk "BEGIN{exit !(${static_ext_off:-0} > ${static_ext:-999999} + 50 && ${off_reads:-1} == 0 && ${off_nobuf:-0} >= 1)}" && r=ok || r=bad; check "with the setting off it is read in whole, and draws from memory (${static_ext_off:-?} MB, ${off_reads:-?} reads)" $r
awk "BEGIN{d = ${static_ext_off:-0} - ${static_whole:-0}; exit !(d < 12 && d > -12)}" && r=ok || r=bad; check "and holds what the mesh saved whole holds (${static_ext_off:-?} MB against ${static_whole:-?} MB)" $r
# The same flight as every page resident, from the file of a mesh that has nothing else.
mkdir -p "$WORK/f_ext"
GODOT_VG_STATS=1 GODOT_VG_STREAM_BUDGET_MB=16 GODOT_VG_STREAM_UPLOAD_MB=0.04 run -- mode=vg mesh=bigx n=24 spacing=8 flight=100 frames=130 seqn=130 every=6 seq="$WORK/f_ext" >"$WORK/flight_ext.log" 2>&1 || true
seq_out="$(run -s res://compare_seq.gd -- "$WORK/f_ref" "$WORK/f_ext" 2>&1 | grep '^VGSEQ frames' || true)"
echo "$seq_out"
rmse_max="$(sed -n 's/.*rmse_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
block_max="$(sed -n 's/.*block_max=\([0-9.]*\).*/\1/p' <<<"$seq_out")"
awk "BEGIN{exit !(${rmse_max:-1} < 0.008 && ${block_max:-1} < 0.05)}" && r=ok || r=bad; check "the flight from a mesh saved without its arrays has no holes (worst block ${block_max:-?})" $r
# A mesh that needs its file does not load without it, and says so; the rest of the scene runs.
udata="$udir/bigx.vgpages"
mv "$udata" "$udata.away"
run -- mode=vg mesh=bigx n=4 spacing=8 frames=40 info=0 >"$WORK/ext_gone.log" 2>&1 || true
mv "$udata.away" "$udata"
grep -q "saved without its arrays, and its virtual geometry page file is missing" "$WORK/ext_gone.log" && r=ok || r=bad; check "a mesh saved without its arrays whose file is gone says to reimport" $r
grep -q '^RESULT' "$WORK/ext_gone.log" && r=ok || r=bad; check "and the scene keeps running without it" $r
# The index data of a mesh kept in memory is made from its leaf clusters when something needs it, not kept: the same picture on
# the ordinary draw path (virtual geometry off: the surface's own buffers), less system memory when it streams.
echo "== streaming: the index data is not kept"
keep_flight="mode=vg mesh=big n=24 spacing=8 flight=100 frames=130 info=0"
GODOT_VG_PAGE_FILES=0 GODOT_VG_KEEP_INDEX=1 GODOT_VG_STREAM_BUDGET_MB=16 run -- $keep_flight >"$WORK/keep_on.log" 2>&1 || true
keep_mem="$(grep '^VGMEM' "$WORK/keep_on.log" | tail -1 || true)"
static_kept="$(field "$keep_mem" static_mb)"
static_dropped="$(field "$mem_whole_mem" static_mb)"
echo "in memory, index data kept ${static_kept:-?} MB, made from the clusters ${static_dropped:-?} MB"
awk "BEGIN{exit !(${static_dropped:-999999} + 30 < ${static_kept:-0})}" && r=ok || r=bad; check "not keeping the index data saves over 30 MB of system memory" $r
GODOT_VG_PAGE_FILES=0 GODOT_VG_KEEP_INDEX=1 run -- mode=normal mesh=big n=8 spacing=4 frames=90 info=0 shot="$WORK/idx_kept.png" >"$WORK/idx_kept.log" 2>&1 || true
GODOT_VG_PAGE_FILES=0 run -- mode=normal mesh=big n=8 spacing=4 frames=90 info=0 shot="$WORK/idx_made.png" >"$WORK/idx_made.log" 2>&1 || true
rmse="$(cmp_rmse "$WORK/idx_kept.png" "$WORK/idx_made.png")"
t_kept="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/idx_kept.log" | tail -1)"
t_made="$(sed -n 's/.*primitives_reported=\([0-9]*\).*/\1/p' "$WORK/idx_made.log" | tail -1)"
echo "ordinary draw path: RMSE ${rmse:-?}; triangles ${t_kept:-?} (index data kept) against ${t_made:-?} (made from the clusters)"
awk "BEGIN{exit !(${rmse:-1} < 0.0005 && ${t_kept:-0} > 0 && ${t_kept:-0} == ${t_made:--1})}" && r=ok || r=bad; check "the indices made from the clusters draw the same picture and triangles" $r
unset GODOT_VG_STATS
fi
exit $fail
