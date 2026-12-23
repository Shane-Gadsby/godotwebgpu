/**************************************************************************/
/*  lang_colors.cpp                                                       */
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

#include "lang_colors.h"

#include "../dom/html_dom.h"
#include "../dom/html_parser.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"
#include "lang_navigation.h"

#include "core/math/math_funcs.h"

namespace HtmlUI {

namespace {

bool is_hex_digit(char32_t p_c) {
	return (p_c >= '0' && p_c <= '9') || (p_c >= 'a' && p_c <= 'f') || (p_c >= 'A' && p_c <= 'F');
}

bool is_hex_color(const String &p_digits) {
	const int n = p_digits.length();
	if (n != 3 && n != 4 && n != 6 && n != 8) {
		return false;
	}
	for (int i = 0; i < n; i++) {
		if (!is_hex_digit(p_digits[i])) {
			return false;
		}
	}
	return true;
}

// The properties whose values hold colours: every `*-color`, the shorthands that take one and the effects that draw with one. A name
// like `red` is a colour only there (`font-family: red` is a font), a hex colour or a colour function is one anywhere.
bool property_holds_colors(const String &p_name) {
	if (p_name.begins_with("--")) {
		return true;
	}
	if (p_name == "color" || p_name.ends_with("-color") || p_name.ends_with("-colour")) {
		return true;
	}
	static const char *names[] = {
		"background", "border", "border-top", "border-right", "border-bottom", "border-left", "border-block", "border-block-start", "border-block-end", "border-inline",
		"border-inline-start", "border-inline-end", "outline", "box-shadow", "text-shadow", "text-decoration", "text-emphasis", "column-rule", "fill", "stroke", "filter",
		"backdrop-filter", "background-image", "border-image-source", "mask-image", "list-style-image", "scrollbar-color", "-webkit-text-stroke", "caret",
		"-webkit-text-fill-color", "-webkit-text-stroke-color", "text-underline-color", nullptr
	};
	for (int i = 0; names[i]; i++) {
		if (p_name == names[i]) {
			return true;
		}
	}
	return p_name.begins_with("-godot-") && p_name.contains("color");
}

bool is_color_function(const String &p_name) {
	static const char *names[] = { "rgb", "rgba", "hsl", "hsla", "hwb", "lab", "lch", "oklab", "oklch", "color", "color-mix", "light-dark", nullptr };
	for (int i = 0; names[i]; i++) {
		if (p_name == names[i]) {
			return true;
		}
	}
	return false;
}

LangColorNotation notation_of_function(const String &p_name) {
	if (p_name == "rgb" || p_name == "rgba") {
		return COLOR_NOTATION_RGB;
	}
	if (p_name == "hsl" || p_name == "hsla") {
		return COLOR_NOTATION_HSL;
	}
	if (p_name == "hwb") {
		return COLOR_NOTATION_HWB;
	}
	if (p_name == "lab") {
		return COLOR_NOTATION_LAB;
	}
	if (p_name == "lch") {
		return COLOR_NOTATION_LCH;
	}
	if (p_name == "oklab") {
		return COLOR_NOTATION_OKLAB;
	}
	if (p_name == "oklch") {
		return COLOR_NOTATION_OKLCH;
	}
	if (p_name == "color") {
		return COLOR_NOTATION_COLOR;
	}
	if (p_name == "color-mix") {
		return COLOR_NOTATION_COLOR_MIX;
	}
	if (p_name == "light-dark") {
		return COLOR_NOTATION_LIGHT_DARK;
	}
	return COLOR_NOTATION_OTHER;
}

bool opens_group(CssTokenType p_type) {
	return p_type == CSS_TOKEN_FUNCTION || p_type == CSS_TOKEN_OPEN_PAREN || p_type == CSS_TOKEN_OPEN_SQUARE || p_type == CSS_TOKEN_OPEN_CURLY;
}

bool closes_group(CssTokenType p_type) {
	return p_type == CSS_TOKEN_CLOSE_PAREN || p_type == CSS_TOKEN_CLOSE_SQUARE || p_type == CSS_TOKEN_CLOSE_CURLY;
}

// The index of the token that closes the group T[p_open] opens (the last token when it never closes).
int matching_close(const CssTokenList &p_tokens, int p_open) {
	int depth = 0;
	for (int i = p_open; i < p_tokens.size(); i++) {
		if (opens_group(p_tokens[i].type)) {
			depth++;
		} else if (closes_group(p_tokens[i].type)) {
			depth--;
			if (depth == 0) {
				return i;
			}
		}
	}
	return p_tokens.size() - 1;
}

struct FindContext {
	const String &text; // The text the spans are cut from (the file's, or one declaration value's).
	const String &path; // The file the values are in, for var().
	const StylesheetVariableIndex &index;
	Vector<LangColorSpan> &out;
	// Where the declaration's tokens are in the file.
	int base = 0;
	int sheet = -1;
	int rule = -1; // As the variable scan numbers it, for var().
	int rule_slot = -1;
	String property = String();
	bool holds_colors = false;
};

void emit(FindContext &p_ctx, const CssTokenList &p_tokens, int p_from, int p_to, const Color &p_color, LangColorNotation p_notation, const String &p_variable, bool p_direct) {
	LangColorSpan s;
	s.range = LangRange(p_tokens[p_from].span.begin + p_ctx.base, p_tokens[p_to].span.end + p_ctx.base);
	s.text = p_ctx.text.substr(s.range.begin, s.range.end - s.range.begin);
	s.color = p_color;
	s.notation = p_notation;
	s.variable = p_variable;
	s.property = p_ctx.property;
	s.sheet = p_ctx.sheet;
	s.rule = p_ctx.rule_slot;
	s.direct = p_direct;
	p_ctx.out.push_back(s);
}

bool slice_color(FindContext &p_ctx, const CssTokenList &p_tokens, int p_from, int p_to, Color &r_color) {
	CssTokenList slice;
	for (int i = p_from; i <= p_to; i++) {
		slice.push_back(p_tokens[i]);
	}
	if (css_has_var(slice)) {
		CssTokenList substituted;
		if (!p_ctx.index.substitute(slice, p_ctx.path, substituted, p_ctx.rule)) {
			return false;
		}
		slice = substituted;
	}
	return StylesheetVariables::parse_color(slice, r_color);
}

void find_in_tokens(FindContext &p_ctx, const CssTokenList &p_tokens, int p_from, int p_to, int p_depth) {
	int i = p_from;
	while (i <= p_to) {
		const CssToken &t = p_tokens[i];
		if (!t.span.is_valid()) {
			i++;
			continue;
		}
		switch (t.type) {
			case CSS_TOKEN_HASH: {
				Color c;
				if (is_hex_color(t.value) && StylesheetVariables::parse_color_text("#" + t.value, c)) {
					emit(p_ctx, p_tokens, i, i, c, COLOR_NOTATION_HEX, String(), p_depth == 0);
				}
			} break;
			case CSS_TOKEN_IDENT: {
				if (!p_ctx.holds_colors) {
					break;
				}
				const String lower = t.value.to_lower();
				Color c;
				if (lower == "transparent") {
					emit(p_ctx, p_tokens, i, i, Color(0, 0, 0, 0), COLOR_NOTATION_NAMED, String(), p_depth == 0);
				} else if (lower != "currentcolor" && css_named_color(lower, c)) {
					emit(p_ctx, p_tokens, i, i, c, COLOR_NOTATION_NAMED, String(), p_depth == 0);
				}
			} break;
			case CSS_TOKEN_FUNCTION: {
				const String name = t.value.to_lower();
				const int close = MIN(matching_close(p_tokens, i), p_to);
				if (name == "url" || name == "attr" || name == "src" || name == "image" || name == "format" || name == "local" || name == "env") {
					i = close + 1;
					continue;
				}
				Color c;
				if (name == "var") {
					if (p_ctx.holds_colors && slice_color(p_ctx, p_tokens, i, close, c)) {
						String variable;
						for (int k = i + 1; k < close; k++) {
							if (p_tokens[k].type == CSS_TOKEN_IDENT) {
								variable = p_tokens[k].value;
								break;
							}
						}
						emit(p_ctx, p_tokens, i, close, c, COLOR_NOTATION_VAR, variable, p_depth == 0);
					}
					i = close + 1;
					continue;
				}
				if (is_color_function(name)) {
					if (slice_color(p_ctx, p_tokens, i, close, c)) {
						emit(p_ctx, p_tokens, i, close, c, css_has_var(p_tokens.ptr() + i, close - i + 1) ? COLOR_NOTATION_OTHER : notation_of_function(name), String(), p_depth == 0);
					}
					i = close + 1;
					continue;
				}
				// Any other function (a gradient, a shadow, calc(), a filter): the colours among its arguments.
				find_in_tokens(p_ctx, p_tokens, i + 1, close - 1, p_depth + 1);
				i = close + 1;
				continue;
			}
			default:
				break;
		}
		i++;
	}
}

void find_in_declaration(FindContext &p_ctx, const CssDeclaration &p_decl) {
	p_ctx.property = String(p_decl.name);
	p_ctx.holds_colors = property_holds_colors(p_ctx.property);
	if (p_decl.value.is_empty()) {
		return;
	}
	find_in_tokens(p_ctx, p_decl.value, 0, p_decl.value.size() - 1, 0);
}

void find_in_html(const LangDocument &p_doc, Vector<LangColorSpan> &r_out) {
	const HtmlSourceTree &tree = p_doc.get_tree();
	const String &text = p_doc.get_text();
	static const char *names[] = { "bgcolor", "text", "link", "vlink", "alink", "color", "fill", "stroke", "stop-color", "flood-color", "lighting-color", nullptr };
	for (int n = 0; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &node = tree.nodes[n];
		if (node.type != HtmlSourceNode::ELEMENT) {
			continue;
		}
		const HtmlSourceNode::Attr *type_attr = node.find_attribute("type");
		const bool color_input = node.tag == "input" && type_attr && type_attr->value.to_lower() == "color";
		for (const HtmlSourceNode::Attr &a : node.attributes) {
			if (!a.has_value || !a.value_span.is_valid() || a.value_span.end <= a.value_span.begin || a.value.is_empty() || a.unterminated) {
				continue;
			}
			bool wanted = color_input && a.name == "value";
			for (int i = 0; !wanted && names[i]; i++) {
				wanted = a.name == names[i];
			}
			if (!wanted || a.value_span.end > text.length()) {
				continue;
			}
			// An entity in the value would make the text differ from what the attribute means.
			const String raw = text.substr(a.value_span.begin, a.value_span.end - a.value_span.begin);
			if (raw != a.value || raw.contains_char('&')) {
				continue;
			}
			Color c;
			if (!StylesheetVariables::parse_color_text(raw.strip_edges(), c)) {
				continue;
			}
			const LangRange range = lang_trim_range(text, a.value_span.begin, a.value_span.end);
			LangColorSpan s;
			s.range = range;
			s.text = text.substr(range.begin, range.length());
			s.color = c;
			s.attribute = a.name;
			s.direct = true;
			if (s.text.begins_with("#")) {
				s.notation = COLOR_NOTATION_HEX;
			} else if (s.text.contains_char('(')) {
				s.notation = notation_of_function(s.text.get_slicec('(', 0).strip_edges().to_lower());
			} else {
				s.notation = COLOR_NOTATION_NAMED;
			}
			r_out.push_back(s);
		}
	}
}

} // namespace

Vector<LangColorSpan> lang_find_colors(const LangDocument &p_doc, const StylesheetVariableIndex *p_index) {
	Vector<LangColorSpan> out;
	if (p_doc.get_file_kind() != FILE_HTML && p_doc.get_file_kind() != FILE_CSS) {
		return out;
	}
	static const StylesheetVariableIndex empty_index;
	FindContext ctx{ p_doc.get_text(), p_doc.get_path(), p_index ? *p_index : empty_index, out };
	int rule_counter = 0; // As StylesheetVariables::scan_parsed numbers rules: across the sheets that are not style attributes.
	const Vector<LangSheet> &sheets = p_doc.get_sheets();
	for (int si = 0; si < sheets.size(); si++) {
		const LangSheet &sheet = sheets[si];
		ctx.base = sheet.base;
		ctx.sheet = si;
		for (int ri = 0; ri < sheet.data.rules.size(); ri++) {
			const CssRule &rule = sheet.data.rules[ri];
			ctx.rule = sheet.declarations_only ? -1 : rule_counter + ri;
			ctx.rule_slot = ri;
			for (const CssDeclaration &d : rule.declarations) {
				find_in_declaration(ctx, d);
			}
			for (const CssKeyframe &k : rule.at().keyframes) {
				for (const CssDeclaration &d : k.declarations) {
					find_in_declaration(ctx, d);
				}
			}
		}
		if (!sheet.declarations_only) {
			rule_counter += sheet.data.rules.size();
		}
	}
	if (p_doc.get_file_kind() == FILE_HTML) {
		find_in_html(p_doc, out);
	}
	// Sorted by position (the sheets of a page come in any order of the lists above); a stable insertion sort keeps equal starts.
	for (int i = 1; i < out.size(); i++) {
		LangColorSpan s = out[i];
		int j = i;
		while (j > 0 && out[j - 1].range.begin > s.range.begin) {
			out.write[j] = out[j - 1];
			j--;
		}
		out.write[j] = s;
	}
	return out;
}

Vector<LangColorSpan> lang_find_value_colors(const String &p_property, const String &p_value, const String &p_file, const StylesheetVariableIndex *p_index) {
	Vector<LangColorSpan> out;
	static const StylesheetVariableIndex empty_index;
	CssTokenList tokens;
	css_tokenize(p_value, tokens);
	while (!tokens.is_empty() && tokens[tokens.size() - 1].type == CSS_TOKEN_EOF) {
		tokens.resize(tokens.size() - 1);
	}
	if (tokens.is_empty()) {
		return out;
	}
	FindContext ctx{ p_value, p_file, p_index ? *p_index : empty_index, out };
	ctx.property = p_property.to_lower().begins_with("--") ? p_property : p_property.to_lower();
	ctx.holds_colors = property_holds_colors(ctx.property);
	find_in_tokens(ctx, tokens, 0, tokens.size() - 1, 0);
	return out;
}

// ---- Writing a colour back ----

namespace {

String trim_number(double p_value, int p_decimals) {
	String s = String::num(p_value, p_decimals);
	if (s.contains_char('.')) {
		s = s.rstrip("0");
		s = s.rstrip(".");
	}
	if (s == "-0" || s.is_empty()) {
		s = "0";
	}
	return s;
}

String alpha_text(double p_alpha, bool p_percent) {
	if (p_percent) {
		return itos((int)Math::round(CLAMP(p_alpha, 0.0, 1.0) * 100.0)) + "%";
	}
	return trim_number(Math::round(CLAMP(p_alpha, 0.0, 1.0) * 100.0) / 100.0, 2);
}

String hex_text(const Color &p_color, int p_length, bool p_upper) {
	const int r = CLAMP((int)Math::round(p_color.r * 255.0f), 0, 255);
	const int g = CLAMP((int)Math::round(p_color.g * 255.0f), 0, 255);
	const int b = CLAMP((int)Math::round(p_color.b * 255.0f), 0, 255);
	const int a = CLAMP((int)Math::round(p_color.a * 255.0f), 0, 255);
	const bool alpha = p_length == 4 || p_length == 8;
	String out;
	if (p_length <= 4) {
		// Short form: only when every channel is a doubled digit; the long form otherwise.
		const bool doubled = r % 17 == 0 && g % 17 == 0 && b % 17 == 0 && (!alpha || a % 17 == 0);
		if (doubled) {
			out = String::num_int64(r / 17, 16) + String::num_int64(g / 17, 16) + String::num_int64(b / 17, 16);
			if (alpha) {
				out += String::num_int64(a / 17, 16);
			}
			return "#" + (p_upper ? out.to_upper() : out);
		}
	}
	out = String::num_int64(r, 16).lpad(2, "0") + String::num_int64(g, 16).lpad(2, "0") + String::num_int64(b, 16).lpad(2, "0");
	if (alpha) {
		out += String::num_int64(a, 16).lpad(2, "0");
	}
	return "#" + (p_upper ? out.to_upper() : out);
}

struct WrittenColor {
	String function; // Lower case; empty for a hex colour or a name.
	bool hex = false;
	int hex_length = 0;
	bool upper = false;
	bool legacy_commas = false;
	bool has_alpha = false;
	bool percent_components = false; // rgb(): 100% 0% 0%.
	bool percent_alpha = false;
	bool percent_lightness = false; // lab(), oklab(), lch(), oklch(): the first component was a percentage.
	bool hue_degrees = false; // The hue was written with `deg`.
	String color_space; // color(srgb ...).
	bool named = false;
};

WrittenColor read_written(const String &p_text) {
	WrittenColor w;
	const String text = p_text.strip_edges();
	if (text.begins_with("#")) {
		w.hex = true;
		w.hex_length = text.length() - 1;
		w.upper = text != text.to_lower();
		w.has_alpha = w.hex_length == 4 || w.hex_length == 8;
		return w;
	}
	CssTokenList tokens;
	css_tokenize(text, tokens);
	if (tokens.is_empty() || tokens[0].type != CSS_TOKEN_FUNCTION) {
		w.named = true;
		return w;
	}
	w.function = tokens[0].value.to_lower();
	int component = 0;
	int depth = 0;
	for (int i = 1; i < tokens.size(); i++) {
		const CssToken &t = tokens[i];
		if (t.type == CSS_TOKEN_EOF) {
			break;
		}
		if (opens_group(t.type)) {
			depth++;
			continue;
		}
		if (closes_group(t.type)) {
			if (depth == 0) {
				break;
			}
			depth--;
			continue;
		}
		if (depth > 0) {
			continue;
		}
		if (t.type == CSS_TOKEN_COMMA) {
			w.legacy_commas = true;
			if (component >= 3) {
				w.has_alpha = true;
			}
			continue;
		}
		if (t.type == CSS_TOKEN_DELIM && t.value == "/") {
			w.has_alpha = true;
			continue;
		}
		if (t.type == CSS_TOKEN_WHITESPACE) {
			continue;
		}
		if (w.function == "color" && w.color_space.is_empty() && t.type == CSS_TOKEN_IDENT) {
			w.color_space = t.value.to_lower(); // The space is not a component.
			continue;
		}
		const bool is_value = t.type == CSS_TOKEN_NUMBER || t.type == CSS_TOKEN_PERCENTAGE || t.type == CSS_TOKEN_DIMENSION || t.type == CSS_TOKEN_IDENT;
		if (!is_value) {
			continue;
		}
		if (w.has_alpha && component >= 3) {
			w.percent_alpha = t.type == CSS_TOKEN_PERCENTAGE;
			continue;
		}
		if (component == 0 && t.type == CSS_TOKEN_PERCENTAGE) {
			w.percent_lightness = true;
		}
		if (component < 3 && t.type == CSS_TOKEN_PERCENTAGE && (w.function == "rgb" || w.function == "rgba")) {
			w.percent_components = true;
		}
		const bool hue_slot = ((w.function == "hsl" || w.function == "hsla" || w.function == "hwb") && component == 0) || ((w.function == "lch" || w.function == "oklch") && component == 2);
		if (hue_slot && t.type == CSS_TOKEN_DIMENSION && t.value == "deg") {
			w.hue_degrees = true;
		}
		component++;
	}
	return w;
}

} // namespace

String lang_format_color(const Color &p_color, const String &p_previous_text) {
	const WrittenColor w = read_written(p_previous_text);
	const bool opaque = p_color.a >= 0.9995f;
	if (w.hex) {
		const bool want_alpha = w.has_alpha || !opaque;
		return hex_text(p_color, want_alpha ? (w.hex_length <= 4 ? 4 : 8) : (w.hex_length <= 4 ? 3 : 6), w.upper);
	}
	if (w.named) {
		const String name = css_color_name_of(p_color);
		if (!name.is_empty()) {
			return name;
		}
		if (p_color.a <= 0.0005f && css_ascii_eq(p_previous_text.strip_edges(), "transparent")) {
			return "transparent";
		}
		return hex_text(p_color, opaque ? 6 : 8, false);
	}
	const bool alpha_needed = w.has_alpha || !opaque;
	const String sep = w.legacy_commas ? ", " : " ";
	String alpha_part;
	if (alpha_needed) {
		alpha_part = (w.legacy_commas ? ", " : " / ") + alpha_text(p_color.a, w.percent_alpha);
	}
	if (w.function == "rgb" || w.function == "rgba") {
		const double r = CLAMP(p_color.r, 0.0f, 1.0f), g = CLAMP(p_color.g, 0.0f, 1.0f), b = CLAMP(p_color.b, 0.0f, 1.0f);
		String parts;
		if (w.percent_components) {
			parts = trim_number(r * 100.0, 1) + "%" + sep + trim_number(g * 100.0, 1) + "%" + sep + trim_number(b * 100.0, 1) + "%";
		} else {
			parts = itos((int)Math::round(r * 255.0)) + sep + itos((int)Math::round(g * 255.0)) + sep + itos((int)Math::round(b * 255.0));
		}
		String name = w.function;
		if (w.legacy_commas && alpha_needed) {
			name = "rgba";
		} else if (w.legacy_commas && !alpha_needed && w.function == "rgba") {
			name = "rgba";
		}
		return name + "(" + parts + alpha_part + ")";
	}
	if (w.function == "hsl" || w.function == "hsla" || w.function == "hwb") {
		double v[3] = {};
		css_color_components(p_color, w.function == "hwb" ? "hwb" : "hsl", v);
		const String hue = itos((int)Math::round(v[0]) % 360) + (w.hue_degrees ? "deg" : "");
		String name = w.function;
		if (w.legacy_commas && alpha_needed && name == "hsl") {
			name = "hsla";
		}
		return name + "(" + hue + sep + itos((int)Math::round(v[1] * 100.0)) + "%" + sep + itos((int)Math::round(v[2] * 100.0)) + "%" + alpha_part + ")";
	}
	if (w.function == "lab" || w.function == "lch" || w.function == "oklab" || w.function == "oklch") {
		double v[3] = {};
		css_color_components(p_color, w.function, v);
		const bool ok = w.function.begins_with("ok");
		const bool polar = w.function.ends_with("ch");
		String l;
		if (w.percent_lightness) {
			l = trim_number(ok ? v[0] * 100.0 : v[0], 1) + "%";
		} else {
			l = trim_number(v[0], ok ? 3 : 1);
		}
		const int decimals = ok ? 4 : 1;
		String second = trim_number(v[1], decimals);
		String third;
		if (polar) {
			third = trim_number(Math::fposmod(v[2], 360.0), 1) + (w.hue_degrees ? "deg" : "");
		} else {
			third = trim_number(v[2], decimals);
		}
		return w.function + "(" + l + " " + second + " " + third + (alpha_needed ? " / " + alpha_text(p_color.a, w.percent_alpha) : String()) + ")";
	}
	if (w.function == "color" && w.color_space == "srgb") {
		return "color(srgb " + trim_number(p_color.r, 3) + " " + trim_number(p_color.g, 3) + " " + trim_number(p_color.b, 3) + (alpha_needed ? " / " + alpha_text(p_color.a, w.percent_alpha) : String()) + ")";
	}
	// color-mix(), light-dark(), color() in another space, relative colours: a plain colour replaces what cannot be edited in place.
	return hex_text(p_color, opaque ? 6 : 8, false);
}

// ---- Contrast ----

double lang_relative_luminance(const Color &p_color) {
	auto channel = [](double c) {
		return c <= 0.04045 ? c / 12.92 : Math::pow((c + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * channel(CLAMP(p_color.r, 0.0f, 1.0f)) + 0.7152 * channel(CLAMP(p_color.g, 0.0f, 1.0f)) + 0.0722 * channel(CLAMP(p_color.b, 0.0f, 1.0f));
}

double lang_contrast_ratio(const Color &p_a, const Color &p_b) {
	const double la = lang_relative_luminance(p_a);
	const double lb = lang_relative_luminance(p_b);
	return (MAX(la, lb) + 0.05) / (MIN(la, lb) + 0.05);
}

double lang_contrast_threshold(bool p_large_text) {
	return p_large_text ? 3.0 : 4.5;
}

namespace {

// The last declaration of a property in the rule (the one that wins), null for none.
const CssDeclaration *last_declaration(const CssRule &p_rule, const char *p_name) {
	const CssDeclaration *found = nullptr;
	for (const CssDeclaration &d : p_rule.declarations) {
		if (d.name == StringName(p_name)) {
			found = &d;
		}
	}
	return found;
}

bool large_text(const CssRule &p_rule) {
	const CssDeclaration *size = last_declaration(p_rule, "font-size");
	if (!size || size->value.size() != 1 || size->value[0].type != CSS_TOKEN_DIMENSION || size->value[0].value != "px") {
		return false;
	}
	const double px = size->value[0].number;
	if (px >= 24.0) {
		return true;
	}
	if (px < 18.66) {
		return false;
	}
	const CssDeclaration *weight = last_declaration(p_rule, "font-weight");
	if (!weight || weight->value.size() != 1) {
		return false;
	}
	const CssToken &w = weight->value[0];
	return (w.type == CSS_TOKEN_IDENT && (w.value.to_lower() == "bold" || w.value.to_lower() == "bolder")) || (w.type == CSS_TOKEN_NUMBER && w.number >= 700);
}

} // namespace

Vector<LangDiagnostic> lang_find_contrast_problems(const LangDocument &p_doc, const Vector<LangColorSpan> &p_colors) {
	Vector<LangDiagnostic> out;
	const Vector<LangSheet> &sheets = p_doc.get_sheets();
	// Per rule: the span of the winning text colour and of the winning background (the later declaration of the two properties).
	struct Pair {
		int sheet = -1;
		int rule = -1;
		const LangColorSpan *text = nullptr;
		int text_at = -1;
		const LangColorSpan *background = nullptr;
		int background_at = -1;
	};
	Vector<Pair> pairs;
	for (const LangColorSpan &s : p_colors) {
		if (s.sheet < 0 || s.rule < 0 || !s.direct) {
			continue;
		}
		const bool is_text = s.property == "color";
		const bool is_background = s.property == "background-color" || s.property == "background";
		if (!is_text && !is_background) {
			continue;
		}
		int at = -1;
		for (int i = 0; i < pairs.size(); i++) {
			if (pairs[i].sheet == s.sheet && pairs[i].rule == s.rule) {
				at = i;
				break;
			}
		}
		if (at < 0) {
			Pair p;
			p.sheet = s.sheet;
			p.rule = s.rule;
			pairs.push_back(p);
			at = pairs.size() - 1;
		}
		// Spans are sorted by position, so the later one is the one that follows in the rule.
		if (is_text) {
			pairs.write[at].text = &s;
		} else {
			pairs.write[at].background = &s;
		}
	}
	for (const Pair &p : pairs) {
		if (!p.text || !p.background || p.sheet >= sheets.size() || p.rule >= sheets[p.sheet].data.rules.size()) {
			continue;
		}
		const CssRule &rule = sheets[p.sheet].data.rules[p.rule];
		if (p.background->color.a < 0.9995f) {
			continue;
		}
		Color foreground = p.text->color;
		if (foreground.a < 0.9995f) {
			foreground = p.background->color.lerp(Color(foreground.r, foreground.g, foreground.b, 1.0f), foreground.a);
		}
		const bool large = large_text(rule);
		const double needed = lang_contrast_threshold(large);
		const double ratio = lang_contrast_ratio(foreground, p.background->color);
		if (ratio + 1e-9 >= needed) {
			continue;
		}
		LangDiagnostic d;
		d.severity = SEVERITY_WARNING;
		d.range = p.text->range;
		d.code = "css.low-contrast";
		d.message = vformat("Low contrast: %s text on a %s background is %s:1 (WCAG AA needs %s:1%s).", p.text->text, p.background->text, trim_number(Math::floor(ratio * 100.0) / 100.0, 2), trim_number(needed, 1), large ? " for large text" : "");
		d.property = "color";
		d.value = p.text->text;
		d.selector = rule.prelude_span.is_valid() && rule.prelude_span.end <= sheets[p.sheet].data.source.length() ? sheets[p.sheet].data.source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges() : String();
		out.push_back(d);
	}
	return out;
}

Vector<LangSheetLink> lang_find_sheet_links(const LangDocument &p_doc) {
	Vector<LangSheetLink> out;
	const String ext = p_doc.get_path().get_extension().to_lower();
	if (ext != "html" && ext != "htm") {
		return out;
	}
	const HtmlSourceTree &tree = p_doc.get_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	for (const int e : elements) {
		const HtmlSourceNode &n = tree.get(e);
		if (n.tag != "link") {
			continue;
		}
		const HtmlSourceNode::Attr *rel = n.find_attribute("rel");
		const HtmlSourceNode::Attr *href = n.find_attribute("href");
		if (!rel || !href || !href->has_value) {
			continue;
		}
		Vector<String> words = rel->value.to_lower().split(" ", false);
		if (!words.has("stylesheet") || words.has("alternate")) {
			continue;
		}
		if (const HtmlSourceNode::Attr *media = n.find_attribute("media")) {
			const String m = media->value.strip_edges().to_lower();
			if (!m.is_empty() && m != "all" && m != "screen") {
				continue;
			}
		}
		const String path = lang_resolve_path(p_doc.get_path(), href->value);
		if (path.is_empty() || path.get_extension().to_lower() != "css") {
			continue;
		}
		LangSheetLink link;
		link.path = path;
		link.href = href->value;
		link.range = LangRange::from_span(href->value_span.is_valid() ? href->value_span : href->span);
		link.position = n.span.begin;
		out.push_back(link);
	}
	for (const LangSheet &sheet : p_doc.get_sheets()) {
		if (sheet.declarations_only) {
			continue;
		}
		int tie = 0;
		for (const int ri : sheet.data.top_level) {
			const CssRule &rule = sheet.data.rules[ri];
			if (rule.type != CSS_RULE_IMPORT || rule.at().import_has_layer) {
				continue;
			}
			// `url(x.css)`, "x.css" or url("x.css") and nothing else: a condition after it (media, supports()) is not asked about here.
			const CssTokenList &t = rule.at().prelude;
			int i = 0;
			while (i < t.size() && t[i].type == CSS_TOKEN_WHITESPACE) {
				i++;
			}
			String url;
			SourceSpan span;
			if (i < t.size() && (t[i].type == CSS_TOKEN_STRING || t[i].type == CSS_TOKEN_URL)) {
				url = t[i].value;
				span = t[i].span;
				i++;
			} else if (i + 2 < t.size() && t[i].type == CSS_TOKEN_FUNCTION && css_ascii_eq(t[i].value, "url") && t[i + 1].type == CSS_TOKEN_STRING && t[i + 2].type == CSS_TOKEN_CLOSE_PAREN) {
				url = t[i + 1].value;
				span = t[i + 1].span;
				i += 3;
			} else {
				continue;
			}
			bool plain = true;
			for (; i < t.size(); i++) {
				plain = plain && (t[i].type == CSS_TOKEN_WHITESPACE || t[i].type == CSS_TOKEN_SEMICOLON || t[i].type == CSS_TOKEN_EOF);
			}
			const String path = lang_resolve_path(p_doc.get_path(), url);
			if (!plain || !span.is_valid() || path.is_empty() || path.get_extension().to_lower() != "css") {
				continue;
			}
			LangRange range(sheet.base + span.begin, sheet.base + span.end);
			const int at = p_doc.get_text_in(range).find(url);
			if (at >= 0 && !url.is_empty()) {
				range = LangRange(range.begin + at, range.begin + at + url.length());
			}
			LangSheetLink link;
			link.path = path;
			link.href = url;
			link.range = range;
			link.position = sheet.base;
			link.tie = tie++;
			link.imported = true;
			out.push_back(link);
		}
	}
	return out;
}

namespace {

// The style rules a cascade reaches in a sheet: the top level ones and those inside @media rules (to any depth), each with the @media
// rules around it. Anything inside another at-rule is not reached.
void collect_reachable_rules(const CssStyleSheetData &p_data, int p_rule, Vector<int> &r_chain, HashMap<int, Vector<int>> &r_out) {
	const CssRule &rule = p_data.rules[p_rule];
	if (rule.type == CSS_RULE_STYLE) {
		r_out[p_rule] = r_chain;
	} else if (rule.type == CSS_RULE_MEDIA) {
		r_chain.push_back(p_rule);
		for (const int child : rule.at().child_rules) {
			if (child >= 0 && child < p_data.rules.size()) {
				collect_reachable_rules(p_data, child, r_chain, r_out);
			}
		}
		r_chain.resize(r_chain.size() - 1);
	}
}

} // namespace

Vector<LangDiagnostic> lang_find_cascade_contrast_problems(const LangDocument &p_doc, const Vector<LangColorSpan> &p_colors, const Vector<LangDiagnostic> &p_known, const Vector<LangLinkedSheet> &p_linked, int p_max_elements) {
	Vector<LangDiagnostic> out;
	const String ext = p_doc.get_path().get_extension().to_lower();
	if (ext != "html" && ext != "htm") {
		return out;
	}

	// The sheets of the cascade: the page's own and the linked ones, each with the colours found in it. `unit` is where it comes in the
	// cascade (document order; an @import before the sheet that has it).
	struct SheetRef {
		const LangDocument *doc = nullptr; // The page or the linked file.
		int linked = -1; // Index into p_linked, -1 for the page's own.
		const LangSheet *sheet = nullptr;
		const Vector<LangColorSpan> *colors = nullptr;
		int sheet_index = 0; // In doc->get_sheets().
		int64_t unit = 0;
		HashMap<int, Vector<int>> reachable;
	};
	Vector<SheetRef> refs;
	{
		struct Unit {
			int64_t position = 0;
			int sub = 0; // 0 a link, an @import; 1 the page's own sheet.
			int tie = 0;
			int ref = 0;
		};
		Vector<Unit> units;
		for (int i = 0; i < p_doc.get_sheets().size(); i++) {
			const LangSheet &sheet = p_doc.get_sheets()[i];
			if (sheet.declarations_only) {
				continue;
			}
			SheetRef r;
			r.doc = &p_doc;
			r.sheet = &sheet;
			r.colors = &p_colors;
			r.sheet_index = i;
			Unit u;
			u.position = sheet.base;
			u.sub = 1;
			u.ref = refs.size();
			units.push_back(u);
			refs.push_back(r);
		}
		for (int l = 0; l < p_linked.size(); l++) {
			const LangLinkedSheet &linked = p_linked[l];
			if (linked.document.is_null()) {
				continue;
			}
			for (int i = 0; i < linked.document->get_sheets().size(); i++) {
				const LangSheet &sheet = linked.document->get_sheets()[i];
				if (sheet.declarations_only) {
					continue;
				}
				SheetRef r;
				r.doc = linked.document.ptr();
				r.linked = l;
				r.sheet = &sheet;
				r.colors = &linked.colors;
				r.sheet_index = i;
				Unit u;
				u.position = linked.link.position;
				u.sub = 0;
				u.tie = linked.link.tie;
				u.ref = refs.size();
				units.push_back(u);
				refs.push_back(r);
			}
		}
		struct UnitLess {
			bool operator()(const Unit &a, const Unit &b) const {
				if (a.position != b.position) {
					return a.position < b.position;
				}
				if (a.sub != b.sub) {
					return a.sub < b.sub;
				}
				return a.tie < b.tie;
			}
		};
		units.sort_custom<UnitLess>();
		for (int rank = 0; rank < units.size(); rank++) {
			refs.write[units[rank].ref].unit = rank;
		}
		for (int i = 0; i < refs.size(); i++) {
			SheetRef &r = refs.write[i];
			Vector<int> chain;
			for (const int top : r.sheet->data.top_level) {
				collect_reachable_rules(r.sheet->data, top, chain, r.reachable);
			}
		}
	}
	// The rules that set a colour or a background, with the declaration that wins in each.
	struct Candidate {
		int ref = -1;
		int rule = -1;
		int64_t order = 0;
		const LangColorSpan *span = nullptr;
		const Vector<int> *media = nullptr; // The @media rules around it.
	};
	Vector<Candidate> texts;
	Vector<Candidate> backgrounds;
	for (int ri = 0; ri < refs.size(); ri++) {
		const SheetRef &ref = refs[ri];
		for (const LangColorSpan &s : *ref.colors) {
			// A span belongs to a sheet by index into its document's sheets.
			if (s.sheet != ref.sheet_index || s.rule < 0 || !s.direct || s.rule >= ref.sheet->data.rules.size()) {
				continue;
			}
			const Vector<int> *media = ref.reachable.getptr(s.rule);
			if (!media || ref.sheet->data.rules[s.rule].selectors.selectors.is_empty()) {
				continue;
			}
			const bool is_text = s.property == "color";
			const bool is_background = s.property == "background-color" || s.property == "background";
			if (!is_text && !is_background) {
				continue;
			}
			Vector<Candidate> &list = is_text ? texts : backgrounds;
			Candidate c;
			c.ref = ri;
			c.rule = s.rule;
			c.order = (ref.unit << 32) | int64_t(MAX(0, s.range.begin));
			c.span = &s;
			c.media = media;
			// Spans are in position order: the later declaration of the property in a rule replaces the earlier.
			bool replaced = false;
			for (int i = 0; i < list.size(); i++) {
				if (list[i].ref == c.ref && list[i].rule == c.rule) {
					list.write[i] = c;
					replaced = true;
					break;
				}
			}
			if (!replaced) {
				list.push_back(c);
			}
		}
	}
	if (texts.is_empty() || backgrounds.is_empty() || texts.size() + backgrounds.size() > 600) {
		return out;
	}
	Dom dom;
	if (html_parse_document(p_doc.get_text(), dom) != OK || dom.size() > (uint32_t)p_max_elements * 2) {
		return out;
	}

	// The environments an @media condition is asked of. The first is the page as it opens; a later one is only looked at when a rule
	// of an @media rule that matches in it does not in the first.
	struct Environment {
		MediaEnvironment env;
		String note;
	};
	Vector<Environment> environments;
	{
		Environment base;
		environments.push_back(base);
		Environment dark;
		dark.env.prefers_dark = true;
		dark.note = " in dark mode";
		environments.push_back(dark);
		Environment narrow;
		narrow.env.viewport_size = Vector2(390, 844);
		narrow.note = " on a narrow screen";
		environments.push_back(narrow);
	}
	const auto applies = [&](const Candidate &p_candidate, const MediaEnvironment &p_env) {
		for (const int media : *p_candidate.media) {
			if (!css_media_query_matches(refs[p_candidate.ref].sheet->data.rules[media].at().prelude, p_env)) {
				return false;
			}
		}
		return true;
	};

	// The text colours already warned about, by file and the start of their range.
	const auto text_key = [&](const Candidate &p_candidate) {
		return (int64_t(refs[p_candidate.ref].linked + 1) << 32) | int64_t(p_candidate.span->range.begin);
	};
	HashSet<int64_t> reported;
	for (const LangDiagnostic &d : p_known) {
		reported.insert(int64_t(d.range.begin));
	}
	const auto selector_of = [&](const SheetRef &p_ref, const CssRule &p_rule) {
		return p_rule.prelude_span.is_valid() && p_rule.prelude_span.end <= p_ref.sheet->data.source.length() ? p_ref.sheet->data.source.substr(p_rule.prelude_span.begin, p_rule.prelude_span.end - p_rule.prelude_span.begin).strip_edges() : String();
	};

	Vector<bool> in_base_texts;
	Vector<bool> in_base_backgrounds;
	for (int e = 0; e < environments.size(); e++) {
		const MediaEnvironment &env = environments[e].env;
		Vector<Candidate> env_texts;
		Vector<Candidate> env_backgrounds;
		Vector<bool> text_in;
		Vector<bool> background_in;
		for (const Candidate &c : texts) {
			const bool in = applies(c, env);
			text_in.push_back(in);
			if (in) {
				env_texts.push_back(c);
			}
		}
		for (const Candidate &c : backgrounds) {
			const bool in = applies(c, env);
			background_in.push_back(in);
			if (in) {
				env_backgrounds.push_back(c);
			}
		}
		if (e == 0) {
			in_base_texts = text_in;
			in_base_backgrounds = background_in;
		} else if (text_in == in_base_texts && background_in == in_base_backgrounds) {
			continue; // The same rules apply: nothing new to see.
		}
		if (env_texts.is_empty() || env_backgrounds.is_empty()) {
			continue;
		}

		// Which candidate wins for an element: the highest specificity of a matching selector, then the later in the cascade.
		const auto winner = [&](const Vector<Candidate> &p_list, NodeId p_element) -> const Candidate * {
			const Candidate *best = nullptr;
			uint32_t best_specificity = 0;
			for (const Candidate &c : p_list) {
				uint32_t specificity = 0;
				bool matched = false;
				for (const Selector &selector : refs[c.ref].sheet->data.rules[c.rule].selectors.selectors) {
					if (selector.pseudo_element == PSEUDO_ELEMENT_NONE && (!matched || selector.specificity > specificity) && css_selector_matches(selector, dom, p_element)) {
						matched = true;
						specificity = selector.specificity;
					}
				}
				if (matched && (!best || specificity > best_specificity || (specificity == best_specificity && c.order > best->order))) {
					best = &c;
					best_specificity = specificity;
				}
			}
			return best;
		};

		struct Resolved {
			const Candidate *text = nullptr;
			const Candidate *background = nullptr;
			bool background_unknown = false; // The nearest background is not opaque: nothing can be said below it.
		};
		HashMap<NodeId, Resolved> resolved;
		int elements = 0;
		// Documents order puts a parent before its children, so the parent's answer is there when the child asks.
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (!dom.is_alive(i)) {
				continue;
			}
			const Node &n = dom.get(i);
			if (n.type != NODE_ELEMENT) {
				continue;
			}
			if (++elements > p_max_elements) {
				return Vector<LangDiagnostic>();
			}
			Resolved r;
			if (n.parent != INVALID_NODE && resolved.has(n.parent)) {
				r = resolved[n.parent];
			}
			if (const Candidate *t = winner(env_texts, i)) {
				r.text = t;
			}
			if (const Candidate *b = winner(env_backgrounds, i)) {
				r.background = b;
				r.background_unknown = b->span->color.a < 0.9995f;
			}
			resolved[i] = r;
			if (!r.text || !r.background || r.background_unknown || (r.text->ref == r.background->ref && r.text->rule == r.background->rule)) {
				continue;
			}
			if (reported.has(text_key(*r.text))) {
				continue;
			}
			// Only an element with text of its own shows its colour.
			bool has_text = false;
			for (NodeId c = n.first_child; c != INVALID_NODE && !has_text; c = dom.get(c).next_sibling) {
				const Node &child = dom.get(c);
				has_text = child.type == NODE_TEXT && !child.text.strip_edges().is_empty();
			}
			if (!has_text) {
				continue;
			}
			const LangColorSpan &text = *r.text->span;
			const LangColorSpan &background = *r.background->span;
			Color foreground = text.color;
			if (foreground.a < 0.9995f) {
				foreground = background.color.lerp(Color(foreground.r, foreground.g, foreground.b, 1.0f), foreground.a);
			}
			const SheetRef &text_ref = refs[r.text->ref];
			const SheetRef &background_ref = refs[r.background->ref];
			const CssRule &text_rule = text_ref.sheet->data.rules[r.text->rule];
			const bool large = large_text(text_rule);
			const double needed = lang_contrast_threshold(large);
			const double ratio = lang_contrast_ratio(foreground, background.color);
			if (ratio + 1e-9 >= needed) {
				continue;
			}
			const CssRule &background_rule = background_ref.sheet->data.rules[r.background->rule];
			String background_where = selector_of(background_ref, background_rule);
			if (background_ref.linked >= 0) {
				background_where += " in " + p_linked[background_ref.linked].link.path.get_file();
			}
			LangDiagnostic d;
			d.severity = SEVERITY_WARNING;
			d.code = "css.low-contrast";
			d.message = vformat("Low contrast: %s text on the %s background of %s (on <%s>) is %s:1 (WCAG AA needs %s:1%s)%s.", text.text, background.text, background_where, String(n.tag), trim_number(Math::floor(ratio * 100.0) / 100.0, 2), trim_number(needed, 1), large ? " for large text" : "", environments[e].note);
			d.property = "color";
			d.selector = selector_of(text_ref, text_rule);
			if (text_ref.linked < 0) {
				d.range = text.range;
				d.value = text.text;
			} else {
				// A colour in another file has no place in this text: the warning is on the link, which says where the colour is.
				const LangSheetLink &link = p_linked[text_ref.linked].link;
				d.range = link.range;
				d.value = p_doc.get_text_in(link.range);
				d.message += vformat(" The text colour is %s in %s, line %d.", text.text, link.path.get_file(), text_ref.doc->get_lines().position_at(text.range.begin).line + 1);
			}
			out.push_back(d);
			reported.insert(text_key(*r.text)); // One warning for a text colour, however many elements it fails on.
		}
	}
	return out;
}

} // namespace HtmlUI
