/**************************************************************************/
/*  css_shader.h                                                          */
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

#pragma once

#include "../style/computed_style.h"

#include "core/math/rect2.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// Godot canvas_item shaders as CSS (task 291): `shader(url(x.gdshader), name value, ...)` as a background image and as a filter, and
// `url(x.gdshader)` as a filter or a -godot-material. This file loads a shader once (shared by every element that names it), checks that
// it is a canvas_item shader that compiles, and turns what the cascade holds into its uniforms: the arguments of shader(), then the
// element's `--shader-<uniform>` custom properties, typed by the uniform (a float, an int, a bool, vec2/3/4, a colour for a
// `source_color` uniform, a url() for a sampler2D). Uniforms called html_size, html_box, html_scale, html_pointer and html_hover are the element's own
// (DESIGN.md, "Shaders in CSS"). `html_hover` is true while the pointer is over what `size` spans.

namespace HtmlUI {

class ResourceGate;

struct CssShaderUniform {
	enum Kind : uint8_t {
		FLOAT,
		INT,
		BOOL,
		VEC2,
		VEC3,
		VEC4,
		IVEC2,
		IVEC3,
		IVEC4,
		TEXTURE, // sampler2D the page may set (not the engine's screen, depth and normal textures)
		UNSUPPORTED, // arrays, matrices, other samplers, engine-provided textures: CSS leaves them alone
	};
	StringName name;
	Kind kind = UNSUPPORTED;
	bool color = false; // `source_color`: a CSS colour is the natural value, and the engine converts it to linear
};

// What the element hands a shader that declares them (all optional). For a background image `size` is the tile and `box` the same
// rectangle at the origin; for a filter or a -godot-material `size` is what UV spans (the border box and the margin round it) and `box`
// is the border box inside that.
struct CssShaderImplicit {
	Vector2 size;
	Rect2 box;
	float scale = 1.0f; // device pixels per CSS px
	Vector2 pointer = Vector2(-10000, -10000); // the pointer in UV of `size` (outside 0..1 when it is not over the element); far away without a pointer
	bool hover = false; // the pointer is inside the rectangle `size` spans
};

struct CssShader {
	Ref<Shader> shader;
	Ref<ShaderMaterial> material; // what a layer draws with: one per shader, shared; its own uniforms are the defaults
	Vector<CssShaderUniform> uniforms;
	bool uses_time = false; // reads TIME: a world panel (HtmlView3D) that redraws on change has to keep drawing it
	bool wants_pointer = false; // declares html_pointer or html_hover: the display list is built again when the pointer moves
	String path;
};

// The shader a url names: a `.gdshader`, or a ShaderMaterial resource. Null (warned once) when the gate refuses it, it is missing,
// it is not `shader_type canvas_item`, or it does not compile.
const CssShader *html_ui_load_css_shader(const String &p_url, const String &p_base_path, const ResourceGate *p_gate);

// The uniforms an element gives the shader, in uniform order: `p_over` (shader() arguments or -godot-shader-params, name value, which win),
// then `--shader-<name>` custom properties of p_style, then the implicit html_* ones. Texture urls are loaded through the gate.
void html_ui_css_shader_params(const CssShader &p_shader, const ComputedStyle &p_style, const Vector<ShaderParam> &p_over, const CssShaderImplicit &p_implicit, const String &p_base_path, const ResourceGate *p_gate, Vector<ShaderParam> &r_params);

// One value as the uniform wants it (a script's value too). False when it does not fit, with nothing written.
bool html_ui_css_shader_coerce(const CssShaderUniform &p_uniform, const Variant &p_value, const String &p_base_path, const ResourceGate *p_gate, Variant &r_out);

// The name of the custom property that sets a uniform: `--shader-` and the name. A name with underscores is also read with hyphens
// (`edge_width` is `--shader-edge-width`), which is what CSS authors write.
String html_ui_css_shader_property(const StringName &p_uniform);

// Forgets every shader (at module exit: they hold engine resources).
void html_ui_clear_shader_cache();

// Hash of a list of params, what the painter compares to see that a uniform changed.
uint64_t html_ui_css_shader_hash(const Vector<ShaderParam> &p_params);

} // namespace HtmlUI
