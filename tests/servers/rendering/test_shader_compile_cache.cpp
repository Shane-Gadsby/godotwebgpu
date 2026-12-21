/**************************************************************************/
/*  test_shader_compile_cache.cpp                                         */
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

TEST_FORCE_LINK(test_shader_compile_cache)

#include "core/io/file_access.h"
#include "core/variant/variant_utility.h"
#include "servers/rendering/shader_compile_cache.h"
#include "servers/rendering/shader_toolchain.h"
#include "tests/test_utils.h"

namespace TestShaderCompileCache {

// A canvas shader with a bit of everything the results hold: a texture with a filter, repeat and hint, a colour with a default, a
// range with a hint and a group, an array with defaults and a screen texture.
static const char *SHADER = R"(
shader_type canvas_item;
render_mode blend_add;

group_uniforms look;
uniform vec4 tint : source_color = vec4(0.25, 0.5, 0.75, 1.0);
uniform float strength : hint_range(0.0, 4.0, 0.5) = 2.0;
group_uniforms;
uniform int steps = 3;
uniform int mode : hint_enum("Fill", "Border") = 1;
uniform bool on = true;
uniform vec2 pair[2];
uniform sampler2D atlas : filter_nearest, repeat_disable, source_color;
uniform sampler2D screen : hint_screen_texture, repeat_enable;

varying flat vec2 v_pos;

void vertex() {
	v_pos = VERTEX;
}

void fragment() {
	vec4 c = texture(atlas, UV) * tint * strength;
	c.rgb += texture(screen, SCREEN_UV).rgb * float(steps) * (on ? 1.0 : 0.0) + vec3(v_pos.x * pair[1].y);
	COLOR = c * COLOR + vec4(sin(TIME));
}
)";

struct Compiled {
	ShaderCompiler::GeneratedCode code;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	bool compiled = false;
};

static Compiled compile(const String &p_shader) {
	ShaderCompiler compiler;
	ShaderCompiler::DefaultIdentifierActions defaults;
	defaults.renames["VERTEX"] = "vertex";
	defaults.renames["UV"] = "uv";
	defaults.renames["COLOR"] = "color";
	defaults.renames["SCREEN_UV"] = "screen_uv";
	defaults.renames["TIME"] = "canvas_data.time";
	defaults.base_uniform_string = "material.";
	defaults.base_varying_index = 4;
	defaults.default_filter = ShaderLanguage::FILTER_LINEAR;
	defaults.default_repeat = ShaderLanguage::REPEAT_DISABLE;
	defaults.render_mode_defines["blend_add"] = "#define MODE_BLEND_ADD\n";
	defaults.usage_defines["SCREEN_UV"] = "#define SCREEN_UV_USED\n";
	compiler.initialize(defaults);

	Compiled out;
	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.render_mode_flags["blend_add"] = &out.compiled;
	actions.usage_flag_pointers["TIME"] = &out.code.uses_fragment_time;
	actions.uniforms = &out.uniforms;
	out.compiled = compiler.compile(RSE::SHADER_CANVAS_ITEM, p_shader, &actions, "", out.code) == OK;
	return out;
}

static void check_same_code(const ShaderCompiler::GeneratedCode &p_a, const ShaderCompiler::GeneratedCode &p_b) {
	CHECK_EQ(p_a.defines, p_b.defines);
	REQUIRE_EQ(p_a.texture_uniforms.size(), p_b.texture_uniforms.size());
	for (int i = 0; i < p_a.texture_uniforms.size(); i++) {
		const ShaderCompiler::GeneratedCode::Texture &a = p_a.texture_uniforms[i], &b = p_b.texture_uniforms[i];
		CHECK_EQ(a.name, b.name);
		CHECK_EQ(a.type, b.type);
		CHECK_EQ(a.hint, b.hint);
		CHECK_EQ(a.use_color, b.use_color);
		CHECK_EQ(a.filter, b.filter);
		CHECK_EQ(a.repeat, b.repeat);
		CHECK_EQ(a.global, b.global);
		CHECK_EQ(a.array_size, b.array_size);
	}
	CHECK_EQ(p_a.uniform_offsets, p_b.uniform_offsets);
	CHECK_EQ(p_a.uniform_total_size, p_b.uniform_total_size);
	CHECK_EQ(p_a.uniforms, p_b.uniforms);
	for (int i = 0; i < ShaderCompiler::STAGE_MAX; i++) {
		CHECK_EQ(p_a.stage_globals[i], p_b.stage_globals[i]);
	}
	CHECK_EQ(p_a.code.size(), p_b.code.size());
	for (const KeyValue<String, String> &kv : p_a.code) {
		REQUIRE(p_b.code.has(kv.key));
		CHECK_EQ(kv.value, p_b.code[kv.key]);
	}
	CHECK_EQ(p_a.uses_global_textures, p_b.uses_global_textures);
	CHECK_EQ(p_a.uses_fragment_time, p_b.uses_fragment_time);
	CHECK_EQ(p_a.uses_vertex_time, p_b.uses_vertex_time);
	CHECK_EQ(p_a.uses_screen_texture_mipmaps, p_b.uses_screen_texture_mipmaps);
	CHECK_EQ(p_a.uses_screen_texture, p_b.uses_screen_texture);
	CHECK_EQ(p_a.uses_depth_texture, p_b.uses_depth_texture);
	CHECK_EQ(p_a.uses_normal_roughness_texture, p_b.uses_normal_roughness_texture);
}

static void check_same_uniforms(const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_a, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_b) {
	REQUIRE_EQ(p_a.size(), p_b.size());
	// The order too: what lists the uniforms in the inspector starts from it.
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform>::ConstIterator ia = p_a.begin(), ib = p_b.begin();
	for (; ia != p_a.end(); ++ia, ++ib) {
		const ShaderLanguage::ShaderNode::Uniform &a = ia->value, &b = ib->value;
		CHECK_EQ(ia->key, ib->key);
		CHECK_EQ(a.order, b.order);
		CHECK_EQ(a.prop_order, b.prop_order);
		CHECK_EQ(a.texture_order, b.texture_order);
		CHECK_EQ(a.texture_binding, b.texture_binding);
		CHECK_EQ(a.type, b.type);
		CHECK_EQ(a.precision, b.precision);
		CHECK_EQ(a.array_size, b.array_size);
		REQUIRE_EQ(a.default_value.size(), b.default_value.size());
		for (int i = 0; i < a.default_value.size(); i++) {
			CHECK_EQ(a.default_value[i].uint, b.default_value[i].uint);
		}
		CHECK_EQ(a.scope, b.scope);
		CHECK_EQ(a.hint, b.hint);
		CHECK_EQ(a.use_color, b.use_color);
		CHECK_EQ(a.filter, b.filter);
		CHECK_EQ(a.repeat, b.repeat);
		for (int i = 0; i < 3; i++) {
			CHECK_EQ(a.hint_range[i], b.hint_range[i]);
		}
		CHECK_EQ(a.hint_enum_names, b.hint_enum_names);
		CHECK_EQ(a.property_usage, b.property_usage);
		CHECK_EQ(a.instance_index, b.instance_index);
		CHECK_EQ(a.group, b.group);
	}
}

TEST_CASE("[Servers][ShaderCompileCache] A compile's results come back as they went in") {
	const Compiled first = compile(SHADER);
	REQUIRE(first.compiled);
	// The shader really has what the test is about.
	CHECK_GT(first.uniforms.size(), 5);
	CHECK_GT(first.code.texture_uniforms.size(), 0);
	CHECK_GT(first.code.uniform_total_size, 0);
	CHECK_FALSE(first.code.code.is_empty());

	Dictionary extra;
	extra["blend_mode"] = 3;
	extra["uses_time"] = true;
	const PackedByteArray bytes = ShaderCompileCache::encode(first.code, first.uniforms, extra);

	ShaderCompiler::GeneratedCode code;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	Dictionary back;
	REQUIRE(ShaderCompileCache::decode(bytes, code, uniforms, back));
	check_same_code(first.code, code);
	check_same_uniforms(first.uniforms, uniforms);
	CHECK_EQ(int(back["blend_mode"]), 3);
	CHECK_EQ(bool(back["uses_time"]), true);
}

TEST_CASE("[Servers][ShaderCompileCache] Damaged bytes decode to nothing") {
	ShaderCompiler::GeneratedCode code;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	Dictionary extra;
	ERR_PRINT_OFF; // the variant decoder reports the junk
	CHECK_FALSE(ShaderCompileCache::decode(PackedByteArray(), code, uniforms, extra));
	PackedByteArray junk;
	junk.push_back(1);
	junk.push_back(2);
	CHECK_FALSE(ShaderCompileCache::decode(junk, code, uniforms, extra));
	ERR_PRINT_ON;
	Dictionary wrong;
	wrong["gen"] = Dictionary();
	CHECK_FALSE(ShaderCompileCache::decode(VariantUtilityFunctions::var_to_bytes(wrong), code, uniforms, extra));
}

TEST_CASE("[Servers][ShaderCompileCache] What depends on the project is not cached") {
	const Compiled plain = compile(SHADER);
	REQUIRE(plain.compiled);
	CHECK(ShaderCompileCache::is_cacheable(SHADER, plain.code, plain.uniforms));
	CHECK_FALSE(ShaderCompileCache::is_cacheable(String(SHADER) + "\n#include \"res://x.gdshaderinc\"\n", plain.code, plain.uniforms));
	ShaderCompiler::GeneratedCode global = plain.code;
	global.uses_global_textures = true;
	CHECK_FALSE(ShaderCompileCache::is_cacheable(SHADER, global, plain.uniforms));
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> instance;
	instance = plain.uniforms;
	instance.begin()->value.scope = ShaderLanguage::ShaderNode::Uniform::SCOPE_INSTANCE;
	CHECK_FALSE(ShaderCompileCache::is_cacheable(SHADER, plain.code, instance));
}

TEST_CASE("[Servers][ShaderCompileCache] A recorded shader is found in the file, and only by its own text") {
	const String path = TestUtils::get_temp_path("shader_compile_cache.bin");
	const Compiled first = compile(SHADER);
	REQUIRE(first.compiled);
	const PackedByteArray bytes = ShaderCompileCache::encode(first.code, first.uniforms, Dictionary());

	CHECK_FALSE(ShaderCompileCache::is_recording());
	ShaderCompileCache::record(SHADER, bytes); // not recording: dropped
	ShaderCompileCache::begin_recording();
	CHECK(ShaderCompileCache::is_recording());
	ShaderCompileCache::record(SHADER, bytes);
	const PackedByteArray file = ShaderCompileCache::end_recording();
	CHECK_FALSE(ShaderCompileCache::is_recording());

	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer(file);
	}
	ShaderCompileCache::reset(path);
	PackedByteArray found;
	CHECK(ShaderCompileCache::find(SHADER, found));
	CHECK_EQ(found, bytes);
	CHECK_FALSE(ShaderCompileCache::find(String(SHADER) + " ", found));

	// A file made by another toolchain is not read.
	Dictionary other = VariantUtilityFunctions::bytes_to_var(file);
	other["toolchain"] = String(GODOT_SHADER_TOOLCHAIN_ID) + "x";
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		f->store_buffer(VariantUtilityFunctions::var_to_bytes(other));
	}
	ShaderCompileCache::reset(path);
	CHECK_FALSE(ShaderCompileCache::find(SHADER, found));

	// And no file is a miss, not an error.
	ShaderCompileCache::reset(TestUtils::get_temp_path("shader_compile_cache_missing.bin"));
	CHECK_FALSE(ShaderCompileCache::find(SHADER, found));
	ShaderCompileCache::reset();
}

} // namespace TestShaderCompileCache
