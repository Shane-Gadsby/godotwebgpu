/**************************************************************************/
/*  css_value_parse.cpp                                                   */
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

#include "core/math/math_funcs.h"
#include "core/templates/safe_refcount.h"

#include <cstdio>

// Numbers, lengths, calc(), angles, times, positions, urls, easing functions, shadows and transforms.

namespace HtmlUI {

static SafeNumeric<uint32_t> viewport_reads;

uint32_t css_viewport_read_count() {
	return viewport_reads.get();
}

void css_note_viewport_read() {
	viewport_reads.increment();
}

static SafeNumeric<uint32_t> font_metric_reads;

uint32_t css_font_metric_read_count() {
	return font_metric_reads.get();
}

static SafeNumeric<uint32_t> viewport_height_reads;

uint32_t css_viewport_height_read_count() {
	return viewport_height_reads.get();
}

void css_note_viewport_height_read() {
	viewport_reads.increment();
	viewport_height_reads.increment();
}

// ---- Helpers ----

bool css_ascii_eq(const String &p_text, const char *p_lower) {
	int len = p_text.length();
	const char32_t *s = p_text.ptr();
	for (int i = 0; i < len; i++) {
		char c = p_lower[i];
		if (c == 0) {
			return false;
		}
		char32_t t = s[i];
		if (t >= 'A' && t <= 'Z') {
			t += 32;
		}
		if (t != (char32_t)c) {
			return false;
		}
	}
	return p_lower[len] == 0;
}

int css_find_keyword(const String &p_ident, const CssKeyword *p_table, int p_count) {
	for (int i = 0; i < p_count; i++) {
		if (css_ascii_eq(p_ident, p_table[i].name)) {
			return i;
		}
	}
	return -1;
}

bool TokenReader::enter_block(TokenReader &r_inner) {
	skip_ws();
	if (i >= n) {
		return false;
	}
	CssTokenType type = t[i].type;
	if (type != CSS_TOKEN_FUNCTION && type != CSS_TOKEN_OPEN_PAREN && type != CSS_TOKEN_OPEN_SQUARE && type != CSS_TOKEN_OPEN_CURLY) {
		return false;
	}
	int start = ++i;
	int depth = 1;
	while (i < n) {
		CssTokenType k = t[i].type;
		if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
			depth++;
		} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
			depth--;
			if (depth == 0) {
				break;
			}
		}
		i++;
	}
	r_inner = TokenReader(t + start, i - start);
	if (i < n) {
		i++; // The closing token.
	}
	return true;
}

bool TokenReader::split_comma(TokenReader &r_part) {
	skip_ws();
	if (i >= n) {
		return false;
	}
	int start = i;
	int depth = 0;
	while (i < n) {
		CssTokenType k = t[i].type;
		if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
			depth++;
		} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
			depth--;
		} else if (k == CSS_TOKEN_COMMA && depth <= 0) {
			break;
		}
		i++;
	}
	r_part = TokenReader(t + start, i - start);
	if (i < n) {
		i++; // The comma.
	}
	return true;
}

// The text css_format_number() gives, in a buffer of 64 characters. False for NaN and infinity (which it spells out in words).
static bool format_number_into(double p_value, char *r_buf, size_t p_size) {
	if (Math::is_nan(p_value) || Math::is_inf(p_value)) {
		return false;
	}
	const double r = Math::round(p_value);
	if (Math::abs(p_value - r) < 1e-9 && Math::abs(r) < 1e15) {
		snprintf(r_buf, p_size, "%lld", (long long)(int64_t)r);
		return true;
	}
	snprintf(r_buf, p_size, "%.6g", p_value);
	if (strchr(r_buf, 'e')) {
		snprintf(r_buf, p_size, "%.6f", p_value);
		if (strchr(r_buf, '.')) {
			size_t n = strlen(r_buf);
			while (n > 0 && r_buf[n - 1] == '0') {
				r_buf[--n] = 0;
			}
			if (n > 0 && r_buf[n - 1] == '.') {
				r_buf[--n] = 0;
			}
		}
	}
	if (strcmp(r_buf, "-0") == 0) {
		r_buf[0] = '0';
		r_buf[1] = 0;
	}
	return true;
}

bool css_round_number(double p_value, double &r_number, bool &r_integer) {
	char buf[64];
	if (!format_number_into(p_value, buf, sizeof(buf))) {
		return false;
	}
	char32_t wide[64];
	size_t n = 0;
	r_integer = true;
	for (; buf[n]; n++) {
		wide[n] = (char32_t)buf[n];
		if (buf[n] == '.' || buf[n] == 'e') {
			r_integer = false;
		}
	}
	wide[n] = 0;
	r_number = CLAMP(String::to_float(wide), -3.4e38, 3.4e38); // (what the tokenizer reads a number with)
	return true;
}

String css_format_number(double p_value) {
	if (Math::is_nan(p_value)) {
		return "NaN";
	}
	if (Math::is_inf(p_value)) {
		return p_value < 0 ? "-infinity" : "infinity";
	}
	char buf[64];
	format_number_into(p_value, buf, sizeof(buf));
	return String(buf);
}

// ---- Font metrics ----

static FontMetricsProvider font_metrics_provider = nullptr;

void css_set_font_metrics_provider(FontMetricsProvider p_provider) {
	font_metrics_provider = p_provider;
}

FontMetrics css_get_font_metrics(const ComputedStyle &p_style, uint32_t p_fields) {
	font_metric_reads.increment();
	FontMetrics m;
	if (font_metrics_provider && font_metrics_provider(p_style, m, p_fields)) {
		return m;
	}
	float s = p_style.font_size;
	m.ascent = s * 0.891f;
	m.descent = s * 0.216f;
	m.line_gap = 0.0f;
	m.x_height = s * 0.448f;
	m.cap_height = s * 0.662f;
	m.zero_advance = s * 0.5f;
	m.ideograph_advance = s;
	return m;
}

// ---- Calc ----

Ref<CalcNode> CalcNode::make_leaf(float p_px, float p_pct) {
	Ref<CalcNode> n;
	n.instantiate();
	n->op = OP_LEAF;
	n->px = p_px;
	n->pct = p_pct;
	return n;
}

float CalcNode::eval(float p_basis, float p_size) const {
	switch (op) {
		case OP_LEAF:
			return px + (p_basis >= 0.0f ? pct * p_basis / 100.0f : 0.0f);
		case OP_SUM:
			return args[0]->eval(p_basis, p_size) + args[1]->eval(p_basis, p_size);
		case OP_SCALE:
			return args[0]->eval(p_basis, p_size) * scale;
		case OP_MIN: {
			float r = INFINITY;
			for (const Ref<CalcNode> &a : args) {
				r = MIN(r, a->eval(p_basis, p_size));
			}
			return r;
		}
		case OP_MAX: {
			float r = -INFINITY;
			for (const Ref<CalcNode> &a : args) {
				r = MAX(r, a->eval(p_basis, p_size));
			}
			return r;
		}
		case OP_CLAMP: {
			float lo = args[0]->eval(p_basis, p_size);
			float v = args[1]->eval(p_basis, p_size);
			float hi = args[2]->eval(p_basis, p_size);
			return MAX(lo, MIN(v, hi));
		}
		case OP_SIZE:
			return p_size;
		case OP_ANCHOR:
		case OP_ANCHOR_SIZE: {
			float value = 0.0f;
			if (anchor_resolver) {
				if (op == OP_ANCHOR ? anchor_resolver->anchor(anchor_name, anchor_has_name, anchor_side, anchor_percent, value) : anchor_resolver->anchor_size(anchor_name, anchor_has_name, anchor_side, value)) {
					return value;
				}
				if (!args.is_empty()) {
					return args[0]->eval(p_basis, p_size);
				}
				anchor_resolver->failed = true;
			}
			return 0.0f;
		}
	}
	return 0.0f;
}

CalcNode::AnchorResolver *CalcNode::anchor_resolver = nullptr;

bool CalcNode::uses_anchor() const {
	if (op == OP_ANCHOR || op == OP_ANCHOR_SIZE) {
		return true;
	}
	for (const Ref<CalcNode> &a : args) {
		if (a.is_valid() && a->uses_anchor()) {
			return true;
		}
	}
	return false;
}

bool CalcNode::uses_size() const {
	if (op == OP_SIZE) {
		return true;
	}
	for (const Ref<CalcNode> &a : args) {
		if (a.is_valid() && a->uses_size()) {
			return true;
		}
	}
	return false;
}

Ref<CalcNode> CalcNode::substitute_size(const Ref<CalcNode> &p_with) const {
	if (op == OP_SIZE) {
		return p_with;
	}
	if (args.is_empty()) {
		Ref<CalcNode> same;
		same.instantiate();
		same->op = op;
		same->px = px;
		same->pct = pct;
		same->scale = scale;
		same->anchor_name = anchor_name;
		same->anchor_has_name = anchor_has_name;
		same->anchor_side = anchor_side;
		same->anchor_percent = anchor_percent;
		return same;
	}
	Ref<CalcNode> n;
	n.instantiate();
	n->op = op;
	n->px = px;
	n->pct = pct;
	n->scale = scale;
	n->anchor_name = anchor_name;
	n->anchor_has_name = anchor_has_name;
	n->anchor_side = anchor_side;
	n->anchor_percent = anchor_percent;
	for (const Ref<CalcNode> &a : args) {
		n->args.push_back(a->substitute_size(p_with));
	}
	return n;
}

static String _calc_term_text(float p_px, float p_pct) {
	if (p_px != 0.0f && p_pct != 0.0f) {
		String s = css_format_number(p_pct) + "% ";
		s += p_px < 0 ? "- " + css_format_number(-p_px) + "px" : "+ " + css_format_number(p_px) + "px";
		return s;
	}
	if (p_pct != 0.0f) {
		return css_format_number(p_pct) + "%";
	}
	return css_format_number(p_px) + "px";
}

String CalcNode::to_text() const {
	switch (op) {
		case OP_LEAF:
			return _calc_term_text(px, pct);
		case OP_SUM:
			return args[0]->to_text() + " + " + args[1]->to_text();
		case OP_SCALE:
			if (args[0]->op == OP_SIZE) {
				return "size * " + css_format_number(scale);
			}
			return "(" + args[0]->to_text() + ") * " + css_format_number(scale);
		case OP_SIZE:
			return "size";
		case OP_MIN:
		case OP_MAX:
		case OP_CLAMP: {
			String s = op == OP_MIN ? "min(" : (op == OP_MAX ? "max(" : "clamp(");
			for (int i = 0; i < args.size(); i++) {
				if (i > 0) {
					s += ", ";
				}
				s += args[i]->to_text();
			}
			return s + ")";
		}
		case OP_ANCHOR:
		case OP_ANCHOR_SIZE: {
			static const char *const names[] = { "top", "right", "bottom", "left", "start", "end", "self-start", "self-end", "center", "inside", "outside", "", "width", "height", "block", "inline", "self-block", "self-inline" };
			String s = op == OP_ANCHOR ? "anchor(" : "anchor-size(";
			if (anchor_has_name) {
				s += String(anchor_name) + " ";
			}
			s += anchor_side == ANCHOR_PERCENT ? css_format_number(anchor_percent) + "%" : String(names[anchor_side]);
			if (!args.is_empty()) {
				s += ", " + args[0]->to_text();
			}
			return s + ")";
		}
	}
	return "";
}

bool CalcNode::equal(const CalcNode *p_a, const CalcNode *p_b) {
	if (p_a == p_b) {
		return true;
	}
	if (!p_a || !p_b || p_a->op != p_b->op || p_a->px != p_b->px || p_a->pct != p_b->pct || p_a->scale != p_b->scale || p_a->args.size() != p_b->args.size() || p_a->anchor_name != p_b->anchor_name || p_a->anchor_has_name != p_b->anchor_has_name || p_a->anchor_side != p_b->anchor_side || p_a->anchor_percent != p_b->anchor_percent) {
		return false;
	}
	for (int i = 0; i < p_a->args.size(); i++) {
		if (!equal(p_a->args[i].ptr(), p_b->args[i].ptr())) {
			return false;
		}
	}
	return true;
}

static Ref<CalcNode> _calc_to_node(const CalcValue &p_v) {
	if (p_v.node.is_valid()) {
		return p_v.node;
	}
	return CalcNode::make_leaf(p_v.px, p_v.pct);
}

static CalcValue _calc_number(double p_n) {
	CalcValue v;
	v.type = CalcValue::NUMBER;
	v.number = p_n;
	return v;
}

static bool _calc_add(const CalcValue &p_a, const CalcValue &p_b, bool p_sub, CalcValue &r_out) {
	if (p_a.type != p_b.type) {
		return false;
	}
	double sign = p_sub ? -1.0 : 1.0;
	r_out = p_a;
	if (p_a.type != CalcValue::LENGTH_PERCENT) {
		r_out.number = p_a.number + sign * p_b.number;
		return true;
	}
	r_out.has_length = p_a.has_length || p_b.has_length;
	if (p_a.is_linear() && p_b.is_linear()) {
		r_out.px = p_a.px + (float)sign * p_b.px;
		r_out.pct = p_a.pct + (float)sign * p_b.pct;
		return true;
	}
	Ref<CalcNode> rhs = _calc_to_node(p_b);
	if (p_sub && p_b.is_linear()) {
		rhs = CalcNode::make_leaf(-p_b.px, -p_b.pct);
	} else if (p_sub) {
		Ref<CalcNode> neg;
		neg.instantiate();
		neg->op = CalcNode::OP_SCALE;
		neg->scale = -1.0f;
		neg->args.push_back(rhs);
		rhs = neg;
	}
	Ref<CalcNode> sum;
	sum.instantiate();
	sum->op = CalcNode::OP_SUM;
	sum->args.push_back(_calc_to_node(p_a));
	sum->args.push_back(rhs);
	r_out.node = sum;
	r_out.px = r_out.pct = 0.0f;
	return true;
}

static bool _calc_scale(const CalcValue &p_v, double p_factor, CalcValue &r_out) {
	r_out = p_v;
	if (p_v.type != CalcValue::LENGTH_PERCENT) {
		r_out.number = p_v.number * p_factor;
		return true;
	}
	if (p_v.is_linear()) {
		r_out.px = p_v.px * (float)p_factor;
		r_out.pct = p_v.pct * (float)p_factor;
		return true;
	}
	Ref<CalcNode> s;
	s.instantiate();
	s->op = CalcNode::OP_SCALE;
	s->scale = (float)p_factor;
	s->args.push_back(p_v.node);
	r_out.node = s;
	return true;
}

static bool _calc_sum(TokenReader &r, const StyleContext &p_ctx, CalcValue &r_out, int p_depth);

// How many calc-size() are being read (a thread of its own for each): the word `size` is a value only inside one.
static thread_local int g_calc_size_depth = 0;

// anchor(<anchor-name>? <anchor-side>, <length-percentage>?) and anchor-size(<anchor-name>? <anchor-size>, <length-percentage>?):
// a node that layout resolves against the anchor box once it knows it (CSS Anchor Positioning 1, sections 3 and 4).
static bool _anchor_function(bool p_size, TokenReader &r_args, const StyleContext &p_ctx, CalcValue &r_out, int p_depth) {
	static const struct {
		const char *name;
		uint8_t side;
	} sides[] = { { "top", CalcNode::ANCHOR_TOP }, { "right", CalcNode::ANCHOR_RIGHT }, { "bottom", CalcNode::ANCHOR_BOTTOM }, { "left", CalcNode::ANCHOR_LEFT }, { "start", CalcNode::ANCHOR_START }, { "end", CalcNode::ANCHOR_END }, { "self-start", CalcNode::ANCHOR_SELF_START }, { "self-end", CalcNode::ANCHOR_SELF_END }, { "center", CalcNode::ANCHOR_CENTER }, { "inside", CalcNode::ANCHOR_INSIDE }, { "outside", CalcNode::ANCHOR_OUTSIDE } };
	static const struct {
		const char *name;
		uint8_t size;
	} sizes[] = { { "width", CalcNode::ANCHOR_SIZE_WIDTH }, { "height", CalcNode::ANCHOR_SIZE_HEIGHT }, { "block", CalcNode::ANCHOR_SIZE_BLOCK }, { "inline", CalcNode::ANCHOR_SIZE_INLINE }, { "self-block", CalcNode::ANCHOR_SIZE_SELF_BLOCK }, { "self-inline", CalcNode::ANCHOR_SIZE_SELF_INLINE } };
	TokenReader first;
	if (!r_args.split_comma(first)) {
		return false;
	}
	Ref<CalcNode> node;
	node.instantiate();
	node->op = p_size ? CalcNode::OP_ANCHOR_SIZE : CalcNode::OP_ANCHOR;
	bool have_side = false;
	while (!first.at_end()) {
		const CssToken *k = first.next();
		if (k->type == CSS_TOKEN_PERCENTAGE && !p_size && !have_side) {
			node->anchor_side = CalcNode::ANCHOR_PERCENT;
			node->anchor_percent = (float)k->number;
			have_side = true;
		} else if (k->type == CSS_TOKEN_IDENT && k->value.begins_with("--") && !node->anchor_has_name && !have_side) {
			node->anchor_name = StringName(k->value);
			node->anchor_has_name = true;
		} else if (k->type == CSS_TOKEN_IDENT && !have_side) {
			bool found = false;
			if (p_size) {
				for (const auto &e : sizes) {
					if (css_ascii_eq(k->value, e.name)) {
						node->anchor_side = e.size;
						found = true;
					}
				}
			} else {
				for (const auto &e : sides) {
					if (css_ascii_eq(k->value, e.name)) {
						node->anchor_side = e.side;
						found = true;
					}
				}
			}
			if (!found) {
				return false;
			}
			have_side = true;
		} else if (k->type == CSS_TOKEN_IDENT && k->value.begins_with("--") && have_side && !node->anchor_has_name) {
			node->anchor_name = StringName(k->value);
			node->anchor_has_name = true;
		} else {
			return false;
		}
	}
	if (!have_side) {
		return false;
	}
	TokenReader fallback;
	if (r_args.split_comma(fallback)) {
		CalcValue fv;
		if (!_calc_sum(fallback, p_ctx, fv, p_depth + 1) || !fallback.at_end() || fv.type != CalcValue::LENGTH_PERCENT || !r_args.at_end()) {
			return false;
		}
		node->args.push_back(_calc_to_node(fv));
	}
	r_out = CalcValue();
	r_out.type = CalcValue::LENGTH_PERCENT;
	r_out.node = node;
	r_out.has_length = true;
	return true;
}

static bool _calc_function(const String &p_name, TokenReader &r_args, const StyleContext &p_ctx, CalcValue &r_out, int p_depth) {
	String name = p_name.to_lower();
	if (name == "anchor" || name == "anchor-size") {
		return _anchor_function(name == "anchor-size", r_args, p_ctx, r_out, p_depth);
	}
	if (name == "calc" || name.is_empty()) {
		if (!_calc_sum(r_args, p_ctx, r_out, p_depth + 1)) {
			return false;
		}
		return r_args.at_end();
	}
	if (name == "round") {
		// round(<strategy>?, A, B): A to a multiple of B (CSS Values 4), for two numbers or two plain lengths; the step of numbers is 1 when left out.
		String strategy = "nearest";
		if (r_args.peek_ident("nearest") || r_args.peek_ident("up") || r_args.peek_ident("down") || r_args.peek_ident("to-zero")) {
			const CssToken *k = r_args.next();
			strategy = k->value.to_lower();
			if (!r_args.accept(CSS_TOKEN_COMMA)) {
				return false;
			}
		}
		Vector<CalcValue> ops;
		TokenReader part;
		while (r_args.split_comma(part)) {
			CalcValue v;
			if (!_calc_sum(part, p_ctx, v, p_depth + 1) || !part.at_end()) {
				return false;
			}
			ops.push_back(v);
		}
		if (ops.is_empty() || ops.size() > 2 || (ops.size() == 1 && ops[0].type != CalcValue::NUMBER)) {
			return false;
		}
		const bool lengths = ops[0].type == CalcValue::LENGTH_PERCENT;
		if (ops.size() == 2 && ops[1].type != ops[0].type) {
			return false;
		}
		for (const CalcValue &o : ops) {
			if (lengths && (o.pct != 0.0f || !o.is_linear() || o.node.is_valid())) {
				return false;
			}
		}
		const double a = lengths ? ops[0].px : ops[0].number;
		const double b = ops.size() == 2 ? (lengths ? ops[1].px : ops[1].number) : 1.0;
		if (b == 0.0) {
			return false;
		}
		const double q = a / Math::abs(b);
		double n = Math::round(q);
		if (strategy == "up") {
			n = Math::ceil(q - 1e-9);
		} else if (strategy == "down") {
			n = Math::floor(q + 1e-9);
		} else if (strategy == "to-zero") {
			n = q < 0 ? Math::ceil(q - 1e-9) : Math::floor(q + 1e-9);
		}
		const double res = n * Math::abs(b);
		r_out = ops[0];
		if (lengths) {
			r_out.px = (float)res;
			r_out.node = Ref<CalcNode>();
		} else {
			r_out.number = res;
		}
		return true;
	}
	if (name != "min" && name != "max" && name != "clamp") {
		return false;
	}
	Vector<CalcValue> args;
	TokenReader part;
	while (r_args.split_comma(part)) {
		CalcValue v;
		if (!_calc_sum(part, p_ctx, v, p_depth + 1) || !part.at_end()) {
			return false;
		}
		args.push_back(v);
	}
	if (args.is_empty() || (name == "clamp" && args.size() != 3)) {
		return false;
	}
	// All arguments share a type.
	CalcValue::Type type = CalcValue::NUMBER;
	bool have_type = false;
	for (const CalcValue &a : args) {
		if (!have_type) {
			type = a.type;
			have_type = true;
		} else if (a.type != type) {
			return false;
		}
	}
	if (!have_type) {
		return false;
	}
	bool all_linear = true;
	bool all_px = true;
	bool all_pct = true;
	bool any_length = false;
	for (const CalcValue &a : args) {
		if (!a.is_linear()) {
			all_linear = false;
		}
		if (a.type == CalcValue::LENGTH_PERCENT) {
			if (a.pct != 0.0f) {
				all_px = false;
			}
			if (a.px != 0.0f) {
				all_pct = false;
			}
			any_length = any_length || a.has_length;
		}
	}
	r_out = args[0];
	r_out.type = type;
	if (type != CalcValue::LENGTH_PERCENT || (all_linear && (all_px || all_pct))) {
		if (!all_linear && type == CalcValue::LENGTH_PERCENT) {
			// fall through to a node below
		} else {
			double a0 = type == CalcValue::LENGTH_PERCENT ? (all_px ? args[0].px : args[0].pct) : args[0].number;
			auto get = [&](const CalcValue &v) { return type == CalcValue::LENGTH_PERCENT ? (double)(all_px ? v.px : v.pct) : v.number; };
			double res = 0.0;
			if (name == "min") {
				res = a0;
				for (const CalcValue &a : args) {
					res = MIN(res, get(a));
				}
			} else if (name == "max") {
				res = a0;
				for (const CalcValue &a : args) {
					res = MAX(res, get(a));
				}
			} else {
				res = MAX(get(args[0]), MIN(get(args[1]), get(args[2])));
			}
			r_out.has_length = any_length;
			if (type == CalcValue::LENGTH_PERCENT) {
				r_out.px = all_px ? (float)res : 0.0f;
				r_out.pct = all_px ? 0.0f : (float)res;
				r_out.node = Ref<CalcNode>();
			} else {
				r_out.number = res;
			}
			return true;
		}
	}
	Ref<CalcNode> node;
	node.instantiate();
	node->op = name == "min" ? CalcNode::OP_MIN : (name == "max" ? CalcNode::OP_MAX : CalcNode::OP_CLAMP);
	for (const CalcValue &a : args) {
		node->args.push_back(_calc_to_node(a));
	}
	r_out.node = node;
	r_out.px = r_out.pct = 0.0f;
	r_out.has_length = any_length;
	return true;
}

static bool _calc_value(TokenReader &r, const StyleContext &p_ctx, CalcValue &r_out, int p_depth) {
	if (p_depth > 32) {
		return false;
	}
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	switch (k->type) {
		case CSS_TOKEN_NUMBER:
			r.next();
			r_out = _calc_number(k->number);
			return true;
		case CSS_TOKEN_PERCENTAGE:
			r.next();
			r_out = CalcValue();
			r_out.type = CalcValue::LENGTH_PERCENT;
			r_out.pct = (float)k->number;
			return true;
		case CSS_TOKEN_DIMENSION: {
			r.next();
			r_out = CalcValue();
			float px = 0.0f;
			if (css_length_unit_to_px(k->value, k->number, p_ctx, px)) {
				r_out.type = CalcValue::LENGTH_PERCENT;
				r_out.px = px;
				r_out.has_length = true;
				return true;
			}
			String u = k->value.to_lower();
			double f = 0;
			if (u == "deg") {
				f = 1;
			} else if (u == "grad") {
				f = 360.0 / 400.0;
			} else if (u == "rad") {
				f = 180.0 / Math::PI;
			} else if (u == "turn") {
				f = 360.0;
			}
			if (f != 0) {
				r_out.type = CalcValue::ANGLE;
				r_out.number = k->number * f;
				return true;
			}
			if (u == "s" || u == "ms") {
				r_out.type = CalcValue::TIME;
				r_out.number = u == "s" ? k->number : k->number / 1000.0;
				return true;
			}
			return false;
		}
		case CSS_TOKEN_OPEN_PAREN: {
			TokenReader inner;
			r.enter_block(inner);
			if (!_calc_sum(inner, p_ctx, r_out, p_depth + 1)) {
				return false;
			}
			return inner.at_end();
		}
		case CSS_TOKEN_FUNCTION: {
			String name = k->value;
			TokenReader inner;
			r.enter_block(inner);
			return _calc_function(name, inner, p_ctx, r_out, p_depth);
		}
		case CSS_TOKEN_IDENT: {
			r.next();
			if (css_ascii_eq(k->value, "pi")) {
				r_out = _calc_number(Math::PI);
			} else if (css_ascii_eq(k->value, "e")) {
				r_out = _calc_number(Math::E);
			} else if (css_ascii_eq(k->value, "infinity")) {
				r_out = _calc_number(INFINITY);
			} else if (css_ascii_eq(k->value, "nan")) {
				r_out = _calc_number(NAN);
			} else if (g_calc_size_depth > 0 && css_ascii_eq(k->value, "size")) {
				// Inside calc-size(): the size the basis stands for.
				r_out = CalcValue();
				r_out.type = CalcValue::LENGTH_PERCENT;
				r_out.has_length = true;
				r_out.node.instantiate();
				r_out.node->op = CalcNode::OP_SIZE;
			} else {
				return false;
			}
			return true;
		}
		default:
			return false;
	}
}

static bool _calc_product(TokenReader &r, const StyleContext &p_ctx, CalcValue &r_out, int p_depth) {
	CalcValue acc;
	if (!_calc_value(r, p_ctx, acc, p_depth)) {
		return false;
	}
	while (true) {
		bool mul = r.peek_delim('*');
		bool div = r.peek_delim('/');
		if (!mul && !div) {
			break;
		}
		r.next();
		CalcValue rhs;
		if (!_calc_value(r, p_ctx, rhs, p_depth)) {
			return false;
		}
		CalcValue res;
		if (mul) {
			if (acc.type == CalcValue::NUMBER) {
				if (!_calc_scale(rhs, acc.number, res)) {
					return false;
				}
			} else if (rhs.type == CalcValue::NUMBER) {
				if (!_calc_scale(acc, rhs.number, res)) {
					return false;
				}
			} else {
				return false;
			}
		} else {
			if (rhs.type != CalcValue::NUMBER || rhs.number == 0.0) {
				return false;
			}
			if (!_calc_scale(acc, 1.0 / rhs.number, res)) {
				return false;
			}
		}
		acc = res;
	}
	r_out = acc;
	return true;
}

static bool _calc_sum(TokenReader &r, const StyleContext &p_ctx, CalcValue &r_out, int p_depth) {
	CalcValue acc;
	if (!_calc_product(r, p_ctx, acc, p_depth)) {
		return false;
	}
	while (true) {
		bool add = r.peek_delim('+');
		bool sub = r.peek_delim('-');
		if (!add && !sub) {
			break;
		}
		r.next();
		CalcValue rhs;
		if (!_calc_product(r, p_ctx, rhs, p_depth)) {
			return false;
		}
		CalcValue res;
		if (!_calc_add(acc, rhs, sub, res)) {
			return false;
		}
		acc = res;
	}
	r_out = acc;
	return true;
}

bool css_parse_calc(TokenReader &r_reader, const StyleContext &p_ctx, CalcValue &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k || k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	String name = k->value;
	TokenReader inner;
	TokenReader saved = r_reader;
	r_reader.enter_block(inner);
	if (!_calc_function(name, inner, p_ctx, r_out, 0)) {
		r_reader = saved;
		return false;
	}
	if (r_out.type == CalcValue::NUMBER && (Math::is_nan(r_out.number))) {
		return false;
	}
	return true;
}

Length css_length_from_calc(const CalcValue &p_value) {
	Length l;
	if (p_value.node.is_valid()) {
		l.calc = p_value.node;
	} else {
		l.px = p_value.px;
		l.percent = p_value.pct;
	}
	return l;
}

// ---- Lengths ----

namespace {

// A length unit's name in lower case ASCII, packed into a number (up to eight letters): units are matched with a switch on it, not by
// lower-casing the text into a String and comparing that with each name in turn.
constexpr uint64_t unit_key(const char *p_name) {
	uint64_t key = 0;
	for (int i = 0; p_name[i] && i < 8; i++) {
		key |= (uint64_t)(uint8_t)p_name[i] << (8 * i);
	}
	return key;
}

bool unit_key_of(const String &p_unit, uint64_t &r_key) {
	const int length = p_unit.length();
	if (length == 0 || length > 8) {
		return false;
	}
	r_key = 0;
	for (int i = 0; i < length; i++) {
		char32_t c = p_unit[i];
		if (c >= 'A' && c <= 'Z') {
			c += 32;
		}
		if (c >= 0x80) {
			return false;
		}
		r_key |= (uint64_t)c << (8 * i);
	}
	return true;
}

} // namespace

bool css_length_unit_to_px(const String &p_unit, double p_value, const StyleContext &p_ctx, float &r_px) {
	uint64_t key = 0;
	if (!unit_key_of(p_unit, key)) {
		return false;
	}
	double v = CLAMP(p_value, -1e12, 1e12); // so that no product below passes what a float holds
	const bool font_relative = key == unit_key("em") || key == unit_key("rem") || key == unit_key("ex") || key == unit_key("ch") || key == unit_key("cap") || key == unit_key("ic") || key == unit_key("lh") || key == unit_key("rlh");
	if (p_ctx.absolute_scale != 1.0f && !font_relative) {
		StyleContext plain = p_ctx;
		plain.absolute_scale = 1.0f;
		if (!css_length_unit_to_px(p_unit, p_value, plain, r_px)) {
			return false;
		}
		r_px *= p_ctx.absolute_scale;
		r_px = r_px != r_px ? 0.0f : CLAMP(r_px, -CSS_MAX_LENGTH, CSS_MAX_LENGTH);
		return true;
	}
	// The viewport units take an s, l or d in front (small, large, dynamic): all three are the same viewport here.
	uint64_t viewport_key = key;
	if (p_unit.length() > 2 && p_unit.length() <= 8) {
		const uint64_t first = key & 0xff;
		if ((first == 's' || first == 'l' || first == 'd') && ((key >> 8) & 0xff) == 'v') {
			viewport_key = key >> 8;
		}
	}
	switch (key) {
		case unit_key("px"):
			r_px = (float)v;
			break;
		case unit_key("cm"):
			r_px = (float)(v * 96.0 / 2.54);
			break;
		case unit_key("mm"):
			r_px = (float)(v * 96.0 / 25.4);
			break;
		case unit_key("q"):
			r_px = (float)(v * 96.0 / 101.6);
			break;
		case unit_key("in"):
			r_px = (float)(v * 96.0);
			break;
		case unit_key("pt"):
			r_px = (float)(v * 96.0 / 72.0);
			break;
		case unit_key("pc"):
			r_px = (float)(v * 16.0);
			break;
		case unit_key("em"):
			r_px = (float)(v * p_ctx.basis().font_size);
			break;
		case unit_key("rem"):
			r_px = (float)(v * p_ctx.root_font_size);
			break;
		case unit_key("ex"):
			r_px = (float)(v * css_get_font_metrics(p_ctx.basis(), FONT_METRIC_X_HEIGHT).x_height);
			break;
		case unit_key("ch"):
			r_px = (float)(v * css_get_font_metrics(p_ctx.basis(), FONT_METRIC_ZERO_ADVANCE).zero_advance);
			break;
		case unit_key("cap"):
			r_px = (float)(v * css_get_font_metrics(p_ctx.basis(), FONT_METRIC_CAP_HEIGHT).cap_height);
			break;
		case unit_key("ic"):
			r_px = (float)(v * css_get_font_metrics(p_ctx.basis(), 0).ideograph_advance);
			break;
		case unit_key("lh"):
			r_px = (float)(v * p_ctx.basis().computed_line_height());
			break;
		case unit_key("rlh"): {
			ComputedStyle root;
			root.font_size = p_ctx.root_font_size;
			r_px = (float)(v * root.computed_line_height());
			break;
		}
		case unit_key("cqw"):
		case unit_key("cqh"):
		case unit_key("cqi"):
		case unit_key("cqb"):
		case unit_key("cqmin"):
		case unit_key("cqmax"): {
			// Container query units: 1% of the query container's content box; an axis without one uses the small viewport.
			const bool width_axis = key == unit_key("cqw") || key == unit_key("cqi");
			if (p_ctx.cq_height < 0.0f && !width_axis) {
				css_note_viewport_height_read(); // (vertical writing modes swap the axes: the block axis counts as the height whatever the mode)
			} else if (p_ctx.cq_width < 0.0f || p_ctx.cq_height < 0.0f) {
				css_note_viewport_read();
			}
			const float cw = (p_ctx.cq_width >= 0.0f ? p_ctx.cq_width : p_ctx.viewport_w) / 100.0f;
			const float ch = (p_ctx.cq_height >= 0.0f ? p_ctx.cq_height : p_ctx.viewport_h) / 100.0f;
			if (width_axis) {
				r_px = (float)(v * cw);
			} else if (key == unit_key("cqh") || key == unit_key("cqb")) {
				r_px = (float)(v * ch);
			} else if (key == unit_key("cqmin")) {
				r_px = (float)(v * MIN(cw, ch));
			} else {
				r_px = (float)(v * MAX(cw, ch));
			}
			break;
		}
		default: {
			// Viewport units: vw, vh, vi, vb, vmin, vmax with optional s/l/d prefix.
			if (viewport_key != unit_key("vw") && viewport_key != unit_key("vh") && viewport_key != unit_key("vi") && viewport_key != unit_key("vb") && viewport_key != unit_key("vmin") && viewport_key != unit_key("vmax")) {
				return false;
			}
			if (viewport_key == unit_key("vw")) {
				css_note_viewport_read();
			} else {
				css_note_viewport_height_read(); // vh, vmin, vmax, and vi and vb, which are the height in one writing mode or the other
			}
			const float vw = p_ctx.viewport_w / 100.0f;
			const float vh = p_ctx.viewport_h / 100.0f;
			if (viewport_key == unit_key("vw") || viewport_key == unit_key("vi")) {
				r_px = (float)(v * vw);
			} else if (viewport_key == unit_key("vh") || viewport_key == unit_key("vb")) {
				r_px = (float)(v * vh);
			} else if (viewport_key == unit_key("vmin")) {
				r_px = (float)(v * MIN(vw, vh));
			} else {
				r_px = (float)(v * MAX(vw, vh));
			}
			break;
		}
	}
	r_px = r_px != r_px ? 0.0f : CLAMP(r_px, -CSS_MAX_LENGTH, CSS_MAX_LENGTH);
	return true;
}

// What a tree of sums, scales and leaves comes to when it has no size and no function: px and percent. False for the others.
static bool _calc_linearize(const CalcNode *p_node, float &r_px, float &r_pct) {
	switch (p_node->op) {
		case CalcNode::OP_LEAF:
			r_px = p_node->px;
			r_pct = p_node->pct;
			return true;
		case CalcNode::OP_SUM: {
			float ap = 0.0f, ac = 0.0f, bp = 0.0f, bc = 0.0f;
			if (!_calc_linearize(p_node->args[0].ptr(), ap, ac) || !_calc_linearize(p_node->args[1].ptr(), bp, bc)) {
				return false;
			}
			r_px = ap + bp;
			r_pct = ac + bc;
			return true;
		}
		case CalcNode::OP_SCALE: {
			float ap = 0.0f, ac = 0.0f;
			if (!_calc_linearize(p_node->args[0].ptr(), ap, ac)) {
				return false;
			}
			r_px = ap * p_node->scale;
			r_pct = ac * p_node->scale;
			return true;
		}
		default:
			return false;
	}
}

// calc-size(<basis>, <calc-sum>) (CSS Values 5, 10.1): the basis is auto, min-content, max-content, fit-content, a length, any, or another
// calc-size(); `size` in the sum is what the basis comes to. A basis that is a length or `any` gives a length at once. A keyword basis gives
// a Length of that kind that also holds the sum (Length::calc, with OP_SIZE leaves): the layout evaluates it with the size it measured.
static bool _parse_calc_size(TokenReader &r_reader, const StyleContext &p_ctx, Length &r_out, uint32_t p_flags, int p_depth) {
	if (p_depth > 8) {
		return false;
	}
	TokenReader inner;
	r_reader.enter_block(inner);
	TokenReader basis_part;
	TokenReader expr_part;
	if (!inner.split_comma(basis_part) || !inner.split_comma(expr_part) || !inner.at_end()) {
		return false;
	}
	Ref<CalcNode> basis_node; // what `size` is replaced by when the basis is not a keyword
	Length basis;
	bool any = false;
	const CssToken *b = basis_part.peek();
	if (!b) {
		return false;
	}
	if (b->type == CSS_TOKEN_IDENT && css_ascii_eq(b->value, "any")) {
		basis_part.next();
		any = true;
	} else if (b->type == CSS_TOKEN_FUNCTION && css_ascii_eq(b->value, "calc-size")) {
		if (!_parse_calc_size(basis_part, p_ctx, basis, p_flags, p_depth + 1)) {
			return false;
		}
	} else if (!css_parse_length_percentage(basis_part, p_ctx, basis, p_flags & ~(uint32_t)(LP_NONE | LP_NORMAL | LP_FIT_CONTENT_FUNCTION))) {
		return false;
	}
	if (!basis_part.at_end()) {
		return false;
	}
	if (any) {
		basis_node = CalcNode::make_leaf(0.0f, 0.0f);
	} else if (basis.kind == Length::FIXED) {
		basis_node = basis.calc.is_valid() ? Ref<CalcNode>(Object::cast_to<CalcNode>(basis.calc.ptr())) : CalcNode::make_leaf(basis.px, basis.percent);
	}
	CalcValue sum;
	g_calc_size_depth++;
	const bool ok = _calc_sum(expr_part, p_ctx, sum, 0) && expr_part.at_end();
	g_calc_size_depth--;
	if (!ok || sum.type != CalcValue::LENGTH_PERCENT) {
		return false;
	}
	Ref<CalcNode> expr = _calc_to_node(sum);
	if (basis.kind != Length::FIXED && !any) {
		// A keyword (or a calc-size() on one) as the basis.
		if (basis.kind == Length::NONE || basis.kind == Length::NORMAL) {
			return false;
		}
		if (basis.calc.is_valid()) {
			expr = expr->substitute_size(Ref<CalcNode>(Object::cast_to<CalcNode>(basis.calc.ptr())));
		}
		r_out = Length::make(basis.kind);
		float px = 0.0f, pct = 0.0f;
		if (!expr->uses_size() && _calc_linearize(expr.ptr(), px, pct)) {
			r_out = Length();
			r_out.px = px;
			r_out.percent = pct;
			r_out.percent_unit = pct != 0.0f;
			return true;
		}
		r_out.calc = expr;
		return true;
	}
	Ref<CalcNode> substituted = expr->substitute_size(basis_node);
	float px = 0.0f, pct = 0.0f;
	r_out = Length();
	if (_calc_linearize(substituted.ptr(), px, pct)) {
		r_out.px = px;
		r_out.percent = pct;
		r_out.percent_unit = pct != 0.0f;
	} else {
		r_out.calc = substituted;
	}
	return true;
}

bool css_parse_length_percentage(TokenReader &r_reader, const StyleContext &p_ctx, Length &r_out, uint32_t p_flags) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	r_out = Length();
	switch (k->type) {
		case CSS_TOKEN_DIMENSION: {
			float px = 0.0f;
			if (!css_length_unit_to_px(k->value, k->number, p_ctx, px)) {
				return false;
			}
			r_reader.next();
			r_out.px = px;
			break;
		}
		case CSS_TOKEN_NUMBER:
			if (k->number != 0.0) {
				return false;
			}
			r_reader.next();
			break;
		case CSS_TOKEN_PERCENTAGE:
			if (p_flags & LP_NO_PERCENT) {
				return false;
			}
			r_reader.next();
			r_out.percent = (float)k->number;
			r_out.percent_unit = true;
			break;
		case CSS_TOKEN_FUNCTION: {
			if (css_ascii_eq(k->value, "fit-content") && (p_flags & LP_FIT_CONTENT_FUNCTION)) {
				TokenReader inner;
				r_reader.enter_block(inner);
				Length arg;
				if (!css_parse_length_percentage(inner, p_ctx, arg, p_flags & ~(uint32_t)LP_FIT_CONTENT_FUNCTION) || !inner.at_end()) {
					return false;
				}
				r_out = arg;
				r_out.kind = Length::FIT_CONTENT;
				return true;
			}
			if (css_ascii_eq(k->value, "calc-size") && (p_flags & LP_FIT_CONTENT_FUNCTION) && !(p_flags & LP_NO_PERCENT)) {
				// (the sizing properties: width, height, their min and max, flex-basis)
				TokenReader saved = r_reader;
				if (!_parse_calc_size(r_reader, p_ctx, r_out, p_flags, 0)) {
					r_reader = saved;
					return false;
				}
				return true;
			}
			CalcValue v;
			if (!css_parse_calc(r_reader, p_ctx, v) || v.type != CalcValue::LENGTH_PERCENT) {
				return false;
			}
			if ((p_flags & LP_NO_PERCENT) && (v.pct != 0.0f || v.node.is_valid())) {
				return false;
			}
			r_out = css_length_from_calc(v);
			return true; // Negative results of calc() are clamped at use time, not invalid.
		}
		case CSS_TOKEN_IDENT: {
			Length::Kind kind;
			if ((p_flags & LP_AUTO) && css_ascii_eq(k->value, "auto")) {
				kind = Length::AUTO;
			} else if ((p_flags & LP_NONE) && css_ascii_eq(k->value, "none")) {
				kind = Length::NONE;
			} else if ((p_flags & LP_NORMAL) && css_ascii_eq(k->value, "normal")) {
				kind = Length::NORMAL;
			} else if ((p_flags & LP_CONTENT_KEYWORDS) && (css_ascii_eq(k->value, "min-content") || css_ascii_eq(k->value, "-webkit-min-content"))) {
				kind = Length::MIN_CONTENT;
			} else if ((p_flags & LP_CONTENT_KEYWORDS) && (css_ascii_eq(k->value, "max-content") || css_ascii_eq(k->value, "-webkit-max-content"))) {
				kind = Length::MAX_CONTENT;
			} else if ((p_flags & LP_CONTENT_KEYWORDS) && (css_ascii_eq(k->value, "fit-content") || css_ascii_eq(k->value, "-webkit-fit-content"))) {
				kind = Length::FIT_CONTENT;
			} else {
				return false;
			}
			r_reader.next();
			r_out = Length::make(kind);
			return true;
		}
		default:
			return false;
	}
	if (p_flags & LP_NON_NEGATIVE) {
		if (r_out.calc.is_null() && (r_out.px < 0.0f || r_out.percent < 0.0f)) {
			return false;
		}
	}
	return true;
}

bool css_parse_length(TokenReader &r_reader, const StyleContext &p_ctx, float &r_px, bool p_non_negative) {
	Length l;
	if (!css_parse_length_percentage(r_reader, p_ctx, l, LP_NO_PERCENT | (p_non_negative ? (int)LP_NON_NEGATIVE : 0))) {
		return false;
	}
	if (l.calc.is_valid()) {
		r_px = l.resolve(-1.0f);
	} else {
		r_px = l.px;
	}
	if (p_non_negative && r_px < 0.0f) {
		return false;
	}
	return true;
}

bool css_parse_number(TokenReader &r_reader, const StyleContext &p_ctx, double &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_NUMBER) {
		r_out = k->number;
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (css_parse_calc(r_reader, p_ctx, v) && v.type == CalcValue::NUMBER) {
			r_out = v.number;
			return true;
		}
	}
	return false;
}

bool css_parse_integer(TokenReader &r_reader, const StyleContext &p_ctx, int &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_NUMBER && k->number_is_integer) {
		r_out = (int)CLAMP(k->number, -2147483647.0, 2147483647.0);
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (css_parse_calc(r_reader, p_ctx, v) && v.type == CalcValue::NUMBER) {
			r_out = (int)CLAMP(Math::round(v.number), -2147483647.0, 2147483647.0);
			return true;
		}
	}
	return false;
}

bool css_parse_angle(TokenReader &r_reader, const StyleContext &p_ctx, double &r_degrees, bool p_zero_ok) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_DIMENSION) {
		String u = k->value.to_lower();
		double f = 0.0;
		if (u == "deg") {
			f = 1.0;
		} else if (u == "grad") {
			f = 0.9;
		} else if (u == "rad") {
			f = 180.0 / Math::PI;
		} else if (u == "turn") {
			f = 360.0;
		} else {
			return false;
		}
		r_degrees = k->number * f;
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_NUMBER && k->number == 0.0 && p_zero_ok) {
		r_degrees = 0.0;
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (css_parse_calc(r_reader, p_ctx, v) && v.type == CalcValue::ANGLE) {
			r_degrees = v.number;
			return true;
		}
	}
	return false;
}

bool css_parse_time(TokenReader &r_reader, const StyleContext &p_ctx, double &r_seconds) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_DIMENSION) {
		String u = k->value.to_lower();
		if (u == "s") {
			r_seconds = k->number;
		} else if (u == "ms") {
			r_seconds = k->number / 1000.0;
		} else {
			return false;
		}
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (css_parse_calc(r_reader, p_ctx, v) && v.type == CalcValue::TIME) {
			r_seconds = v.number;
			return true;
		}
	}
	return false;
}

bool css_parse_percentage_or_number(TokenReader &r_reader, const StyleContext &p_ctx, double &r_fraction) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_PERCENTAGE) {
		r_fraction = k->number / 100.0;
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (!css_parse_calc(r_reader, p_ctx, v)) {
			return false;
		}
		if (v.type == CalcValue::NUMBER) {
			r_fraction = v.number;
			return true;
		}
		if (v.type == CalcValue::LENGTH_PERCENT && v.px == 0.0f && !v.has_length && v.node.is_null()) {
			r_fraction = v.pct / 100.0;
			return true;
		}
		return false;
	}
	return css_parse_number(r_reader, p_ctx, r_fraction);
}

// ---- Position ----

namespace {
struct PosItem {
	enum Kind { LEFT,
		RIGHT,
		TOP,
		BOTTOM,
		CENTER,
		LEN } kind = CENTER;
	Length len;
};
} // namespace

static Length _pos_edge_length(const PosItem &p_item) {
	switch (p_item.kind) {
		case PosItem::LEFT:
		case PosItem::TOP:
			return Length::make_percent(0);
		case PosItem::RIGHT:
		case PosItem::BOTTOM:
			return Length::make_percent(100);
		case PosItem::CENTER:
			return Length::make_percent(50);
		default:
			return p_item.len;
	}
}

bool css_parse_position(TokenReader &r_reader, const StyleContext &p_ctx, Length r_out[2], int p_max_items) {
	PosItem items[4];
	int count = 0;
	while (count < p_max_items) {
		const CssToken *k = r_reader.peek();
		if (!k) {
			break;
		}
		PosItem it;
		if (k->type == CSS_TOKEN_IDENT) {
			if (css_ascii_eq(k->value, "left")) {
				it.kind = PosItem::LEFT;
			} else if (css_ascii_eq(k->value, "right")) {
				it.kind = PosItem::RIGHT;
			} else if (css_ascii_eq(k->value, "top")) {
				it.kind = PosItem::TOP;
			} else if (css_ascii_eq(k->value, "bottom")) {
				it.kind = PosItem::BOTTOM;
			} else if (css_ascii_eq(k->value, "center")) {
				it.kind = PosItem::CENTER;
			} else {
				break;
			}
			r_reader.next();
		} else {
			TokenReader save = r_reader;
			Length l;
			if (!css_parse_length_percentage(r_reader, p_ctx, l)) {
				r_reader = save;
				break;
			}
			it.kind = PosItem::LEN;
			it.len = l;
		}
		items[count++] = it;
	}
	if (count == 0) {
		return false;
	}
	if (count == 1) {
		const PosItem &a = items[0];
		r_out[0] = Length::make_percent(50);
		r_out[1] = Length::make_percent(50);
		if (a.kind == PosItem::TOP || a.kind == PosItem::BOTTOM) {
			r_out[1] = _pos_edge_length(a);
		} else {
			r_out[0] = _pos_edge_length(a);
		}
		return true;
	}
	if (count == 2) {
		PosItem a = items[0];
		PosItem b = items[1];
		bool swap = a.kind == PosItem::TOP || a.kind == PosItem::BOTTOM || b.kind == PosItem::LEFT || b.kind == PosItem::RIGHT;
		if (swap) {
			if (a.kind == PosItem::LEN || a.kind == PosItem::LEFT || a.kind == PosItem::RIGHT || b.kind == PosItem::LEN || b.kind == PosItem::TOP || b.kind == PosItem::BOTTOM) {
				return false;
			}
			SWAP(a, b);
		} else if (b.kind == PosItem::LEFT || b.kind == PosItem::RIGHT || a.kind == PosItem::TOP || a.kind == PosItem::BOTTOM) {
			return false;
		}
		r_out[0] = _pos_edge_length(a);
		r_out[1] = _pos_edge_length(b);
		return true;
	}
	// 3 or 4 values: [edge offset?] [edge offset?].
	PosItem edge[2];
	Length offset[2];
	bool has_offset[2] = { false, false };
	int idx = 0;
	for (int g = 0; g < 2; g++) {
		if (idx >= count || items[idx].kind == PosItem::LEN) {
			return false;
		}
		edge[g] = items[idx++];
		if (idx < count && items[idx].kind == PosItem::LEN) {
			offset[g] = items[idx++].len;
			has_offset[g] = true;
		}
	}
	if (idx != count) {
		return false;
	}
	// Axis assignment.
	int x_group = -1, y_group = -1;
	for (int g = 0; g < 2; g++) {
		bool is_x = edge[g].kind == PosItem::LEFT || edge[g].kind == PosItem::RIGHT;
		bool is_y = edge[g].kind == PosItem::TOP || edge[g].kind == PosItem::BOTTOM;
		if (is_x && x_group < 0) {
			x_group = g;
		} else if (is_y && y_group < 0) {
			y_group = g;
		}
	}
	for (int g = 0; g < 2; g++) {
		if (g != x_group && g != y_group) {
			if (edge[g].kind != PosItem::CENTER || has_offset[g]) {
				return false;
			}
			if (x_group < 0 && (y_group == 1 - g || y_group < 0)) {
				x_group = g;
			} else if (y_group < 0) {
				y_group = g;
			}
		}
	}
	if (x_group < 0 || y_group < 0) {
		return false;
	}
	for (int axis = 0; axis < 2; axis++) {
		int g = axis == 0 ? x_group : y_group;
		Length base = _pos_edge_length(edge[g]);
		if (has_offset[g]) {
			if (offset[g].calc.is_valid()) {
				return false;
			}
			bool far_edge = edge[g].kind == PosItem::RIGHT || edge[g].kind == PosItem::BOTTOM;
			if (far_edge) {
				base.px = -offset[g].px;
				base.percent = 100.0f - offset[g].percent;
			} else {
				base = offset[g];
			}
		}
		r_out[axis] = base;
	}
	return true;
}

// ---- URLs ----

String css_resolve_url(const String &p_url, const String &p_base_path) {
	if (p_url.is_empty() || p_url.begins_with("#") || p_url.contains("://") || p_url.begins_with("data:") || p_url.begins_with("blob:") || p_url.begins_with("html-effect:") || p_url.begins_with("/") || p_base_path.is_empty()) {
		return p_url;
	}
	return p_base_path.get_base_dir().path_join(p_url).simplify_path();
}

bool css_parse_url(TokenReader &r_reader, const StyleContext &p_ctx, String &r_url) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	String base = p_ctx.base_path ? *p_ctx.base_path : String();
	if (k->type == CSS_TOKEN_URL) {
		r_url = css_resolve_url(k->value, base);
		r_reader.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "url") || css_ascii_eq(k->value, "src"))) {
		TokenReader inner;
		TokenReader save = r_reader;
		r_reader.enter_block(inner);
		const CssToken *s = inner.next();
		if (!s || s->type != CSS_TOKEN_STRING) {
			r_reader = save;
			return false;
		}
		r_url = css_resolve_url(s->value, base);
		return true;
	}
	return false;
}

// ---- Easing ----

static const float EASE_PRESETS[5][4] = {
	{ 0.25f, 0.1f, 0.25f, 1.0f }, // ease
	{ 0.0f, 0.0f, 1.0f, 1.0f }, // linear
	{ 0.42f, 0.0f, 1.0f, 1.0f }, // ease-in
	{ 0.0f, 0.0f, 0.58f, 1.0f }, // ease-out
	{ 0.42f, 0.0f, 0.58f, 1.0f }, // ease-in-out
};
static const char *EASE_NAMES[5] = { "ease", "linear", "ease-in", "ease-out", "ease-in-out" };

bool css_parse_easing(TokenReader &r_reader, const StyleContext &p_ctx, EasingFunction &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	r_out = EasingFunction();
	if (k->type == CSS_TOKEN_IDENT) {
		for (int i = 0; i < 5; i++) {
			if (css_ascii_eq(k->value, EASE_NAMES[i])) {
				r_reader.next();
				if (i == 1) {
					r_out.kind = EasingFunction::LINEAR;
				} else {
					r_out.kind = EasingFunction::CUBIC_BEZIER;
					for (int j = 0; j < 4; j++) {
						r_out.p[j] = EASE_PRESETS[i][j];
					}
				}
				return true;
			}
		}
		if (css_ascii_eq(k->value, "step-start") || css_ascii_eq(k->value, "step-end")) {
			bool start = css_ascii_eq(k->value, "step-start");
			r_reader.next();
			r_out.kind = EasingFunction::STEPS;
			r_out.steps = 1;
			r_out.step_position = start ? 0 : 1;
			return true;
		}
		return false;
	}
	if (k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	String name = k->value.to_lower();
	TokenReader save = r_reader;
	TokenReader inner;
	r_reader.enter_block(inner);
	bool ok = false;
	if (name == "cubic-bezier") {
		double v[4] = {};
		ok = true;
		for (int i = 0; i < 4 && ok; i++) {
			TokenReader part;
			ok = inner.split_comma(part) && css_parse_number(part, p_ctx, v[i]) && part.at_end();
		}
		ok = ok && inner.at_end() && v[0] >= 0 && v[0] <= 1 && v[2] >= 0 && v[2] <= 1;
		if (ok) {
			r_out.kind = EasingFunction::CUBIC_BEZIER;
			for (int i = 0; i < 4; i++) {
				r_out.p[i] = (float)v[i];
			}
		}
	} else if (name == "steps") {
		TokenReader part;
		double n = 0.0;
		ok = inner.split_comma(part) && css_parse_number(part, p_ctx, n) && part.at_end() && n >= 1 && n == Math::floor(n);
		if (ok) {
			r_out.kind = EasingFunction::STEPS;
			r_out.steps = (int)n;
			r_out.step_position = 1;
			if (!inner.at_end()) {
				TokenReader pos;
				inner.split_comma(pos);
				const CssToken *pk = pos.next();
				static const CssKeyword table[] = { { "jump-start", 0 }, { "start", 0 }, { "jump-end", 1 }, { "end", 1 }, { "jump-none", 2 }, { "jump-both", 3 } };
				int v = pk && pk->type == CSS_TOKEN_IDENT ? css_find_keyword(pk->value, table) : -1;
				ok = v >= 0 && pos.at_end() && inner.at_end();
				if (ok) {
					r_out.step_position = (uint8_t)v;
					if (v == 2 && r_out.steps < 2) {
						ok = false;
					}
				}
			}
		}
	} else if (name == "linear") {
		struct Entry {
			double y;
			double x0 = NAN, x1 = NAN;
		};
		Vector<Entry> entries;
		TokenReader part;
		ok = true;
		while (ok && inner.split_comma(part)) {
			Entry e;
			ok = css_parse_number(part, p_ctx, e.y);
			double pct = 0.0;
			if (ok && !part.at_end()) {
				ok = css_parse_percentage_or_number(part, p_ctx, pct);
				e.x0 = pct;
				if (ok && !part.at_end()) {
					ok = css_parse_percentage_or_number(part, p_ctx, pct);
					e.x1 = pct;
				}
			}
			ok = ok && part.at_end();
			entries.push_back(e);
		}
		ok = ok && entries.size() >= 2;
		if (ok) {
			// Expand double-position entries, then fill positions (CSS Easing 2, linear() processing).
			Vector<Vector2> pts;
			for (const Entry &e : entries) {
				pts.push_back(Vector2(Math::is_nan(e.x0) ? NAN : (float)e.x0, (float)e.y));
				if (!Math::is_nan(e.x1)) {
					pts.push_back(Vector2((float)e.x1, (float)e.y));
				}
			}
			if (Math::is_nan(pts[0].x)) {
				pts.write[0].x = 0.0f;
			}
			if (Math::is_nan(pts[pts.size() - 1].x)) {
				pts.write[pts.size() - 1].x = 1.0f;
			}
			float prev = pts[0].x;
			for (int i = 1; i < pts.size(); i++) {
				if (!Math::is_nan(pts[i].x)) {
					pts.write[i].x = MAX(pts[i].x, prev);
					prev = pts[i].x;
				}
			}
			int i = 0;
			while (i < pts.size()) {
				if (!Math::is_nan(pts[i].x)) {
					i++;
					continue;
				}
				int a = i - 1;
				int b = i;
				while (Math::is_nan(pts[b].x)) {
					b++;
				}
				for (int j = a + 1; j < b; j++) {
					pts.write[j].x = pts[a].x + (pts[b].x - pts[a].x) * (float)(j - a) / (float)(b - a);
				}
				i = b;
			}
			r_out.kind = EasingFunction::LINEAR;
			r_out.linear_points = pts;
		}
	}
	if (!ok) {
		r_reader = save;
		return false;
	}
	return true;
}

String css_serialize_easing(const EasingFunction &p_easing) {
	switch (p_easing.kind) {
		case EasingFunction::LINEAR: {
			if (p_easing.linear_points.is_empty()) {
				return "linear";
			}
			String s = "linear(";
			for (int i = 0; i < p_easing.linear_points.size(); i++) {
				if (i > 0) {
					s += ", ";
				}
				s += css_format_number(p_easing.linear_points[i].y) + " " + css_format_number(p_easing.linear_points[i].x * 100.0) + "%";
			}
			return s + ")";
		}
		case EasingFunction::CUBIC_BEZIER: {
			for (int i = 0; i < 5; i++) {
				if (i == 1) {
					continue;
				}
				bool same = true;
				for (int j = 0; j < 4; j++) {
					same = same && Math::is_equal_approx(p_easing.p[j], EASE_PRESETS[i][j]);
				}
				if (same) {
					return EASE_NAMES[i];
				}
			}
			return "cubic-bezier(" + css_format_number(p_easing.p[0]) + ", " + css_format_number(p_easing.p[1]) + ", " + css_format_number(p_easing.p[2]) + ", " + css_format_number(p_easing.p[3]) + ")";
		}
		case EasingFunction::STEPS: {
			static const char *pos[] = { "start", "end", "jump-none", "jump-both" };
			if (p_easing.step_position == 0 && p_easing.steps == 1) {
				return "steps(1, start)";
			}
			if (p_easing.step_position == 1) {
				return "steps(" + itos(p_easing.steps) + ")";
			}
			return "steps(" + itos(p_easing.steps) + ", " + pos[p_easing.step_position] + ")";
		}
	}
	return "ease";
}

static float _cubic_bezier_at(float p_a, float p_b, float p_t) {
	// Cubic with endpoints 0 and 1 and control values p_a, p_b.
	float u = 1.0f - p_t;
	return 3.0f * u * u * p_t * p_a + 3.0f * u * p_t * p_t * p_b + p_t * p_t * p_t;
}

float css_easing_eval(const EasingFunction &p_easing, float p_t) {
	switch (p_easing.kind) {
		case EasingFunction::LINEAR: {
			const Vector<Vector2> &pts = p_easing.linear_points;
			if (pts.is_empty()) {
				return p_t;
			}
			if (p_t <= pts[0].x) {
				// Extrapolate with the first segment, per spec; clamp to the point when it is vertical.
				if (pts.size() > 1 && pts[1].x > pts[0].x) {
					return pts[0].y + (p_t - pts[0].x) * (pts[1].y - pts[0].y) / (pts[1].x - pts[0].x);
				}
				return pts[0].y;
			}
			for (int i = 1; i < pts.size(); i++) {
				if (p_t <= pts[i].x) {
					float dx = pts[i].x - pts[i - 1].x;
					if (dx <= 0.0f) {
						return pts[i].y;
					}
					return pts[i - 1].y + (pts[i].y - pts[i - 1].y) * (p_t - pts[i - 1].x) / dx;
				}
			}
			int n = pts.size();
			if (n > 1 && pts[n - 1].x > pts[n - 2].x) {
				return pts[n - 1].y + (p_t - pts[n - 1].x) * (pts[n - 1].y - pts[n - 2].y) / (pts[n - 1].x - pts[n - 2].x);
			}
			return pts[n - 1].y;
		}
		case EasingFunction::CUBIC_BEZIER: {
			float x1 = p_easing.p[0], y1 = p_easing.p[1], x2 = p_easing.p[2], y2 = p_easing.p[3];
			if (p_t <= 0.0f || p_t >= 1.0f) {
				// Outside [0,1] extrapolate along the end tangents (CSS Easing 1).
				if (p_t < 0.0f) {
					if (x1 > 0.0f) {
						return p_t * y1 / x1;
					}
					if (y1 == 0.0f && x2 > 0.0f) {
						return p_t * y2 / x2;
					}
					return 0.0f;
				}
				if (p_t > 1.0f) {
					if (x2 < 1.0f) {
						return 1.0f + (p_t - 1.0f) * (y2 - 1.0f) / (x2 - 1.0f);
					}
					if (y2 == 1.0f && x1 < 1.0f) {
						return 1.0f + (p_t - 1.0f) * (y1 - 1.0f) / (x1 - 1.0f);
					}
					return 1.0f;
				}
				return p_t;
			}
			// Solve x(s) = p_t by bisection after a few Newton steps.
			float lo = 0.0f, hi = 1.0f, s = p_t;
			for (int i = 0; i < 8; i++) {
				float x = _cubic_bezier_at(x1, x2, s) - p_t;
				if (Math::abs(x) < 1e-6f) {
					return _cubic_bezier_at(y1, y2, s);
				}
				float d = 3.0f * (1 - s) * (1 - s) * x1 + 6.0f * (1 - s) * s * (x2 - x1) + 3.0f * s * s * (1 - x2);
				if (Math::abs(d) < 1e-6f) {
					break;
				}
				s -= x / d;
				if (s < 0.0f || s > 1.0f) {
					break;
				}
			}
			s = p_t;
			for (int i = 0; i < 40; i++) {
				float x = _cubic_bezier_at(x1, x2, s);
				if (Math::abs(x - p_t) < 1e-6f) {
					break;
				}
				if (x < p_t) {
					lo = s;
				} else {
					hi = s;
				}
				s = (lo + hi) * 0.5f;
			}
			return _cubic_bezier_at(y1, y2, s);
		}
		case EasingFunction::STEPS: {
			int n = p_easing.steps;
			double cur = Math::floor((double)p_t * n);
			if (p_easing.step_position == 0 || p_easing.step_position == 3) {
				cur += 1;
			}
			if (p_t >= 0 && cur < 0) {
				cur = 0;
			}
			int jumps = p_easing.step_position == 2 ? n - 1 : (p_easing.step_position == 3 ? n + 1 : n);
			if (p_t <= 1 && cur > jumps) {
				cur = jumps;
			}
			return jumps > 0 ? (float)(cur / jumps) : 0.0f;
		}
	}
	return p_t;
}

// ---- Shadows ----

bool css_parse_shadow_list(TokenReader &r_reader, const StyleContext &p_ctx, bool p_box, Vector<Shadow> &r_out) {
	r_out.clear();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	TokenReader part;
	bool any = false;
	while (r_reader.split_comma(part)) {
		Shadow s;
		s.color = p_ctx.current_color();
		s.current_color = true;
		float lengths[4] = {};
		int nl = 0;
		bool have_color = false;
		bool have_inset = false;
		while (!part.at_end()) {
			if (p_box && !have_inset && part.accept_ident("inset")) {
				have_inset = true;
				s.inset = true;
				continue;
			}
			TokenReader save = part;
			Color c;
			if (!have_color && css_parse_color(part, p_ctx, c)) {
				have_color = true;
				s.color = c;
				s.current_color = save.peek() && save.peek()->type == CSS_TOKEN_IDENT && save.peek()->value.to_lower() == "currentcolor";
				continue;
			}
			part = save;
			float l = 0.0f;
			if (nl < (p_box ? 4 : 3) && css_parse_length(part, p_ctx, l)) {
				lengths[nl++] = l;
				continue;
			}
			return false;
		}
		if (nl < 2) {
			return false;
		}
		s.offset_x = lengths[0];
		s.offset_y = lengths[1];
		if (nl > 2) {
			if (lengths[2] < 0) {
				return false;
			}
			s.blur = lengths[2];
		}
		if (nl > 3) {
			s.spread = lengths[3];
		}
		r_out.push_back(s);
		any = true;
	}
	return any;
}

// ---- Transforms ----

bool css_parse_transform_list(TokenReader &r_reader, const StyleContext &p_ctx, Vector<TransformFunction> &r_out) {
	r_out.clear();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	bool any = false;
	while (!r_reader.at_end()) {
		const CssToken *k = r_reader.peek();
		if (k->type != CSS_TOKEN_FUNCTION) {
			return false;
		}
		String name = k->value.to_lower();
		TokenReader inner;
		r_reader.enter_block(inner);
		TransformFunction f;
		Vector<TokenReader> args;
		TokenReader part;
		while (inner.split_comma(part)) {
			args.push_back(part);
		}
		int n = args.size();
		auto lp = [&](int idx, Length &l) { return css_parse_length_percentage(args.write[idx], p_ctx, l) && args.write[idx].at_end(); };
		auto num = [&](int idx, double &d) { return css_parse_number(args.write[idx], p_ctx, d) && args.write[idx].at_end(); };
		// scale(): a number or a percentage (50% is 0.5).
		auto numpct = [&](int idx, double &d) {
			const CssToken *t = args.write[idx].peek();
			if (t && t->type == CSS_TOKEN_PERCENTAGE) {
				d = t->number / 100.0;
				args.write[idx].next();
				return args.write[idx].at_end();
			}
			return num(idx, d);
		};
		auto ang = [&](int idx, double &d) { return css_parse_angle(args.write[idx], p_ctx, d, true) && args.write[idx].at_end(); };
		auto len = [&](int idx, float &px) { return css_parse_length(args.write[idx], p_ctx, px) && args.write[idx].at_end(); };
		bool ok = false;
		double d0 = 0, d1 = 0, d2 = 0, d3 = 0;
		if (name == "translate" && (n == 1 || n == 2)) {
			f.kind = TransformFunction::TRANSLATE;
			ok = lp(0, f.args[0]) && (n == 1 || lp(1, f.args[1]));
		} else if (name == "translatex" && n == 1) {
			f.kind = TransformFunction::TRANSLATE;
			ok = lp(0, f.args[0]);
		} else if (name == "translatey" && n == 1) {
			f.kind = TransformFunction::TRANSLATE;
			ok = lp(0, f.args[1]);
		} else if (name == "translatez" && n == 1) {
			f.kind = TransformFunction::TRANSLATE;
			ok = len(0, f.z);
		} else if (name == "translate3d" && n == 3) {
			f.kind = TransformFunction::TRANSLATE;
			ok = lp(0, f.args[0]) && lp(1, f.args[1]) && len(2, f.z);
		} else if (name == "scale" && (n == 1 || n == 2)) {
			f.kind = TransformFunction::SCALE;
			ok = numpct(0, d0) && (n == 1 || numpct(1, d1));
			f.args[0].px = (float)d0;
			f.args[1].px = n == 1 ? (float)d0 : (float)d1;
			f.z = 1.0f;
		} else if (name == "scalex" && n == 1) {
			f.kind = TransformFunction::SCALE;
			ok = numpct(0, d0);
			f.args[0].px = (float)d0;
			f.args[1].px = 1.0f;
			f.z = 1.0f;
		} else if (name == "scaley" && n == 1) {
			f.kind = TransformFunction::SCALE;
			ok = numpct(0, d0);
			f.args[0].px = 1.0f;
			f.args[1].px = (float)d0;
			f.z = 1.0f;
		} else if (name == "scalez" && n == 1) {
			f.kind = TransformFunction::SCALE;
			ok = numpct(0, d0);
			f.args[0].px = 1.0f;
			f.args[1].px = 1.0f;
			f.z = (float)d0;
		} else if (name == "scale3d" && n == 3) {
			f.kind = TransformFunction::SCALE;
			ok = numpct(0, d0) && numpct(1, d1) && numpct(2, d2);
			f.args[0].px = (float)d0;
			f.args[1].px = (float)d1;
			f.z = (float)d2;
		} else if ((name == "rotate" || name == "rotatez") && n == 1) {
			f.kind = TransformFunction::ROTATE;
			ok = ang(0, d0);
			f.args[0].px = (float)d0;
		} else if ((name == "rotatex" || name == "rotatey") && n == 1) {
			f.kind = TransformFunction::ROTATE3D;
			ok = ang(0, d0);
			f.args[0].px = (float)d0;
			f.axis[0] = name == "rotatex" ? 1.0f : 0.0f;
			f.axis[1] = name == "rotatey" ? 1.0f : 0.0f;
			f.axis[2] = 0.0f;
		} else if (name == "rotate3d" && n == 4) {
			f.kind = TransformFunction::ROTATE3D;
			ok = num(0, d0) && num(1, d1) && num(2, d2) && ang(3, d3);
			f.axis[0] = (float)d0;
			f.axis[1] = (float)d1;
			f.axis[2] = (float)d2;
			f.args[0].px = (float)d3;
		} else if (name == "perspective" && n == 1) {
			f.kind = TransformFunction::PERSPECTIVE;
			if (args.write[0].accept_ident("none")) {
				ok = args.write[0].at_end();
				f.args[0].px = 0.0f;
			} else {
				float d = 0;
				ok = len(0, d) && d >= 0.0f;
				// A distance under 1px is taken as 1px (CSS Transforms 2); perspective(0) is that too, not none.
				f.args[0].px = MAX(d, 1.0f);
			}
		} else if (name == "skew" && (n == 1 || n == 2)) {
			f.kind = TransformFunction::SKEW;
			ok = ang(0, d0) && (n == 1 || ang(1, d1));
			f.args[0].px = (float)d0;
			f.args[1].px = (float)d1;
		} else if (name == "skewx" && n == 1) {
			f.kind = TransformFunction::SKEW;
			ok = ang(0, d0);
			f.args[0].px = (float)d0;
		} else if (name == "skewy" && n == 1) {
			f.kind = TransformFunction::SKEW;
			ok = ang(0, d1);
			f.args[1].px = (float)d1;
		} else if (name == "matrix" && n == 6) {
			f.kind = TransformFunction::MATRIX;
			ok = true;
			// a b c d e f: columns 0 and 1 and the translation of the 4x4.
			static const int slot[6] = { 0, 1, 4, 5, 12, 13 };
			for (int i = 0; i < 6 && ok; i++) {
				double v = 0.0;
				ok = num(i, v);
				f.matrix[slot[i]] = (float)v;
			}
		} else if (name == "matrix3d" && n == 16) {
			f.kind = TransformFunction::MATRIX3D;
			ok = true;
			for (int i = 0; i < 16 && ok; i++) {
				double v = 0.0;
				ok = num(i, v);
				f.matrix[i] = (float)v;
			}
		}
		if (!ok) {
			return false;
		}
		r_out.push_back(f);
		any = true;
	}
	return any;
}

// ---- Filters ----

bool css_parse_filter_list(TokenReader &r_reader, const StyleContext &p_ctx, Vector<FilterFunction> &r_out, bool p_allow_shader) {
	r_out.clear();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	bool any = false;
	while (!r_reader.at_end()) {
		const CssToken *k = r_reader.peek();
		FilterFunction f;
		if (k && (k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "url")))) {
			f.kind = FilterFunction::URL;
			if (!css_parse_url(r_reader, p_ctx, f.url)) {
				return false;
			}
			r_out.push_back(f);
			any = true;
			continue;
		}
		if (p_allow_shader && k && k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "shader")) {
			f.kind = FilterFunction::SHADER;
			if (!css_parse_shader_function(r_reader, p_ctx, f.url, f.shader_args)) {
				return false;
			}
			r_out.push_back(f);
			any = true;
			continue;
		}
		if (!k || k->type != CSS_TOKEN_FUNCTION) {
			return false;
		}
		const String name = k->value.to_lower();
		TokenReader inner;
		r_reader.enter_block(inner);
		bool ok = true;
		if (name == "blur") {
			f.kind = FilterFunction::BLUR;
			if (!inner.at_end()) {
				ok = css_parse_length(inner, p_ctx, f.amount, true);
			}
		} else if (name == "hue-rotate") {
			f.kind = FilterFunction::HUE_ROTATE;
			if (!inner.at_end()) {
				double d = 0;
				ok = css_parse_angle(inner, p_ctx, d, true);
				f.amount = (float)d;
			}
		} else if (name == "drop-shadow") {
			f.kind = FilterFunction::DROP_SHADOW;
			f.color = p_ctx.current_color();
			float lengths[3] = {};
			int nl = 0;
			bool have_color = false;
			while (ok && !inner.at_end()) {
				TokenReader save = inner;
				Color c;
				if (!have_color && css_parse_color(inner, p_ctx, c)) {
					have_color = true;
					f.color = c;
					continue;
				}
				inner = save;
				float l = 0.0f;
				if (nl < 3 && css_parse_length(inner, p_ctx, l)) {
					lengths[nl++] = l;
					continue;
				}
				ok = false;
			}
			ok = ok && nl >= 2 && (nl < 3 || lengths[2] >= 0.0f);
			if (ok) {
				f.offset_x = lengths[0];
				f.offset_y = lengths[1];
				f.amount = nl > 2 ? lengths[2] : 0.0f;
			}
		} else {
			if (name == "brightness") {
				f.kind = FilterFunction::BRIGHTNESS;
			} else if (name == "contrast") {
				f.kind = FilterFunction::CONTRAST;
			} else if (name == "grayscale") {
				f.kind = FilterFunction::GRAYSCALE;
			} else if (name == "invert") {
				f.kind = FilterFunction::INVERT;
			} else if (name == "opacity") {
				f.kind = FilterFunction::OPACITY;
			} else if (name == "saturate") {
				f.kind = FilterFunction::SATURATE;
			} else if (name == "sepia") {
				f.kind = FilterFunction::SEPIA;
			} else {
				return false;
			}
			f.amount = 1.0f;
			if (!inner.at_end()) {
				double v = 0;
				ok = css_parse_percentage_or_number(inner, p_ctx, v) && v >= 0.0;
				f.amount = (float)v;
			}
		}
		if (!ok || !inner.at_end()) {
			return false;
		}
		r_out.push_back(f);
		any = true;
	}
	return any;
}

} // namespace HtmlUI
