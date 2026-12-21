/**************************************************************************/
/*  shader_compile_cache.cpp                                              */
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

#include "shader_compile_cache.h"

#include "core/io/file_access.h"
#include "core/os/mutex.h"
#include "core/variant/variant_utility.h"
#include "servers/rendering/shader_toolchain.h"

namespace {

Mutex cache_mutex;
bool file_read = false;
String file_path = ShaderCompileCache::FILE_PATH;
HashMap<String, PackedByteArray> file_entries;
bool recording = false;
HashMap<String, PackedByteArray> recorded_entries;

// The flags of a GeneratedCode, one bit each, in this order.
enum GenFlag {
	FLAG_GLOBAL_TEXTURES,
	FLAG_FRAGMENT_TIME,
	FLAG_VERTEX_TIME,
	FLAG_SCREEN_TEXTURE_MIPMAPS,
	FLAG_SCREEN_TEXTURE,
	FLAG_DEPTH_TEXTURE,
	FLAG_NORMAL_ROUGHNESS_TEXTURE,
};

const int UNIFORM_FIELDS = 19;

Array uniform_to_array(const StringName &p_name, const ShaderLanguage::ShaderNode::Uniform &p_uniform) {
	PackedByteArray defaults;
	defaults.resize(p_uniform.default_value.size() * sizeof(ShaderLanguage::Scalar));
	if (!defaults.is_empty()) {
		memcpy(defaults.ptrw(), p_uniform.default_value.ptr(), defaults.size());
	}
	PackedFloat32Array range;
	for (int i = 0; i < 3; i++) {
		range.push_back(p_uniform.hint_range[i]);
	}
	Array a;
	a.push_back(p_name);
	a.push_back(p_uniform.order);
	a.push_back(p_uniform.prop_order);
	a.push_back(p_uniform.texture_order);
	a.push_back(p_uniform.texture_binding);
	a.push_back(int(p_uniform.type));
	a.push_back(int(p_uniform.precision));
	a.push_back(p_uniform.array_size);
	a.push_back(defaults);
	a.push_back(int(p_uniform.scope));
	a.push_back(int(p_uniform.hint));
	a.push_back(p_uniform.use_color);
	a.push_back(int(p_uniform.filter));
	a.push_back(int(p_uniform.repeat));
	a.push_back(range);
	a.push_back(p_uniform.hint_enum_names);
	a.push_back(int64_t(p_uniform.property_usage));
	a.push_back(p_uniform.instance_index);
	a.push_back(p_uniform.group);
	return a;
}

bool uniform_from_array(const Array &p_array, StringName &r_name, ShaderLanguage::ShaderNode::Uniform &r_uniform) {
	if (p_array.size() != UNIFORM_FIELDS) {
		return false;
	}
	const PackedByteArray defaults = p_array[8];
	const PackedFloat32Array range = p_array[14];
	if (defaults.size() % sizeof(ShaderLanguage::Scalar) != 0 || range.size() != 3) {
		return false;
	}
	r_name = p_array[0];
	r_uniform.order = p_array[1];
	r_uniform.prop_order = p_array[2];
	r_uniform.texture_order = p_array[3];
	r_uniform.texture_binding = p_array[4];
	r_uniform.type = ShaderLanguage::DataType(int(p_array[5]));
	r_uniform.precision = ShaderLanguage::DataPrecision(int(p_array[6]));
	r_uniform.array_size = p_array[7];
	r_uniform.default_value.resize(defaults.size() / sizeof(ShaderLanguage::Scalar));
	if (!defaults.is_empty()) {
		memcpy(r_uniform.default_value.ptrw(), defaults.ptr(), defaults.size());
	}
	r_uniform.scope = ShaderLanguage::ShaderNode::Uniform::Scope(int(p_array[9]));
	r_uniform.hint = ShaderLanguage::ShaderNode::Uniform::Hint(int(p_array[10]));
	r_uniform.use_color = p_array[11];
	r_uniform.filter = ShaderLanguage::TextureFilter(int(p_array[12]));
	r_uniform.repeat = ShaderLanguage::TextureRepeat(int(p_array[13]));
	for (int i = 0; i < 3; i++) {
		r_uniform.hint_range[i] = range[i];
	}
	r_uniform.hint_enum_names = p_array[15];
	r_uniform.property_usage = uint32_t(int64_t(p_array[16]));
	r_uniform.instance_index = p_array[17];
	r_uniform.group = p_array[18];
	return true;
}

} // namespace

PackedByteArray ShaderCompileCache::encode(const ShaderCompiler::GeneratedCode &p_code, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms, const Dictionary &p_extra) {
	Dictionary gen;
	PackedStringArray defines;
	for (const String &define : p_code.defines) {
		defines.push_back(define);
	}
	gen["defines"] = defines;

	Array textures;
	for (const ShaderCompiler::GeneratedCode::Texture &t : p_code.texture_uniforms) {
		Array a;
		a.push_back(t.name);
		a.push_back(int(t.type));
		a.push_back(int(t.hint));
		a.push_back(t.use_color);
		a.push_back(int(t.filter));
		a.push_back(int(t.repeat));
		a.push_back(t.global);
		a.push_back(t.array_size);
		textures.push_back(a);
	}
	gen["textures"] = textures;

	PackedInt32Array offsets;
	for (const uint32_t offset : p_code.uniform_offsets) {
		offsets.push_back(int32_t(offset));
	}
	gen["offsets"] = offsets;
	gen["total"] = int64_t(p_code.uniform_total_size);
	gen["uniforms"] = p_code.uniforms;

	Array globals;
	for (int i = 0; i < ShaderCompiler::STAGE_MAX; i++) {
		globals.push_back(p_code.stage_globals[i]);
	}
	gen["globals"] = globals;

	Dictionary code;
	for (const KeyValue<String, String> &kv : p_code.code) {
		code[kv.key] = kv.value;
	}
	gen["code"] = code;

	int flags = 0;
	flags |= int(p_code.uses_global_textures) << FLAG_GLOBAL_TEXTURES;
	flags |= int(p_code.uses_fragment_time) << FLAG_FRAGMENT_TIME;
	flags |= int(p_code.uses_vertex_time) << FLAG_VERTEX_TIME;
	flags |= int(p_code.uses_screen_texture_mipmaps) << FLAG_SCREEN_TEXTURE_MIPMAPS;
	flags |= int(p_code.uses_screen_texture) << FLAG_SCREEN_TEXTURE;
	flags |= int(p_code.uses_depth_texture) << FLAG_DEPTH_TEXTURE;
	flags |= int(p_code.uses_normal_roughness_texture) << FLAG_NORMAL_ROUGHNESS_TEXTURE;
	gen["flags"] = flags;

	Array uniforms;
	for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &kv : p_uniforms) {
		uniforms.push_back(uniform_to_array(kv.key, kv.value));
	}

	Dictionary all;
	all["gen"] = gen;
	all["uniforms"] = uniforms;
	all["extra"] = p_extra;
	return VariantUtilityFunctions::var_to_bytes(all);
}

bool ShaderCompileCache::decode(const PackedByteArray &p_bytes, ShaderCompiler::GeneratedCode &r_code, HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &r_uniforms, Dictionary &r_extra) {
	const Variant parsed = VariantUtilityFunctions::bytes_to_var(p_bytes);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary all = parsed;
	if (!all.has("gen") || !all.has("uniforms") || !all.has("extra")) {
		return false;
	}
	const Dictionary gen = all["gen"];
	const Array globals = gen.get("globals", Array());
	const Array textures = gen.get("textures", Array());
	const PackedStringArray defines = gen.get("defines", PackedStringArray());
	const PackedInt32Array offsets = gen.get("offsets", PackedInt32Array());
	const Dictionary code = gen.get("code", Dictionary());
	if (globals.size() != ShaderCompiler::STAGE_MAX || !gen.has("flags") || !gen.has("total") || !gen.has("uniforms")) {
		return false;
	}

	ShaderCompiler::GeneratedCode out;
	for (const String &define : defines) {
		out.defines.push_back(define);
	}
	for (const Variant &entry : textures) {
		const Array a = entry;
		if (a.size() != 8) {
			return false;
		}
		ShaderCompiler::GeneratedCode::Texture t;
		t.name = a[0];
		t.type = ShaderLanguage::DataType(int(a[1]));
		t.hint = ShaderLanguage::ShaderNode::Uniform::Hint(int(a[2]));
		t.use_color = a[3];
		t.filter = ShaderLanguage::TextureFilter(int(a[4]));
		t.repeat = ShaderLanguage::TextureRepeat(int(a[5]));
		t.global = a[6];
		t.array_size = a[7];
		out.texture_uniforms.push_back(t);
	}
	for (const int32_t offset : offsets) {
		out.uniform_offsets.push_back(uint32_t(offset));
	}
	out.uniform_total_size = uint32_t(int64_t(gen["total"]));
	out.uniforms = gen["uniforms"];
	for (int i = 0; i < ShaderCompiler::STAGE_MAX; i++) {
		out.stage_globals[i] = globals[i];
	}
	for (const Variant &key : code.get_key_list()) {
		out.code[key] = code[key];
	}
	const int flags = gen["flags"];
	out.uses_global_textures = flags & (1 << FLAG_GLOBAL_TEXTURES);
	out.uses_fragment_time = flags & (1 << FLAG_FRAGMENT_TIME);
	out.uses_vertex_time = flags & (1 << FLAG_VERTEX_TIME);
	out.uses_screen_texture_mipmaps = flags & (1 << FLAG_SCREEN_TEXTURE_MIPMAPS);
	out.uses_screen_texture = flags & (1 << FLAG_SCREEN_TEXTURE);
	out.uses_depth_texture = flags & (1 << FLAG_DEPTH_TEXTURE);
	out.uses_normal_roughness_texture = flags & (1 << FLAG_NORMAL_ROUGHNESS_TEXTURE);

	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	const Array uniform_list = all["uniforms"];
	for (const Variant &entry : uniform_list) {
		StringName name;
		ShaderLanguage::ShaderNode::Uniform uniform;
		if (!uniform_from_array(entry, name, uniform)) {
			return false;
		}
		uniforms.insert(name, uniform);
	}

	r_code = out;
	r_uniforms = uniforms;
	r_extra = all["extra"];
	return true;
}

bool ShaderCompileCache::is_cacheable(const String &p_shader_code, const ShaderCompiler::GeneratedCode &p_code, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms) {
	if (p_code.uses_global_textures || p_shader_code.contains("#include")) {
		return false;
	}
	for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &kv : p_uniforms) {
		if (kv.value.scope != ShaderLanguage::ShaderNode::Uniform::SCOPE_LOCAL) {
			return false;
		}
	}
	return true;
}

bool ShaderCompileCache::find(const String &p_shader_code, PackedByteArray &r_bytes) {
	MutexLock lock(cache_mutex);
	if (!file_read) {
		file_read = true;
		if (FileAccess::exists(file_path)) {
			const Variant parsed = VariantUtilityFunctions::bytes_to_var(FileAccess::get_file_as_bytes(file_path));
			if (parsed.get_type() == Variant::DICTIONARY) {
				const Dictionary file = parsed;
				const Dictionary shaders = file.get("shaders", Dictionary());
				if (String(file.get("toolchain", String())) == String(GODOT_SHADER_TOOLCHAIN_ID)) {
					for (const Variant &key : shaders.get_key_list()) {
						file_entries[key] = shaders[key];
					}
				}
			}
		}
	}
	if (file_entries.is_empty()) {
		return false;
	}
	HashMap<String, PackedByteArray>::Iterator it = file_entries.find(p_shader_code.sha256_text());
	if (!it) {
		return false;
	}
	r_bytes = it->value;
	return true;
}

void ShaderCompileCache::begin_recording() {
	MutexLock lock(cache_mutex);
	recording = true;
	recorded_entries.clear();
}

bool ShaderCompileCache::is_recording() {
	MutexLock lock(cache_mutex);
	return recording;
}

void ShaderCompileCache::record(const String &p_shader_code, const PackedByteArray &p_bytes) {
	MutexLock lock(cache_mutex);
	if (recording) {
		recorded_entries[p_shader_code.sha256_text()] = p_bytes;
	}
}

PackedByteArray ShaderCompileCache::end_recording() {
	MutexLock lock(cache_mutex);
	recording = false;
	Dictionary shaders;
	for (const KeyValue<String, PackedByteArray> &kv : recorded_entries) {
		shaders[kv.key] = kv.value;
	}
	recorded_entries.clear();
	Dictionary file;
	file["toolchain"] = String(GODOT_SHADER_TOOLCHAIN_ID);
	file["shaders"] = shaders;
	return VariantUtilityFunctions::var_to_bytes(file);
}

void ShaderCompileCache::reset(const String &p_file_path) {
	MutexLock lock(cache_mutex);
	file_path = p_file_path;
	file_read = false;
	file_entries.clear();
}
