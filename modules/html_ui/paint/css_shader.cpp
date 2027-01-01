/**************************************************************************/
/*  css_shader.cpp                                                        */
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

#include "css_shader.h"

#include "../dom/html_limits.h"
#include "../style/css_values.h"
#include "css_effects.h"
#include "display_list_builder.h"

#include "core/io/resource_loader.h"
#include "core/templates/pair.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"
#ifndef HTML_UI_GDEXTENSION
#include "servers/rendering/shader_language.h"
#include "servers/rendering/shader_preprocessor.h"
#include "servers/rendering/shader_types.h"
#endif

namespace HtmlUI {

namespace {

struct PairFirstComparator {
	bool operator()(const Pair<int, CssShaderUniform> &p_a, const Pair<int, CssShaderUniform> &p_b) const { return p_a.first < p_b.first; }
};

struct Entry {
	CssShader shader;
	String code; // the code the uniforms were read from: a hot reload that changes it reads them again
	bool failed = false; // the shader compiled badly (or is not a canvas_item shader)
	bool unloadable = false; // the file is missing or is not a Shader
};

HashMap<String, Entry> &path_cache() {
	static HashMap<String, Entry> cache;
	return cache;
}

HashMap<uint64_t, Entry> &resource_cache() {
	static HashMap<uint64_t, Entry> cache;
	return cache;
}

void warn(const ResourceGate *p_gate, const String &p_key, const String &p_message) {
	if (p_gate) {
		p_gate->warn_once(p_key, p_message);
		return;
	}
	static HashSet<String> seen;
	if (!seen.has(p_key)) {
		seen.insert(p_key);
		WARN_PRINT(p_message);
	}
}

#ifdef HTML_UI_GDEXTENSION

// The extension cannot reach the engine's shader compiler front end, so the uniforms are read from the property list the engine
// makes of them. It does not say why a shader did not compile (the engine's own error does), and a shader with an #include is
// taken to use TIME, as the included code is not seen.
bool reflect(const Ref<Shader> &p_shader, CssShader &r_out, String &r_error) {
	r_out.uniforms.clear();
	r_out.wants_pointer = false;
	if (p_shader->get_mode() != Shader::MODE_CANVAS_ITEM) {
		r_error = "it is not `shader_type canvas_item;`";
		return false;
	}
	const String code = p_shader->get_code();
	r_out.uses_time = code.contains("#include");
	for (int at = code.find("TIME"); !r_out.uses_time && at >= 0; at = code.find("TIME", at + 4)) {
		const bool before = at > 0 && (is_ascii_alphanumeric_char(code[at - 1]) || code[at - 1] == '_');
		const bool after = at + 4 < code.length() && (is_ascii_alphanumeric_char(code[at + 4]) || code[at + 4] == '_');
		r_out.uses_time = !before && !after;
	}
	const Array uniforms = p_shader->get_shader_uniform_list(false);
	for (int i = 0; i < uniforms.size(); i++) {
		const Dictionary info = uniforms[i];
		const int hint = info["hint"];
		CssShaderUniform u;
		u.name = info["name"];
		u.color = false;
		switch ((int)info["type"]) {
			case Variant::FLOAT:
				u.kind = CssShaderUniform::FLOAT;
				break;
			case Variant::INT:
				u.kind = hint == PROPERTY_HINT_FLAGS ? CssShaderUniform::UNSUPPORTED : CssShaderUniform::INT; // flags: a bvec
				break;
			case Variant::BOOL:
				u.kind = CssShaderUniform::BOOL;
				break;
			case Variant::VECTOR2:
				u.kind = CssShaderUniform::VEC2;
				break;
			case Variant::VECTOR3:
				u.kind = CssShaderUniform::VEC3;
				break;
			case Variant::VECTOR4:
				u.kind = CssShaderUniform::VEC4;
				break;
			case Variant::COLOR: // source_color
				u.kind = hint == PROPERTY_HINT_COLOR_NO_ALPHA ? CssShaderUniform::VEC3 : CssShaderUniform::VEC4;
				u.color = true;
				break;
			case Variant::VECTOR2I:
				u.kind = CssShaderUniform::IVEC2;
				break;
			case Variant::VECTOR3I:
				u.kind = CssShaderUniform::IVEC3;
				break;
			case Variant::VECTOR4I:
				u.kind = CssShaderUniform::IVEC4;
				break;
			case Variant::OBJECT:
				u.kind = String(info["hint_string"]) == "Texture2D" ? CssShaderUniform::TEXTURE : CssShaderUniform::UNSUPPORTED;
				break;
			default:
				u.kind = CssShaderUniform::UNSUPPORTED;
				break;
		}
		if (u.name == StringName("html_pointer") || u.name == StringName("html_hover")) {
			r_out.wants_pointer = true;
		}
		r_out.uniforms.push_back(u);
	}
	return true;
}

#else

ShaderLanguage::DataType global_uniform_type(const StringName &p_name) {
	return (ShaderLanguage::DataType)RenderingServer::global_shader_uniform_type_get_shader_datatype(RenderingServer::get_singleton()->global_shader_parameter_get_type(p_name));
}

CssShaderUniform::Kind kind_of(const ShaderLanguage::ShaderNode::Uniform &p_uniform) {
	if (p_uniform.scope != ShaderLanguage::ShaderNode::Uniform::SCOPE_LOCAL || p_uniform.array_size > 0) {
		return CssShaderUniform::UNSUPPORTED;
	}
	switch (p_uniform.type) {
		case ShaderLanguage::TYPE_FLOAT:
			return CssShaderUniform::FLOAT;
		case ShaderLanguage::TYPE_INT:
		case ShaderLanguage::TYPE_UINT:
			return CssShaderUniform::INT;
		case ShaderLanguage::TYPE_BOOL:
			return CssShaderUniform::BOOL;
		case ShaderLanguage::TYPE_VEC2:
			return CssShaderUniform::VEC2;
		case ShaderLanguage::TYPE_VEC3:
			return CssShaderUniform::VEC3;
		case ShaderLanguage::TYPE_VEC4:
			return CssShaderUniform::VEC4;
		case ShaderLanguage::TYPE_IVEC2:
		case ShaderLanguage::TYPE_UVEC2:
			return CssShaderUniform::IVEC2;
		case ShaderLanguage::TYPE_IVEC3:
		case ShaderLanguage::TYPE_UVEC3:
			return CssShaderUniform::IVEC3;
		case ShaderLanguage::TYPE_IVEC4:
		case ShaderLanguage::TYPE_UVEC4:
			return CssShaderUniform::IVEC4;
		case ShaderLanguage::TYPE_SAMPLER2D:
			switch (p_uniform.hint) {
				case ShaderLanguage::ShaderNode::Uniform::HINT_SCREEN_TEXTURE:
				case ShaderLanguage::ShaderNode::Uniform::HINT_NORMAL_ROUGHNESS_TEXTURE:
				case ShaderLanguage::ShaderNode::Uniform::HINT_DEPTH_TEXTURE:
					return CssShaderUniform::UNSUPPORTED;
				default:
					return CssShaderUniform::TEXTURE;
			}
		default:
			return CssShaderUniform::UNSUPPORTED;
	}
}

// Compiles p_shader the way the engine will and reads its uniforms. False, with the reason, when it is not a canvas_item shader that
// compiles.
bool reflect(const Ref<Shader> &p_shader, CssShader &r_out, String &r_error) {
	r_out.uniforms.clear();
	r_out.wants_pointer = false;
	r_out.uses_time = false;
	String code = p_shader->get_code();
	String preprocessed;
	ShaderPreprocessor preprocessor;
	if (preprocessor.preprocess(code, p_shader->get_path(), preprocessed) != OK) {
		r_error = "its #include or #define lines do not resolve";
		return false;
	}
	if (ShaderLanguage::get_shader_type(preprocessed) != "canvas_item") {
		r_error = "it is not `shader_type canvas_item;`";
		return false;
	}
	// TIME, as a word of its own (a comment that says it only costs a redraw).
	for (int at = preprocessed.find("TIME"); at >= 0; at = preprocessed.find("TIME", at + 4)) {
		const bool before = at > 0 && (is_ascii_alphanumeric_char(preprocessed[at - 1]) || preprocessed[at - 1] == '_');
		const bool after = at + 4 < preprocessed.length() && (is_ascii_alphanumeric_char(preprocessed[at + 4]) || preprocessed[at + 4] == '_');
		if (!before && !after) {
			r_out.uses_time = true;
			break;
		}
	}
	ShaderLanguage sl;
	ShaderLanguage::ShaderCompileInfo info;
	info.global_shader_uniform_type_func = global_uniform_type;
	info.functions = ShaderTypes::get_singleton()->get_functions(RSE::SHADER_CANVAS_ITEM);
	info.render_modes = ShaderTypes::get_singleton()->get_modes(RSE::SHADER_CANVAS_ITEM);
	info.stencil_modes = ShaderTypes::get_singleton()->get_stencil_modes(RSE::SHADER_CANVAS_ITEM);
	info.shader_types = ShaderTypes::get_singleton()->get_types();
	if (sl.compile(preprocessed, info) != OK) {
		r_error = vformat("line %d: %s", sl.get_error_line(), sl.get_error_text());
		return false;
	}
	const ShaderLanguage::ShaderNode *node = sl.get_shader();
	if (node) {
		// In the order they are declared (textures after the rest, in their own order), so a params list is the same every time.
		Vector<Pair<int, CssShaderUniform>> found;
		for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &kv : node->uniforms) {
			CssShaderUniform u;
			u.name = kv.key;
			u.kind = kind_of(kv.value);
			u.color = kv.value.hint == ShaderLanguage::ShaderNode::Uniform::HINT_SOURCE_COLOR;
			found.push_back(Pair<int, CssShaderUniform>(kv.value.is_texture() ? (1 << 20) + kv.value.texture_order : kv.value.order, u));
			if (kv.key == SNAME("html_pointer") || kv.key == SNAME("html_hover")) {
				r_out.wants_pointer = true;
			}
		}
		found.sort_custom<PairFirstComparator>();
		for (const Pair<int, CssShaderUniform> &f : found) {
			r_out.uniforms.push_back(f.second);
		}
	}
	return true;
}

#endif // HTML_UI_GDEXTENSION

bool allowed(const String &p_path, const ResourceGate *p_gate) {
	if (!p_gate) {
		return true;
	}
	if (!p_gate->allows_godot_resources()) {
		p_gate->warn_once("godot_res", "HtmlView: -godot-stylebox, -godot-material and shader() are off for a sandboxed page.");
		return false;
	}
	if (!p_gate->allows_path(p_path)) {
		p_gate->warn_once("path:" + p_path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", p_path));
		return false;
	}
	return true;
}

String resolve(const String &p_url, const String &p_base_path) {
	return css_resolve_url(p_url, p_base_path);
}

const CssShader *from_shader(Entry &r_entry, const Ref<Shader> &p_shader, const ResourceGate *p_gate, const String &p_path) {
	const String code = p_shader->get_code();
	if (r_entry.shader.shader != p_shader || r_entry.code != code) {
		r_entry.shader.shader = p_shader;
		r_entry.code = code;
		String error;
		r_entry.failed = !reflect(p_shader, r_entry.shader, error);
		if (r_entry.failed) {
			warn(p_gate, "shader:" + p_path + ":" + code.md5_text(), vformat("HtmlView: the shader '%s' is not used: %s. The element is drawn without it.", p_path, error));
		}
	}
	return r_entry.failed ? nullptr : &r_entry.shader;
}

} // namespace

void html_ui_clear_shader_cache() {
	path_cache().clear();
	resource_cache().clear();
}

// `url(html-effect:glow)`, what `-godot-effect` writes: a shader of the engine's own (paint/css_effects.cpp). It is no file and no resource
// of the page, so the gate has nothing to refuse.
static const CssShader *load_effect_shader(const String &p_name, const ResourceGate *p_gate) {
	const String key = "html-effect:" + p_name;
	Entry &entry = path_cache()[key];
	if (entry.shader.material.is_null()) {
		if (entry.unloadable) {
			return nullptr;
		}
		const String code = html_ui_effect_shader_code(p_name);
		if (code.is_empty()) {
			entry.unloadable = true;
			warn(p_gate, key, vformat("HtmlView: there is no effect called '%s' (glow, dissolve, shine, colorize and crt). The element is drawn without it.", p_name));
			return nullptr;
		}
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(code);
		Ref<ShaderMaterial> mat;
		mat.instantiate();
		mat->set_shader(shader);
		entry.shader.material = mat;
		entry.shader.path = key;
	}
	return from_shader(entry, entry.shader.material->get_shader(), p_gate, key);
}

const CssShader *html_ui_load_css_shader(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (p_url.begins_with("html-effect:")) {
		return load_effect_shader(p_url.substr(12).strip_edges().to_lower(), p_gate);
	}
	const String path = resolve(p_url, p_base_path);
	if (path.is_empty() || !allowed(path, p_gate)) {
		return nullptr;
	}
	if (path.get_extension().to_lower() == "gdshader") {
		Entry &entry = path_cache()[path];
		if (entry.shader.material.is_null()) {
			if (entry.unloadable) {
				return nullptr;
			}
			entry.unloadable = true; // until it loads: a missing file is looked for once
			if (!ResourceLoader::exists(path)) {
				warn(p_gate, "shader:" + path, vformat("HtmlView: the shader '%s' does not exist.", path));
				return nullptr;
			}
			Ref<Shader> shader = ResourceLoader::load(path, "Shader");
			if (shader.is_null()) {
				warn(p_gate, "shader:" + path, vformat("HtmlView: the shader '%s' does not load.", path));
				return nullptr;
			}
			entry.unloadable = false;
			Ref<ShaderMaterial> mat;
			mat.instantiate();
			mat->set_shader(shader);
			entry.shader.material = mat;
			entry.shader.path = path;
		}
		// A reload of the file changes the code of the Shader we hold; from_shader() notices.
		return from_shader(entry, entry.shader.material->get_shader(), p_gate, path);
	}
	Ref<ShaderMaterial> material = html_ui_load_material(p_url, p_base_path, p_gate);
	if (material.is_null() || material->get_shader().is_null()) {
		warn(p_gate, "shader:" + path, vformat("HtmlView: '%s' is not a ShaderMaterial or a .gdshader that loads.", path));
		return nullptr;
	}
	Entry &entry = resource_cache()[(uint64_t)material->get_instance_id()];
	entry.shader.material = material;
	entry.shader.path = path;
	return from_shader(entry, material->get_shader(), p_gate, path);
}

String html_ui_css_shader_property(const StringName &p_uniform) {
	return "--shader-" + String(p_uniform);
}

bool html_ui_css_shader_coerce(const CssShaderUniform &p_uniform, const Variant &p_value, const String &p_base_path, const ResourceGate *p_gate, Variant &r_out) {
	const Variant::Type t = p_value.get_type();
	auto number = [&](double &r_n) {
		if (t == Variant::FLOAT || t == Variant::INT) {
			r_n = p_value;
			return true;
		}
		if (t == Variant::BOOL) {
			r_n = (bool)p_value ? 1.0 : 0.0;
			return true;
		}
		return false;
	};
	double n = 0;
	switch (p_uniform.kind) {
		case CssShaderUniform::FLOAT:
			if (number(n)) {
				r_out = (float)n;
				return true;
			}
			return false;
		case CssShaderUniform::INT:
			if (number(n)) {
				r_out = (int)Math::round(n);
				return true;
			}
			return false;
		case CssShaderUniform::BOOL:
			if (t == Variant::BOOL) {
				r_out = p_value;
				return true;
			}
			if (number(n)) {
				r_out = n != 0.0;
				return true;
			}
			return false;
		case CssShaderUniform::VEC2:
			if (t == Variant::VECTOR2) {
				r_out = p_value;
				return true;
			}
			if (number(n)) {
				r_out = Vector2(n, n);
				return true;
			}
			return false;
		case CssShaderUniform::VEC3:
			if (t == Variant::VECTOR3 || t == Variant::COLOR) {
				r_out = p_value;
				return true;
			}
			if (number(n)) {
				r_out = Vector3(n, n, n);
				return true;
			}
			return false;
		case CssShaderUniform::VEC4:
			if (t == Variant::VECTOR4 || t == Variant::COLOR) {
				r_out = p_value;
				return true;
			}
			if (t == Variant::VECTOR3) {
				const Vector3 v = p_value;
				r_out = Vector4(v.x, v.y, v.z, 1.0f);
				return true;
			}
			if (number(n)) {
				r_out = Vector4(n, n, n, n);
				return true;
			}
			return false;
		case CssShaderUniform::IVEC2:
			if (t == Variant::VECTOR2) {
				const Vector2 v = p_value;
				r_out = Vector2i((int)Math::round(v.x), (int)Math::round(v.y));
				return true;
			}
			return false;
		case CssShaderUniform::IVEC3:
			if (t == Variant::VECTOR3) {
				const Vector3 v = p_value;
				r_out = Vector3i((int)Math::round(v.x), (int)Math::round(v.y), (int)Math::round(v.z));
				return true;
			}
			return false;
		case CssShaderUniform::IVEC4:
			if (t == Variant::VECTOR4) {
				const Vector4 v = p_value;
				r_out = Vector4i((int)Math::round(v.x), (int)Math::round(v.y), (int)Math::round(v.z), (int)Math::round(v.w));
				return true;
			}
			return false;
		case CssShaderUniform::TEXTURE: {
			if (t == Variant::OBJECT) {
				r_out = p_value;
				return r_out.get_type() == Variant::OBJECT && (Object *)r_out != nullptr;
			}
			if (t != Variant::STRING) {
				return false;
			}
			Ref<Texture2D> tex = html_ui_load_image((String)p_value, p_base_path, p_gate);
			if (tex.is_null()) {
				return false;
			}
			r_out = tex;
			return true;
		}
		case CssShaderUniform::UNSUPPORTED:
			break;
	}
	return false;
}

void html_ui_css_shader_params(const CssShader &p_shader, const ComputedStyle &p_style, const Vector<ShaderParam> &p_over, const CssShaderImplicit &p_implicit, const String &p_base_path, const ResourceGate *p_gate, Vector<ShaderParam> &r_params) {
	StyleContext ctx;
	ctx.style = const_cast<ComputedStyle *>(&p_style);
	ctx.font_basis = &p_style;
	ctx.base_path = &p_base_path;
	const CustomPropertyMap *customs = p_style.custom_properties.ptr();
	for (const CssShaderUniform &u : p_shader.uniforms) {
		ShaderParam sp;
		sp.name = u.name;
		const String name = String(u.name);
		if (name.begins_with("html_")) {
			if (name == "html_size") {
				sp.value = p_implicit.size;
			} else if (name == "html_box") {
				sp.value = Vector4(p_implicit.box.position.x, p_implicit.box.position.y, p_implicit.box.size.x, p_implicit.box.size.y);
			} else if (name == "html_scale") {
				sp.value = p_implicit.scale;
			} else if (name == "html_pointer") {
				sp.value = p_implicit.pointer;
			} else if (name == "html_hover") {
				sp.value = p_implicit.hover;
			} else {
				continue;
			}
			Variant v;
			if (html_ui_css_shader_coerce(u, sp.value, p_base_path, p_gate, v)) {
				sp.value = v;
				r_params.push_back(sp);
			}
			continue;
		}
		if (u.kind == CssShaderUniform::UNSUPPORTED) {
			continue;
		}
		// An argument of the function (or -godot-shader-params) first, then the custom property.
		bool done = false;
		for (const ShaderParam &o : p_over) {
			if (o.name == u.name) {
				Variant v;
				if (html_ui_css_shader_coerce(u, o.value, p_base_path, p_gate, v)) {
					sp.value = v;
					r_params.push_back(sp);
				}
				done = true;
				break;
			}
		}
		if (done || !customs) {
			continue;
		}
		const CssTokenList *tokens = customs->get(StringName(html_ui_css_shader_property(u.name)));
		if (!tokens && name.contains_char('_')) {
			tokens = customs->get(StringName("--shader-" + name.replace("_", "-")));
		}
		if (!tokens) {
			continue;
		}
		TokenReader reader(*tokens);
		Variant value;
		if (!css_parse_shader_value(reader, ctx, value) || !reader.at_end()) {
			continue;
		}
		Variant v;
		if (html_ui_css_shader_coerce(u, value, p_base_path, p_gate, v)) {
			sp.value = v;
			r_params.push_back(sp);
		}
	}
}

uint64_t html_ui_css_shader_hash(const Vector<ShaderParam> &p_params) {
	uint64_t h = 0xCBF29CE484222325ULL;
	for (const ShaderParam &sp : p_params) {
		h = (h ^ (uint64_t)sp.name.hash()) * 0x100000001B3ULL;
		uint64_t vh = (uint64_t)sp.value.hash();
		if (sp.value.get_type() == Variant::OBJECT) {
			Object *o = sp.value;
			vh = o ? (uint64_t)o->get_instance_id() : 0;
		}
		h = (h ^ vh) * 0x100000001B3ULL;
	}
	return h;
}

} // namespace HtmlUI
