/**************************************************************************/
/*  test_shader_warmup.cpp                                                */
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

TEST_FORCE_LINK(test_shader_warmup)

#if defined(TOOLS_ENABLED) && defined(GLES3_ENABLED)

#include "drivers/gles3/shader_warmup_gles3.h"

#include "platform/web/export/web_renderer.h"

// WebGPU fork: "Compile shaders while loading" for WebGL 2 exports (board task 382): the list of shader programs a game
// uses, which the export writes into the pack and the WebGL 2 build reads before its first frame.
namespace TestShaderWarmup {

static Dictionary payload(const String &p_code) {
	Dictionary code;
	code["FRAGMENT"] = p_code;
	Dictionary d;
	d["uniforms"] = "uniform float u;";
	d["code"] = code;
	return d;
}

static Dictionary version(const String &p_shader, const String &p_key, const Vector<int64_t> &p_programs) {
	PackedInt64Array programs;
	for (int64_t p : p_programs) {
		programs.push_back(p);
	}
	Dictionary d;
	d["shader"] = p_shader;
	d["key"] = p_key;
	d["payload"] = payload("COLOR = vec4(" + p_key + ");");
	d["programs"] = programs;
	return d;
}

TEST_CASE("[WebExport][ShaderWarmup] A list keeps its shader versions, their code and their programs") {
	Array versions;
	versions.push_back(version("SceneShaderGLES3", "aaa", { 0, 95, 2, 65631, 2, 95 }));
	versions.push_back(version("CanvasShaderGLES3", "bbb", { 1, 0 }));
	const PackedByteArray bytes = ShaderWarmupGLES3::make_list(versions);

	CHECK(ShaderWarmupGLES3::count_programs(bytes) == 4);
	const Array read = ShaderWarmupGLES3::read_list(bytes);
	REQUIRE(read.size() == 2);
	const Dictionary first = read[0];
	CHECK(String(first["shader"]) == "SceneShaderGLES3");
	CHECK(String(first["key"]) == "aaa");
	CHECK(PackedInt64Array(first["programs"]).size() == 6);
	// The code of the version is what lets a program be compiled before the game has loaded the shader.
	const Dictionary code = Dictionary(first["payload"])["code"];
	CHECK(String(code["FRAGMENT"]) == "COLOR = vec4(aaa);");
}

TEST_CASE("[WebExport][ShaderWarmup] A repeated program is listed once") {
	Array versions;
	versions.push_back(version("SceneShaderGLES3", "aaa", { 0, 95, 0, 95, 0, 95 }));
	CHECK(ShaderWarmupGLES3::count_programs(ShaderWarmupGLES3::make_list(versions)) == 1);
}

TEST_CASE("[WebExport][ShaderWarmup] Merging lists joins what a recording of the scenes and a played run saw") {
	Array scenes;
	scenes.push_back(version("SceneShaderGLES3", "aaa", { 0, 95 }));
	Array played;
	played.push_back(version("SceneShaderGLES3", "aaa", { 0, 95, 0, 7 })); // One new program of a version both saw.
	played.push_back(version("SkyShaderGLES3", "ccc", { 0, 2 })); // A version only the run saw.

	Vector<PackedByteArray> lists;
	lists.push_back(ShaderWarmupGLES3::make_list(scenes));
	lists.push_back(ShaderWarmupGLES3::make_list(played));
	const PackedByteArray merged = ShaderWarmupGLES3::merge_lists(lists);

	CHECK(ShaderWarmupGLES3::count_programs(merged) == 3);
	const Array read = ShaderWarmupGLES3::read_list(merged);
	REQUIRE(read.size() == 2);
	CHECK(String(Dictionary(read[0])["shader"]) == "SceneShaderGLES3");
	CHECK(PackedInt64Array(Dictionary(read[0])["programs"]).size() == 4);
	CHECK(String(Dictionary(read[1])["shader"]) == "SkyShaderGLES3");
}

TEST_CASE("[WebExport][ShaderWarmup] Bytes that are not a list hold no programs") {
	PackedByteArray garbage;
	garbage.resize(40);
	garbage.fill(7);
	CHECK(ShaderWarmupGLES3::count_programs(garbage) == 0);
	CHECK(ShaderWarmupGLES3::count_programs(PackedByteArray()) == 0);
	CHECK(ShaderWarmupGLES3::read_list(garbage).is_empty());

	// A list of a newer format, or one cut short, is not read either.
	Array versions;
	versions.push_back(version("SceneShaderGLES3", "aaa", { 0, 95 }));
	PackedByteArray bytes = ShaderWarmupGLES3::make_list(versions);
	PackedByteArray cut = bytes.slice(0, bytes.size() - 5);
	CHECK(ShaderWarmupGLES3::count_programs(cut) == 0);
	bytes.write[4] = 99;
	CHECK(ShaderWarmupGLES3::count_programs(bytes) == 0);

	Vector<PackedByteArray> lists;
	lists.push_back(garbage);
	CHECK(ShaderWarmupGLES3::merge_lists(lists).is_empty());
}

TEST_CASE("[WebExport][ShaderWarmup] Only a WebGL 2 build compiles shaders while loading") {
	// WebGPU bakes its shaders instead, so the option does nothing there, whatever it says.
	CHECK_FALSE(WebRenderer::compiles_shaders_while_loading(WebRenderer::MODE_WEBGPU, true));
	CHECK(WebRenderer::compiles_shaders_while_loading(WebRenderer::MODE_WEBGL2, true));
	// The fallback export carries a WebGL 2 build too, which is the one that compiles.
	CHECK(WebRenderer::compiles_shaders_while_loading(WebRenderer::MODE_WEBGPU_WEBGL2_FALLBACK, true));
	CHECK_FALSE(WebRenderer::compiles_shaders_while_loading(WebRenderer::MODE_WEBGL2, false));
}

} // namespace TestShaderWarmup

#endif // TOOLS_ENABLED && GLES3_ENABLED
