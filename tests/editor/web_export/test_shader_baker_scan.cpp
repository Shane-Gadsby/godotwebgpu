/**************************************************************************/
/*  test_shader_baker_scan.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shader_baker_scan)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "editor/export/shader_baker/shader_baker_export_plugin.h"
#include "tests/test_utils.h"

// WebGPU fork: the shader baker's project scan tells a project that never draws 3D from one that might (board task 791), so a
// 2D game's scene shaders go to the lazily loaded extras and not into the startup pack.
namespace TestShaderBakerScan {

static Vector<uint8_t> bytes_of(const String &p_text) {
	const CharString utf8 = p_text.utf8();
	Vector<uint8_t> bytes;
	bytes.resize(utf8.length());
	memcpy(bytes.ptrw(), utf8.get_data(), utf8.length());
	return bytes;
}

static void write_file(const String &p_dir, const String &p_name, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_dir);
	Ref<FileAccess> f = FileAccess::open(p_dir.path_join(p_name), FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static ShaderBakerProjectScan scan_dir(const String &p_dir) {
	ShaderBakerProjectScan scan;
	shader_baker_scan_dir(p_dir, scan);
	return scan;
}

TEST_CASE("[EditorTools][ShaderBaker] A class ending in 3D, or a 3D API, is a sign of 3D") {
	CHECK(shader_baker_find_3d_marker(bytes_of("extends Node3D\n"), "#") == "Node3D");
	CHECK(shader_baker_find_3d_marker(bytes_of("[node name=\"A\" type=\"MeshInstance3D\"]\n"), nullptr) == "MeshInstance3D");
	CHECK(shader_baker_find_3d_marker(bytes_of("[gd_resource type=\"StandardMaterial3D\"]"), nullptr) == "StandardMaterial3D");
	CHECK(shader_baker_find_3d_marker(bytes_of("var v := HtmlView3D.new()"), "#") == "HtmlView3D");
	CHECK_FALSE(shader_baker_find_3d_marker(bytes_of("shader_type spatial;\n"), "//").is_empty());
	CHECK_FALSE(shader_baker_find_3d_marker(bytes_of("RenderingServer.instance_create()\n"), "#").is_empty());
	CHECK_FALSE(shader_baker_find_3d_marker(bytes_of("get_viewport().world_3d = w\n"), "#").is_empty());
}

TEST_CASE("[EditorTools][ShaderBaker] Words that only look like 3D are not a sign of 3D") {
	// A comment that talks about a Node3D, a constant of the 3D scaling modes, a Vector3 and a canvas shader.
	CHECK(shader_baker_find_3d_marker(bytes_of("## anchor_speaker takes a Node3D too\n  # or a Camera3D\nvar x := 1\n"), "#").is_empty());
	CHECK(shader_baker_find_3d_marker(bytes_of("// a Node3D\nshader_type canvas_item;\n"), "//").is_empty());
	CHECK(shader_baker_find_3d_marker(bytes_of("var m = Viewport.SCALING_3D_MODE_BILINEAR\nvar v := Vector3(1, 2, 3)\n"), "#").is_empty());
	CHECK(shader_baker_find_3d_marker(bytes_of("viewport.scaling_3d_mode = 0"), "#").is_empty());
}

TEST_CASE("[EditorTools][ShaderBaker] A folder scan tells a 2D project from a 3D one") {
	const String base = TestUtils::get_temp_path("shader_baker_scan");

	const String ui = base.path_join("ui");
	write_file(ui, "main.tscn", "[gd_scene format=3]\n[node name=\"Main\" type=\"Control\"]\n");
	write_file(ui, "main.gd", "extends Control\n## Takes a Node3D too.\nvar taa := true\n");
	write_file(ui, "shader.gdshader", "shader_type canvas_item;\n");
	const ShaderBakerProjectScan scan_2d = scan_dir(ui);
	CHECK(scan_2d.uses_3d_reason.is_empty());
	// The scan still finds what the advanced group needs, in the same walk.
	ShaderBakerProjectScan scan_taa;
	write_file(ui, "settings.gd", "extends Node\nfunc f(v: Viewport):\n\tv.use_taa = true\n");
	shader_baker_scan_dir(ui, scan_taa);
	CHECK(scan_taa.uses_3d_reason.is_empty());
	CHECK_FALSE(scan_taa.advanced_reason.is_empty());

	const String scene = base.path_join("scene");
	write_file(scene, "world.tscn", "[gd_scene format=3]\n[node name=\"World\" type=\"Node3D\"]\n");
	CHECK_FALSE(scan_dir(scene).uses_3d_reason.is_empty());

	const String asset = base.path_join("asset");
	write_file(asset, "ship.glb", "glTF");
	CHECK_FALSE(scan_dir(asset).uses_3d_reason.is_empty());

	const String native = base.path_join("native");
	write_file(native, "thing.gdextension", "[configuration]\n");
	CHECK_FALSE(scan_dir(native).uses_3d_reason.is_empty());

	// A 3D scene deep in a subfolder is found, a hidden folder and a .gdignore'd one are not looked in.
	const String deep = base.path_join("deep");
	write_file(deep.path_join("a/b"), "w.tscn", "type=\"Camera3D\"");
	CHECK_FALSE(scan_dir(deep).uses_3d_reason.is_empty());
	const String ignored = base.path_join("ignored");
	write_file(ignored.path_join("skip"), "w.tscn", "type=\"Camera3D\"");
	write_file(ignored.path_join("skip"), ".gdignore", "");
	write_file(ignored.path_join(".hidden"), "w.tscn", "type=\"Camera3D\"");
	CHECK(scan_dir(ignored).uses_3d_reason.is_empty());
}

} // namespace TestShaderBakerScan

#endif // TOOLS_ENABLED
