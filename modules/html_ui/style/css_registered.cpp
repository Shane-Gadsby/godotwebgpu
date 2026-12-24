/**************************************************************************/
/*  css_registered.cpp                                                    */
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

#include "core/templates/hash_map.h"
#include "core/templates/safe_refcount.h"

#include <stdio.h>

// Registered custom properties (@property, CSS Properties and Values API Level 1): the `syntax` descriptor, matching a value
// against it into a computed value (as tokens, so var() substitution and the property parsers keep reading tokens), and the
// interpolation of those values for transitions and @keyframes.

namespace HtmlUI {

namespace {

// ---- Syntax strings ----

bool is_ident_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

bool is_ident_char(char32_t c) {
	return is_ident_start(c) || (c >= '0' && c <= '9') || c == '-';
}

bool is_valid_ident(const String &p_text) {
	const int n = p_text.length();
	if (n == 0) {
		return false;
	}
	int i = 0;
	if (p_text[0] == '-') {
		if (n == 1 || !(is_ident_start(p_text[1]) || p_text[1] == '-')) {
			return false;
		}
		i = 2;
	} else if (!is_ident_start(p_text[0])) {
		return false;
	}
	for (; i < n; i++) {
		if (!is_ident_char(p_text[i])) {
			return false;
		}
	}
	return true;
}

bool is_css_wide_name(const String &p_ident) {
	String l = p_ident.to_lower();
	return l == "initial" || l == "inherit" || l == "unset" || l == "revert" || l == "revert-layer" || l == "default";
}

bool is_space(char32_t c) {
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

struct DataTypeName {
	const char *name;
	CssSyntaxComponent::Type type;
};

const DataTypeName DATA_TYPES[] = {
	{ "length", CssSyntaxComponent::LENGTH },
	{ "number", CssSyntaxComponent::NUMBER },
	{ "percentage", CssSyntaxComponent::PERCENTAGE },
	{ "length-percentage", CssSyntaxComponent::LENGTH_PERCENTAGE },
	{ "color", CssSyntaxComponent::COLOR },
	{ "image", CssSyntaxComponent::IMAGE },
	{ "url", CssSyntaxComponent::URL },
	{ "integer", CssSyntaxComponent::INTEGER },
	{ "angle", CssSyntaxComponent::ANGLE },
	{ "time", CssSyntaxComponent::TIME },
	{ "resolution", CssSyntaxComponent::RESOLUTION },
	{ "transform-function", CssSyntaxComponent::TRANSFORM_FUNCTION },
	{ "transform-list", CssSyntaxComponent::TRANSFORM_LIST },
	{ "custom-ident", CssSyntaxComponent::CUSTOM_IDENT },
};

// ---- Typed values ----

// One matched item of a value, kept typed so that it can be serialised canonically and interpolated.
struct RegItem {
	enum Kind : uint8_t {
		NUMBER,
		INTEGER,
		LENGTH, // num = px
		PERCENT, // num = percent
		LENGTH_PERCENT, // length
		COLOR,
		ANGLE, // num = degrees
		TIME, // num = seconds
		RESOLUTION, // num = dppx
		RAW, // Anything kept as written: keywords, urls, images, transforms.
	};
	Kind kind = RAW;
	double num = 0.0;
	Length length;
	Color color;
	bool current_color = false;
	String raw;
};

struct RegValue {
	int component = -1; // The syntax alternative that matched.
	CssSyntaxComponent::Multiplier multiplier = CssSyntaxComponent::MULT_NONE;
	Vector<RegItem> items;
};

String num_text(double p_value) {
	if (Math::is_nan(p_value) || Math::is_inf(p_value)) {
		return css_format_number(p_value);
	}
	double r = Math::round(p_value);
	if (Math::abs(p_value - r) < 1e-9 && Math::abs(r) < 1e15) {
		return String::num_int64((int64_t)r);
	}
	char buf[64];
	snprintf(buf, sizeof(buf), "%.9g", p_value);
	return String(buf);
}

String color_text(const Color &p_color, bool p_exact) {
	if (!p_exact) {
		return css_serialize_color(p_color);
	}
	String s = "rgb(" + num_text(p_color.r * 255.0) + " " + num_text(p_color.g * 255.0) + " " + num_text(p_color.b * 255.0);
	if (p_color.a < 1.0f) {
		s += " / " + num_text(p_color.a);
	}
	return s + ")";
}

bool calc_has_percent(const CalcNode *p_node) {
	if (!p_node) {
		return false;
	}
	if (p_node->op == CalcNode::OP_LEAF) {
		return p_node->pct != 0.0f;
	}
	for (int i = 0; i < p_node->args.size(); i++) {
		if (calc_has_percent(p_node->args[i].ptr())) {
			return true;
		}
	}
	return false;
}

String length_text(const Length &p_length) {
	if (p_length.calc.is_valid()) {
		const CalcNode *n = Object::cast_to<CalcNode>(p_length.calc.ptr());
		return "calc(" + n->to_text() + ")";
	}
	if (p_length.percent == 0.0f) {
		return num_text(p_length.px) + "px";
	}
	if (p_length.px == 0.0f) {
		return num_text(p_length.percent) + "%";
	}
	return "calc(" + num_text(p_length.px) + "px + " + num_text(p_length.percent) + "%)";
}

String item_text(const RegItem &p_item, bool p_exact) {
	switch (p_item.kind) {
		case RegItem::NUMBER:
		case RegItem::INTEGER:
			return num_text(p_item.num);
		case RegItem::LENGTH:
			return num_text(p_item.num) + "px";
		case RegItem::PERCENT:
			return num_text(p_item.num) + "%";
		case RegItem::LENGTH_PERCENT:
			return length_text(p_item.length);
		case RegItem::COLOR:
			return p_item.current_color ? String("currentcolor") : color_text(p_item.color, p_exact);
		case RegItem::ANGLE:
			return num_text(p_item.num) + "deg";
		case RegItem::TIME:
			return num_text(p_item.num) + "s";
		case RegItem::RESOLUTION:
			return num_text(p_item.num) + "dppx";
		case RegItem::RAW:
			return p_item.raw;
	}
	return String();
}

String value_text(const RegValue &p_value, bool p_exact) {
	String s;
	const char *sep = p_value.multiplier == CssSyntaxComponent::MULT_COMMA ? ", " : " ";
	for (int i = 0; i < p_value.items.size(); i++) {
		if (i > 0) {
			s += sep;
		}
		s += item_text(p_value.items[i], p_exact);
	}
	return s;
}

SafeNumeric<uint64_t> value_tokenisations, value_token_asks;

// The tokens of a computed value's text. A registered property's value goes through its text on every compute (the same text for every
// element the rule reaches), so the tokens of the texts seen lately are kept, and a text is tokenised once.
void tokens_from_text(const String &p_text, CssTokenList &r_out) {
	static thread_local HashMap<String, CssTokenList> recent;
	value_token_asks.increment();
	if (const CssTokenList *known = recent.getptr(p_text)) {
		r_out = *known;
		return;
	}
	r_out.clear();
	value_tokenisations.increment();
	css_tokenize(p_text, r_out);
	while (!r_out.is_empty() && (r_out[r_out.size() - 1].type == CSS_TOKEN_EOF || r_out[r_out.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		r_out.resize(r_out.size() - 1);
	}
	if (recent.size() >= 512) {
		recent.clear(); // (a page that computes more different values than this is not helped, and holds none of them)
	}
	recent.insert(p_text, r_out);
}

// Matches one item of a component at the reader's position (no multiplier). Advances the reader on success.
bool match_item(TokenReader &r, const CssSyntaxComponent &p_comp, const StyleContext &p_ctx, RegItem &r_item) {
	r.skip_ws();
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	const int start = r.i;
	switch (p_comp.type) {
		case CssSyntaxComponent::IDENT:
			if (k->type == CSS_TOKEN_IDENT && k->value == p_comp.ident) {
				r_item.kind = RegItem::RAW;
				r_item.raw = k->value;
				r.next();
				return true;
			}
			return false;
		case CssSyntaxComponent::CUSTOM_IDENT:
			if (k->type == CSS_TOKEN_IDENT && !is_css_wide_name(k->value)) {
				r_item.kind = RegItem::RAW;
				r_item.raw = k->value;
				r.next();
				return true;
			}
			return false;
		case CssSyntaxComponent::LENGTH: {
			Length l;
			if (!css_parse_length_percentage(r, p_ctx, l, LP_NO_PERCENT) || l.kind != Length::FIXED) {
				return false;
			}
			if (l.calc.is_valid() && calc_has_percent(Object::cast_to<CalcNode>(l.calc.ptr()))) {
				return false;
			}
			r_item.kind = RegItem::LENGTH;
			r_item.num = l.calc.is_valid() ? l.resolve(0.0f) : l.px;
			return true;
		}
		case CssSyntaxComponent::PERCENTAGE: {
			if (k->type == CSS_TOKEN_PERCENTAGE) {
				r_item.kind = RegItem::PERCENT;
				r_item.num = k->number;
				r.next();
				return true;
			}
			if (k->type == CSS_TOKEN_FUNCTION) {
				CalcValue v;
				if (css_parse_calc(r, p_ctx, v) && v.type == CalcValue::LENGTH_PERCENT && !v.has_length && v.is_linear()) {
					r_item.kind = RegItem::PERCENT;
					r_item.num = v.pct;
					return true;
				}
			}
			return false;
		}
		case CssSyntaxComponent::LENGTH_PERCENTAGE: {
			Length l;
			if (!css_parse_length_percentage(r, p_ctx, l, 0) || l.kind != Length::FIXED) {
				return false;
			}
			r_item.kind = RegItem::LENGTH_PERCENT;
			r_item.length = l;
			return true;
		}
		case CssSyntaxComponent::NUMBER: {
			double d = 0.0;
			if (!css_parse_number(r, p_ctx, d)) {
				return false;
			}
			r_item.kind = RegItem::NUMBER;
			r_item.num = d;
			return true;
		}
		case CssSyntaxComponent::INTEGER: {
			int d = 0;
			if (!css_parse_integer(r, p_ctx, d)) {
				return false;
			}
			r_item.kind = RegItem::INTEGER;
			r_item.num = d;
			return true;
		}
		case CssSyntaxComponent::COLOR: {
			const bool current = k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "currentcolor");
			Color c;
			if (!css_parse_color(r, p_ctx, c)) {
				return false;
			}
			if (!current && k->type == CSS_TOKEN_FUNCTION) {
				// A colour function that reads currentcolor (color-mix(), a relative colour) cannot be computed yet: keep it as written,
				// so it resolves where the property is used, against that element's colour.
				bool reads_current = false;
				for (int i = start; i < r.i; i++) {
					reads_current = reads_current || (r.t[i].type == CSS_TOKEN_IDENT && css_ascii_eq(r.t[i].value, "currentcolor"));
				}
				if (reads_current) {
					r_item.kind = RegItem::RAW;
					// (Written as Chrome writes a computed mix: its colours as rgb(), the percentages completed.)
					r_item.raw = css_serialize_color_mix(r.t + start, r.i - start, true);
					if (r_item.raw.is_empty()) {
						r_item.raw = css_serialize_tokens(r.t + start, r.i - start);
					}
					return true;
				}
			}
			r_item.kind = RegItem::COLOR;
			r_item.color = c;
			r_item.current_color = current;
			return true;
		}
		case CssSyntaxComponent::ANGLE: {
			double d = 0.0;
			if (!css_parse_angle(r, p_ctx, d, false)) {
				return false;
			}
			r_item.kind = RegItem::ANGLE;
			r_item.num = d;
			return true;
		}
		case CssSyntaxComponent::TIME: {
			double d = 0.0;
			if (!css_parse_time(r, p_ctx, d)) {
				return false;
			}
			r_item.kind = RegItem::TIME;
			r_item.num = d;
			return true;
		}
		case CssSyntaxComponent::RESOLUTION: {
			if (k->type != CSS_TOKEN_DIMENSION) {
				return false;
			}
			String u = k->value.to_lower();
			double f = 0.0;
			if (u == "dppx" || u == "x") {
				f = 1.0;
			} else if (u == "dpi") {
				f = 1.0 / 96.0;
			} else if (u == "dpcm") {
				f = 2.54 / 96.0;
			} else {
				return false;
			}
			r_item.kind = RegItem::RESOLUTION;
			r_item.num = k->number * f;
			r.next();
			return true;
		}
		case CssSyntaxComponent::URL: {
			String url;
			if (!css_parse_url(r, p_ctx, url)) {
				return false;
			}
			r_item.kind = RegItem::RAW;
			r_item.raw = css_serialize_tokens(r.t + start, r.i - start);
			return true;
		}
		case CssSyntaxComponent::IMAGE: {
			if (k->type == CSS_TOKEN_IDENT) {
				return false;
			}
			BackgroundLayer layer;
			if (!css_parse_image(r, p_ctx, layer)) {
				return false;
			}
			r_item.kind = RegItem::RAW;
			r_item.raw = css_serialize_tokens(r.t + start, r.i - start);
			return true;
		}
		case CssSyntaxComponent::TRANSFORM_FUNCTION:
		case CssSyntaxComponent::TRANSFORM_LIST: {
			if (k->type != CSS_TOKEN_FUNCTION) {
				return false;
			}
			Vector<TransformFunction> list;
			if (p_comp.type == CssSyntaxComponent::TRANSFORM_FUNCTION) {
				// Exactly one function: read it on its own.
				TokenReader one = r.rest();
				TokenReader inner;
				if (!one.enter_block(inner)) {
					return false;
				}
				TokenReader again(r.t + r.i, one.i);
				if (!css_parse_transform_list(again, p_ctx, list) || list.size() != 1 || !again.at_end()) {
					return false;
				}
				r.i += one.i;
			} else {
				if (!css_parse_transform_list(r, p_ctx, list) || list.is_empty()) {
					return false;
				}
			}
			r_item.kind = RegItem::RAW;
			r_item.raw = css_serialize_tokens(r.t + start, r.i - start);
			return true;
		}
	}
	return false;
}

bool match_component(const CssTokenList &p_value, const CssSyntaxComponent &p_comp, int p_index, const StyleContext &p_ctx, RegValue &r_out) {
	r_out = RegValue();
	r_out.component = p_index;
	r_out.multiplier = p_comp.multiplier;
	TokenReader r(p_value);
	if (p_comp.multiplier == CssSyntaxComponent::MULT_NONE) {
		RegItem item;
		if (!match_item(r, p_comp, p_ctx, item) || !r.at_end()) {
			return false;
		}
		r_out.items.push_back(item);
		return true;
	}
	if (p_comp.multiplier == CssSyntaxComponent::MULT_SPACE) {
		while (!r.at_end()) {
			RegItem item;
			if (!match_item(r, p_comp, p_ctx, item)) {
				return false;
			}
			r_out.items.push_back(item);
		}
		return !r_out.items.is_empty();
	}
	// Comma separated.
	if (r.at_end()) {
		return false;
	}
	while (true) {
		RegItem item;
		if (!match_item(r, p_comp, p_ctx, item)) {
			return false;
		}
		r_out.items.push_back(item);
		if (r.at_end()) {
			return true;
		}
		if (!r.accept(CSS_TOKEN_COMMA)) {
			return false;
		}
	}
}

bool match_syntax(const CssSyntax &p_syntax, const CssTokenList &p_value, const StyleContext &p_ctx, RegValue &r_out) {
	for (int i = 0; i < p_syntax.components.size(); i++) {
		if (match_component(p_value, p_syntax.components[i], i, p_ctx, r_out)) {
			return true;
		}
	}
	return false;
}

StyleContext scratch_context(ComputedStyle &r_style) {
	StyleContext c;
	c.style = &r_style;
	return c;
}

RegItem lerp_item(const RegItem &a, const RegItem &b, double t, const Color &p_current, bool &r_ok) {
	RegItem r = a;
	switch (a.kind) {
		case RegItem::NUMBER:
		case RegItem::LENGTH:
		case RegItem::PERCENT:
		case RegItem::ANGLE:
		case RegItem::TIME:
		case RegItem::RESOLUTION:
			r.num = a.num + (b.num - a.num) * t;
			break;
		case RegItem::INTEGER:
			r.num = Math::round(a.num + (b.num - a.num) * t);
			break;
		case RegItem::LENGTH_PERCENT:
			r.length = css_lerp_length(a.length, b.length, t);
			break;
		case RegItem::COLOR: {
			const Color ca = a.current_color ? p_current : a.color;
			const Color cb = b.current_color ? p_current : b.color;
			r.color = css_lerp_color(ca, cb, t);
			r.current_color = false;
			break;
		}
		case RegItem::RAW:
			r_ok = false;
			break;
	}
	return r;
}

// Raw items that are transforms interpolate through the transform lists.
bool lerp_transform_raw(const String &p_a, const String &p_b, double t, String &r_out) {
	ComputedStyle scratch;
	StyleContext ctx = scratch_context(scratch);
	Vector<TransformFunction> fa, fb, out;
	{
		CssTokenList ta, tb;
		tokens_from_text(p_a, ta);
		tokens_from_text(p_b, tb);
		TokenReader ra(ta), rb(tb);
		if (!css_parse_transform_list(ra, ctx, fa) || !css_parse_transform_list(rb, ctx, fb) || fa.is_empty() || fb.is_empty()) {
			return false;
		}
	}
	if (!css_lerp_transforms(fa, fb, t, out)) {
		return false;
	}
	ComputedStyle holder;
	holder.transform = out;
	r_out = css_serialize_property(CSS_PROP_TRANSFORM, holder);
	return true;
}

} // namespace

uint64_t css_registered_value_tokenise_count() {
	return value_tokenisations.get();
}

uint64_t css_registered_value_token_asks() {
	return value_token_asks.get();
}

bool css_parse_syntax(const String &p_text, CssSyntax &r_syntax) {
	r_syntax = CssSyntax();
	String text = p_text.strip_edges();
	if (text == "*") {
		r_syntax.universal = true;
		return true;
	}
	if (text.is_empty()) {
		return false;
	}
	r_syntax.universal = false;
	Vector<String> parts = text.split("|", true);
	for (const String &raw : parts) {
		String part = raw.strip_edges();
		if (part.is_empty()) {
			return false;
		}
		CssSyntaxComponent comp;
		if (part[0] == '<') {
			const int close = part.find(">");
			if (close < 0) {
				return false;
			}
			const String name = part.substr(1, close - 1);
			bool found = false;
			for (const DataTypeName &d : DATA_TYPES) {
				if (name == d.name) {
					comp.type = d.type;
					found = true;
					break;
				}
			}
			if (!found) {
				return false;
			}
			const String rest = part.substr(close + 1);
			if (rest == "+") {
				comp.multiplier = CssSyntaxComponent::MULT_SPACE;
			} else if (rest == "#") {
				comp.multiplier = CssSyntaxComponent::MULT_COMMA;
			} else if (!rest.is_empty()) {
				return false;
			}
			if (comp.type == CssSyntaxComponent::TRANSFORM_LIST && comp.multiplier != CssSyntaxComponent::MULT_NONE) {
				return false;
			}
		} else {
			for (int i = 0; i < part.length(); i++) {
				if (is_space(part[i])) {
					return false;
				}
			}
			if (!is_valid_ident(part) || is_css_wide_name(part)) {
				return false;
			}
			comp.type = CssSyntaxComponent::IDENT;
			comp.ident = part;
		}
		r_syntax.components.push_back(comp);
	}
	return !r_syntax.components.is_empty();
}

bool css_syntax_compute(const CssSyntax &p_syntax, const CssTokenList &p_value, const StyleContext &p_ctx, CssTokenList &r_computed) {
	if (p_syntax.universal) {
		r_computed = p_value;
		return true;
	}
	RegValue v;
	if (!match_syntax(p_syntax, p_value, p_ctx, v)) {
		return false;
	}
	tokens_from_text(value_text(v, false), r_computed);
	return true;
}

// Chrome 159 counts `currentcolor` as independent (a <color> keeps the keyword and resolves it where it is used), so it registers.
bool css_value_is_computationally_independent(const CssTokenList &p_value) {
	for (int i = 0; i < p_value.size(); i++) {
		const CssToken &t = p_value[i];
		if (t.type == CSS_TOKEN_FUNCTION) {
			const String f = t.value.to_lower();
			if (f == "var" || f == "env" || f == "attr") {
				return false;
			}
		} else if (t.type == CSS_TOKEN_DIMENSION) {
			const String u = t.value.to_lower();
			static const char *relative[] = { "em", "ex", "ch", "ic", "lh", "cap", "rem", "rex", "rch", "ric", "rlh", "rcap", "cqw", "cqh", "cqi", "cqb", "cqmin", "cqmax" };
			for (const char *rel : relative) {
				if (u == rel) {
					return false;
				}
			}
		}
	}
	return true;
}

bool css_value_is_valid_universal(const CssTokenList &p_value) {
	int depth = 0;
	bool any = false;
	for (int i = 0; i < p_value.size(); i++) {
		const CssToken &t = p_value[i];
		switch (t.type) {
			case CSS_TOKEN_WHITESPACE:
				continue;
			case CSS_TOKEN_FUNCTION:
			case CSS_TOKEN_OPEN_PAREN:
			case CSS_TOKEN_OPEN_SQUARE:
			case CSS_TOKEN_OPEN_CURLY:
				depth++;
				break;
			case CSS_TOKEN_CLOSE_PAREN:
			case CSS_TOKEN_CLOSE_SQUARE:
			case CSS_TOKEN_CLOSE_CURLY:
				if (--depth < 0) {
					return false;
				}
				break;
			case CSS_TOKEN_SEMICOLON:
			case CSS_TOKEN_BAD_STRING:
			case CSS_TOKEN_BAD_URL:
				if (t.type != CSS_TOKEN_SEMICOLON || depth == 0) {
					return false;
				}
				break;
			case CSS_TOKEN_DELIM:
				if (depth == 0 && t.value == "!") {
					return false;
				}
				break;
			default:
				break;
		}
		any = true;
	}
	if (depth != 0) {
		return false;
	}
	// A CSS-wide keyword on its own is not a value.
	int n = 0;
	const CssToken *only = nullptr;
	for (int i = 0; i < p_value.size(); i++) {
		if (p_value[i].type != CSS_TOKEN_WHITESPACE) {
			n++;
			only = &p_value[i];
		}
	}
	if (n == 1 && only->type == CSS_TOKEN_IDENT && (css_ascii_eq(only->value, "inherit") || css_ascii_eq(only->value, "initial") || css_ascii_eq(only->value, "unset") || css_ascii_eq(only->value, "revert") || css_ascii_eq(only->value, "revert-layer"))) {
		return false;
	}
	return any;
}

bool css_value_has_font_relative_units(const CssTokenList &p_value) {
	for (int i = 0; i < p_value.size(); i++) {
		const CssToken &t = p_value[i];
		if (t.type == CSS_TOKEN_DIMENSION) {
			const String u = t.value.to_lower();
			static const char *relative[] = { "em", "ex", "ch", "ic", "lh", "cap" };
			for (const char *rel : relative) {
				if (u == rel) {
					return true;
				}
			}
		}
	}
	return false;
}

struct CssSyntaxLerp::Data {
	bool discrete = true; // the pair does not mix: the first of the two before the halfway, the second after
	CssTokenList from;
	CssTokenList to;
	RegValue a;
	RegValue b;
	bool transform = false; // the matched alternative is a transform function or list: its raw items mix through the transform lists
};

static SafeNumeric<uint64_t> syntax_lerp_sets;

uint64_t css_syntax_lerp_set_count() {
	return syntax_lerp_sets.get();
}

CssSyntaxLerp::CssSyntaxLerp() {
	data = memnew(Data);
}

CssSyntaxLerp::~CssSyntaxLerp() {
	memdelete(data);
}

void CssSyntaxLerp::set(const CssSyntax &p_syntax, const CssTokenList &p_from, const CssTokenList &p_to) {
	data->from = p_from;
	data->to = p_to;
	data->discrete = true;
	if (p_syntax.universal) {
		return;
	}
	syntax_lerp_sets.increment();
	ComputedStyle scratch;
	StyleContext ctx = scratch_context(scratch);
	RegValue a, b;
	if (!match_syntax(p_syntax, p_from, ctx, a) || !match_syntax(p_syntax, p_to, ctx, b) || a.component != b.component || a.items.size() != b.items.size()) {
		return;
	}
	const CssSyntaxComponent::Type type = p_syntax.components[a.component].type;
	data->transform = type == CssSyntaxComponent::TRANSFORM_FUNCTION || type == CssSyntaxComponent::TRANSFORM_LIST;
	data->a = a;
	data->b = b;
	data->discrete = false;
}

void CssSyntaxLerp::at(double p_t, const Color &p_current, CssTokenList &r_out) const {
	const Data &d = *data;
	auto discrete = [&]() {
		r_out = p_t < 0.5 ? d.from : d.to;
	};
	if (d.discrete) {
		discrete();
		return;
	}
	RegValue out;
	out.component = d.a.component;
	out.multiplier = d.a.multiplier;
	for (int i = 0; i < d.a.items.size(); i++) {
		if (d.a.items[i].kind == RegItem::RAW) {
			if (d.transform) {
				String text;
				if (!lerp_transform_raw(d.a.items[i].raw, d.b.items[i].raw, p_t, text)) {
					discrete();
					return;
				}
				RegItem item;
				item.kind = RegItem::RAW;
				item.raw = text;
				out.items.push_back(item);
				continue;
			}
			discrete();
			return;
		}
		bool ok = true;
		out.items.push_back(lerp_item(d.a.items[i], d.b.items[i], p_t, p_current, ok));
		if (!ok) {
			discrete();
			return;
		}
	}
	tokens_from_text(value_text(out, true), r_out);
}

void css_syntax_interpolate(const CssSyntax &p_syntax, const CssTokenList &p_from, const CssTokenList &p_to, double p_t, const Color &p_current, CssTokenList &r_out) {
	Ref<CssSyntaxLerp> lerp;
	lerp.instantiate();
	lerp->set(p_syntax, p_from, p_to);
	lerp->at(p_t, p_current, r_out);
}

} // namespace HtmlUI
