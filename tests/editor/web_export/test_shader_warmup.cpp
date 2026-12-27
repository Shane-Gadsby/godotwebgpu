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
#include "drivers/gles3/shaders/canvas.glsl.gen.h"
#include "drivers/gles3/shaders/scene.glsl.gen.h"
#include "servers/rendering/rendering_server_enums.h"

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

TEST_CASE("[WebExport][ShaderWarmup] A mark of the first frames survives a merge, and \"wait for all\" marks everything") {
	Array scenes;
	Dictionary first = version("SceneShaderGLES3", "aaa", { 0, 95, 0, 7 });
	first["start"] = PackedByteArray({ 0, 1 });
	scenes.push_back(first);
	Array played;
	Dictionary second = version("SceneShaderGLES3", "aaa", { 0, 95 });
	second["start"] = PackedByteArray({ 1 });
	played.push_back(second);
	played.push_back(version("SkyShaderGLES3", "ccc", { 0, 2 })); // No marks: a list made before there were any.

	Vector<PackedByteArray> lists;
	lists.push_back(ShaderWarmupGLES3::make_list(scenes));
	lists.push_back(ShaderWarmupGLES3::make_list(played));
	const PackedByteArray merged = ShaderWarmupGLES3::merge_lists(lists);
	CHECK(ShaderWarmupGLES3::count_programs(merged) == 3);
	CHECK(ShaderWarmupGLES3::count_start_programs(merged) == 2);
	CHECK(ShaderWarmupGLES3::count_start_programs(ShaderWarmupGLES3::merge_lists(lists, true)) == 3);
}

TEST_CASE("[WebExport][ShaderWarmup] A listed program is adjusted to the device that replays it") {
	ShaderWarmupGLES3::DeviceTraits phone;
	phone.depth_prepass = false;
	phone.float_textures = false;
	phone.positional_shadow_quality = RSE::SHADOW_QUALITY_HARD;
	phone.directional_shadow_quality = RSE::SHADOW_QUALITY_SOFT_HIGH;

	uint64_t canvas = CanvasShaderGLES3::DISABLE_LIGHTING;
	CHECK(ShaderWarmupGLES3::filter_program("CanvasShaderGLES3", CanvasShaderGLES3::MODE_DEFAULT, canvas, phone));
	CHECK(canvas == (CanvasShaderGLES3::DISABLE_LIGHTING | CanvasShaderGLES3::USE_RGBA_SHADOWS));
	CHECK(ShaderWarmupGLES3::filter_program("CanvasShaderGLES3", CanvasShaderGLES3::MODE_DEFAULT, canvas, ShaderWarmupGLES3::DeviceTraits()));
	CHECK(canvas == CanvasShaderGLES3::DISABLE_LIGHTING);

	// The depth pre-pass goes where there is none; shadow casting stays.
	uint64_t depth = SceneShaderGLES3::DISABLE_FOG;
	CHECK_FALSE(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_DEPTH, depth, phone));
	CHECK_FALSE(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_DEPTH_INSTANCING, depth, phone));
	CHECK(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_DEPTH, depth, ShaderWarmupGLES3::DeviceTraits()));
	uint64_t shadow = SceneShaderGLES3::RENDER_SHADOWS;
	CHECK(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_DEPTH, shadow, phone));

	// The shadow filter is this device's: omni and spot by the positional setting, the sun by the directional one.
	uint64_t omni = SceneShaderGLES3::USE_ADDITIVE_LIGHTING | SceneShaderGLES3::ADDITIVE_OMNI | SceneShaderGLES3::SHADOW_MODE_PCF_9;
	CHECK(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_COLOR, omni, phone));
	CHECK(omni == (SceneShaderGLES3::USE_ADDITIVE_LIGHTING | SceneShaderGLES3::ADDITIVE_OMNI));
	uint64_t sun = SceneShaderGLES3::USE_ADDITIVE_LIGHTING | SceneShaderGLES3::SUN_SHADOW_PCF_4;
	CHECK(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_COLOR, sun, phone));
	CHECK(sun == (SceneShaderGLES3::USE_ADDITIVE_LIGHTING | SceneShaderGLES3::SUN_SHADOW_PCF_9));
	// A base pass with a shadowed lamp and a shadowed sun takes each from its own setting.
	uint64_t both = SceneShaderGLES3::BASE_OMNI_SHADOWS_1 | SceneShaderGLES3::SHADOW_MODE_PCF_4 | SceneShaderGLES3::BASE_SHADOW_SUN | SceneShaderGLES3::SUN_SHADOW_PCF_4;
	CHECK(ShaderWarmupGLES3::filter_program("SceneShaderGLES3", SceneShaderGLES3::MODE_COLOR, both, phone));
	CHECK(both == (SceneShaderGLES3::BASE_OMNI_SHADOWS_1 | SceneShaderGLES3::BASE_SHADOW_SUN | SceneShaderGLES3::SUN_SHADOW_PCF_9));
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

TEST_CASE("[WebExport][ShaderWarmup] The remembered programs are read back only for the engine and project they were written for") {
	Array versions;
	versions.push_back(version("SceneShaderGLES3", "aaa", { 0, 95, 2, 7 }));
	const PackedByteArray list = ShaderWarmupGLES3::make_list(versions);
	PackedByteArray file = ShaderWarmupGLES3::encode_memory("engine and project", list);
	CHECK(ShaderWarmupGLES3::count_programs(ShaderWarmupGLES3::decode_memory("engine and project", file)) == 2);
	CHECK(ShaderWarmupGLES3::decode_memory("engine and projecT", file).is_empty());
	CHECK(ShaderWarmupGLES3::decode_memory("another key", file).is_empty());
	CHECK(ShaderWarmupGLES3::decode_memory("engine and project", PackedByteArray()).is_empty());
	CHECK(ShaderWarmupGLES3::decode_memory("engine and project", file.slice(0, 8)).is_empty());
	// Cut short, the list in it is not one.
	CHECK(ShaderWarmupGLES3::count_programs(ShaderWarmupGLES3::decode_memory("engine and project", file.slice(0, file.size() - 5))) == 0);
	// Larger than anything this writes: not read.
	file.resize(file.size() + ShaderWarmupGLES3::MEMORY_MAX_BYTES);
	CHECK(ShaderWarmupGLES3::decode_memory("engine and project", file).is_empty());
}

TEST_CASE("[WebExport][ShaderWarmup] The remembered programs are capped, the oldest going first") {
	Array versions;
	versions.push_back(version("SceneShaderGLES3", "old", { 0, 1, 0, 2 }));
	versions.push_back(version("SceneShaderGLES3", "middle", { 0, 3 }));
	versions.push_back(version("SceneShaderGLES3", "new", { 0, 4, 0, 5 }));
	const PackedByteArray list = ShaderWarmupGLES3::make_list(versions);
	CHECK(ShaderWarmupGLES3::count_programs(ShaderWarmupGLES3::cap_list(list, 5, 1 << 20)) == 5);
	const Array capped = ShaderWarmupGLES3::read_list(ShaderWarmupGLES3::cap_list(list, 4, 1 << 20));
	REQUIRE(capped.size() == 2);
	CHECK(String(Dictionary(capped[0])["key"]) == "middle");
	CHECK(String(Dictionary(capped[1])["key"]) == "new");
	const PackedByteArray small = ShaderWarmupGLES3::cap_list(list, 100, list.size() - 1);
	CHECK(small.size() < list.size());
	CHECK(String(Dictionary(ShaderWarmupGLES3::read_list(small)[0])["key"]) != "old");
	CHECK(ShaderWarmupGLES3::cap_list(list, 100, 4).is_empty());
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
