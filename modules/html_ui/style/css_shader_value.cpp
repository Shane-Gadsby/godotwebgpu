/**************************************************************************/
/*  css_shader_value.cpp                                                  */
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

#include "css_values.h"

// Values for a canvas_item shader's uniforms (task 291): the arguments of shader(), -godot-shader-params and the --shader-*
// custom properties all read through css_parse_shader_value, which does not know the uniform's type (the shader is loaded later,
// at paint time): paint/css_shader.cpp turns the Variant into what the uniform wants.

namespace HtmlUI {

bool css_parse_shader_value(TokenReader &part, const StyleContext &ctx, Variant &r_out) {
	const CssToken *k = part.peek();
	if (!k) {
		return false;
	}
	auto is_number_like = [](const CssToken *t) {
		return t->type == CSS_TOKEN_NUMBER || t->type == CSS_TOKEN_DIMENSION || t->type == CSS_TOKEN_PERCENTAGE || (t->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(t->value, "calc") || css_ascii_eq(t->value, "min") || css_ascii_eq(t->value, "max") || css_ascii_eq(t->value, "clamp")));
	};
	if (is_number_like(k)) {
		// One to four numbers (a vector), each a number, a length (px) or a percentage (as a fraction), with or without commas.
		Vector<double> nums;
		while (nums.size() < 4) {
			part.accept(CSS_TOKEN_COMMA);
			const CssToken *t = part.peek();
			if (!t || !is_number_like(t)) {
				break;
			}
			if (t->type == CSS_TOKEN_NUMBER) {
				nums.push_back(t->number);
				part.next();
			} else if (t->type == CSS_TOKEN_PERCENTAGE) {
				nums.push_back(t->number / 100.0);
				part.next();
			} else {
				float px = 0.0f;
				double n = 0.0;
				TokenReader probe = part;
				if (css_parse_length(probe, ctx, px)) {
					part = probe;
					nums.push_back(px);
				} else if (t->type == CSS_TOKEN_FUNCTION && (probe = part, css_parse_number(probe, ctx, n))) {
					part = probe;
					nums.push_back(n);
				} else {
					return false;
				}
			}
		}
		switch (nums.size()) {
			case 1:
				r_out = (float)nums[0];
				break;
			case 2:
				r_out = Vector2(nums[0], nums[1]);
				break;
			case 3:
				r_out = Vector3(nums[0], nums[1], nums[2]);
				break;
			default:
				r_out = Vector4(nums[0], nums[1], nums[2], nums[3]);
				break;
		}
		return true;
	}
	if (k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "url"))) {
		String u;
		if (!css_parse_url(part, ctx, u)) {
			return false;
		}
		r_out = u;
		return true;
	}
	if (k->type == CSS_TOKEN_IDENT && (css_ascii_eq(k->value, "true") || css_ascii_eq(k->value, "false"))) {
		r_out = css_ascii_eq(k->value, "true");
		part.next();
		return true;
	}
	Color c;
	if (!css_parse_color(part, ctx, c)) {
		return false;
	}
	r_out = c;
	return true;
}

bool css_parse_shader_param(TokenReader &part, const StyleContext &ctx, ShaderParam &r_out) {
	const CssToken *name = part.next();
	if (!name || name->type != CSS_TOKEN_IDENT) {
		return false;
	}
	r_out.name = StringName(name->value);
	return css_parse_shader_value(part, ctx, r_out.value) && part.at_end();
}

// shader(<url> | <string> [, <name> <value>]*): at a `shader(` FUNCTION token.
bool css_parse_shader_function(TokenReader &r_reader, const StyleContext &ctx, String &r_url, Vector<ShaderParam> &r_args) {
	const CssToken *k = r_reader.peek();
	if (!k || k->type != CSS_TOKEN_FUNCTION || !css_ascii_eq(k->value, "shader")) {
		return false;
	}
	TokenReader save = r_reader;
	TokenReader inner;
	r_reader.enter_block(inner);
	TokenReader first;
	if (!inner.split_comma(first)) {
		r_reader = save;
		return false;
	}
	const CssToken *f = first.peek();
	bool ok = false;
	if (f && f->type == CSS_TOKEN_STRING) {
		r_url = css_resolve_url(f->value, ctx.base_path ? *ctx.base_path : String());
		first.next();
		ok = true;
	} else {
		ok = css_parse_url(first, ctx, r_url);
	}
	if (!ok || r_url.is_empty() || !first.at_end()) {
		r_reader = save;
		return false;
	}
	r_args.clear();
	TokenReader part;
	while (inner.split_comma(part)) {
		ShaderParam sp;
		if (!css_parse_shader_param(part, ctx, sp)) {
			r_reader = save;
			return false;
		}
		bool replaced = false;
		for (int i = 0; i < r_args.size(); i++) {
			if (r_args[i].name == sp.name) {
				r_args.write[i] = sp;
				replaced = true;
			}
		}
		if (!replaced) {
			r_args.push_back(sp);
		}
	}
	return true;
}

} // namespace HtmlUI
