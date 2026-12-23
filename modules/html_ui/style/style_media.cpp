/**************************************************************************/
/*  style_media.cpp                                                       */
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

// Media Queries 4 and @supports.

namespace HtmlUI {

namespace {

enum Tri { T_FALSE,
	T_TRUE,
	T_UNKNOWN };

Tri tri_not(Tri t) {
	return t == T_UNKNOWN ? T_UNKNOWN : (t == T_TRUE ? T_FALSE : T_TRUE);
}

// How deep a media, container or supports condition may nest. Real ones go three or four deep; every level is a recursive call,
// and 200000 opening parentheses overflowed the stack.
static constexpr int MAX_CONDITION_DEPTH = 32;

SafeNumeric<uint64_t> condition_styles_made;

// The style a condition's lengths are read against (only its font size is ever different from the initial one). A style is 4 KB to make
// and to free, and every evaluation of a media or container condition used to make one: each thread keeps one for the evaluation in progress.
struct ConditionStyle {
	ComputedStyle *style = nullptr;
	ComputedStyle *own = nullptr;
	ConditionStyle() {
		static thread_local ComputedStyle *kept = nullptr;
		static thread_local bool in_use = false;
		if (!kept) {
			kept = memnew(ComputedStyle);
			condition_styles_made.increment();
		}
		if (in_use) {
			own = memnew(ComputedStyle); // (an evaluation inside another, which the engine does not make)
			condition_styles_made.increment();
			style = own;
		} else {
			in_use = true;
			style = kept;
			in_use_flag = &in_use;
		}
	}
	~ConditionStyle() {
		if (own) {
			memdelete(own);
		} else {
			style->font_size = 16.0f;
			*in_use_flag = false;
		}
	}
	bool *in_use_flag = nullptr;
};

struct MediaEval {
	const MediaEnvironment &env;
	StyleContext ctx; // For length units: em = 16px, viewport from the environment.
	ConditionStyle holder;
	ComputedStyle &style;
	const ContainerQueryInput *cq = nullptr; // Set when evaluating a container query: the features are the container's.
	Vector<CssMediaProblem> *problems = nullptr; // Set by css_media_query_problems(): where a condition the engine cannot read is noted.
	int depth = 0; // How many parentheses of a condition are open: past MAX_CONDITION_DEPTH the condition is unknown (and not recursed into).

	MediaEval(const MediaEnvironment &p_env) :
			env(p_env), style(*holder.style) {
		ctx.style = &style;
		ctx.root_font_size = 16.0f;
		ctx.viewport_w = p_env.viewport_size.x;
		ctx.viewport_h = p_env.viewport_size.y;
	}
};

struct FeatureValue {
	enum Kind { NONE,
		NUMBER,
		LENGTH,
		RATIO,
		RESOLUTION,
		IDENT } kind = NONE;
	double number = 0.0;
	String ident;
};

bool read_feature_value(TokenReader &r, MediaEval &me, FeatureValue &r_out) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	r_out = FeatureValue();
	if (k->type == CSS_TOKEN_IDENT) {
		r_out.kind = FeatureValue::IDENT;
		r_out.ident = k->value.to_lower();
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_NUMBER) {
		double n = k->number;
		r.next();
		if (r.accept_delim('/')) {
			double d = 0.0;
			if (!css_parse_number(r, me.ctx, d)) {
				return false;
			}
			r_out.kind = FeatureValue::RATIO;
			r_out.number = d == 0 ? INFINITY : n / d;
			return true;
		}
		r_out.kind = FeatureValue::NUMBER;
		r_out.number = n;
		return true;
	}
	if (k->type == CSS_TOKEN_DIMENSION) {
		String u = k->value.to_lower();
		if (u == "dpi" || u == "dpcm" || u == "dppx" || u == "x") {
			r_out.kind = FeatureValue::RESOLUTION;
			r_out.number = u == "dpi" ? k->number / 96.0 : (u == "dpcm" ? k->number * 2.54 / 96.0 : k->number);
			r.next();
			return true;
		}
		float px = 0.0f;
		if (css_length_unit_to_px(u, k->number, me.ctx, px)) {
			r_out.kind = FeatureValue::LENGTH;
			r_out.number = px;
			r.next();
			return true;
		}
		return false;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		float px = 0.0f;
		TokenReader save = r;
		if (css_parse_length(r, me.ctx, px)) {
			r_out.kind = FeatureValue::LENGTH;
			r_out.number = px;
			return true;
		}
		r = save;
		double d = 0.0;
		if (css_parse_number(r, me.ctx, d)) {
			r_out.kind = FeatureValue::NUMBER;
			r_out.number = d;
			return true;
		}
	}
	return false;
}

// Numeric value of a range feature; false when the feature is not numeric.
bool numeric_feature(const String &p_name, MediaEval &me, double &r_value, FeatureValue::Kind &r_kind) {
	const MediaEnvironment &env = me.env;
	if (me.cq) {
		// Container size features (CSS Containment 3): the container's content box; min- and max- prefixes work as in media queries.
		if (p_name == "width" || p_name == "inline-size") {
			r_value = me.cq->width;
			r_kind = FeatureValue::LENGTH;
		} else if (p_name == "height" || p_name == "block-size") {
			r_value = me.cq->height;
			r_kind = FeatureValue::LENGTH;
		} else if (p_name == "aspect-ratio") {
			r_value = me.cq->height > 0 ? me.cq->width / me.cq->height : INFINITY;
			r_kind = FeatureValue::RATIO;
		} else {
			return false;
		}
		return true;
	}
	if (p_name == "width" || p_name == "device-width") {
		css_note_viewport_read();
	} else if (p_name == "height" || p_name == "device-height" || p_name == "aspect-ratio" || p_name == "device-aspect-ratio") {
		css_note_viewport_height_read();
	}
	if (p_name == "width" || p_name == "device-width") {
		r_value = env.viewport_size.x;
		r_kind = FeatureValue::LENGTH;
	} else if (p_name == "height" || p_name == "device-height") {
		r_value = env.viewport_size.y;
		r_kind = FeatureValue::LENGTH;
	} else if (p_name == "aspect-ratio" || p_name == "device-aspect-ratio") {
		r_value = env.viewport_size.y > 0 ? env.viewport_size.x / env.viewport_size.y : INFINITY;
		r_kind = FeatureValue::RATIO;
	} else if (p_name == "resolution") {
		r_value = env.device_pixel_ratio;
		r_kind = FeatureValue::RESOLUTION;
	} else if (p_name == "-webkit-device-pixel-ratio") {
		r_value = env.device_pixel_ratio;
		r_kind = FeatureValue::NUMBER;
	} else if (p_name == "color") {
		r_value = 8;
		r_kind = FeatureValue::NUMBER;
	} else if (p_name == "color-index" || p_name == "monochrome" || p_name == "grid") {
		r_value = 0;
		r_kind = FeatureValue::NUMBER;
	} else {
		return false;
	}
	return true;
}

bool compatible(FeatureValue::Kind p_feature, const FeatureValue &v) {
	if (p_feature == FeatureValue::RATIO && v.kind == FeatureValue::NUMBER) {
		return true; // A lone number is a <ratio> (n / 1).
	}
	if (v.kind == FeatureValue::NUMBER && v.number == 0 && p_feature == FeatureValue::LENGTH) {
		return true;
	}
	return v.kind == p_feature;
}

bool compare_op(double a, int op, double b) {
	// op: 0 '<', 1 '<=', 2 '>', 3 '>=', 4 '='
	switch (op) {
		case 0:
			return a < b;
		case 1:
			return a <= b || Math::is_equal_approx(a, b);
		case 2:
			return a > b;
		case 3:
			return a >= b || Math::is_equal_approx(a, b);
		default:
			return Math::is_equal_approx(a, b) || (Math::is_inf(a) && Math::is_inf(b));
	}
}

String discrete_feature(const String &n, const MediaEval &me, bool &r_known) {
	const MediaEnvironment &env = me.env;
	r_known = true;
	if (me.cq) {
		if (n == "orientation") {
			return me.cq->height >= me.cq->width ? "portrait" : "landscape";
		}
		r_known = false;
		return String();
	}
	if (n == "orientation") {
		css_note_viewport_height_read();
		return env.viewport_size.y >= env.viewport_size.x ? "portrait" : "landscape";
	}
	if (n == "prefers-color-scheme") {
		return env.prefers_dark ? "dark" : "light";
	}
	if (n == "prefers-reduced-motion") {
		return env.prefers_reduced_motion ? "reduce" : "no-preference";
	}
	if (n == "hover" || n == "any-hover") {
		return env.hover ? "hover" : "none";
	}
	if (n == "pointer" || n == "any-pointer") {
		return env.pointer_fine ? "fine" : "coarse";
	}
	if (n == "prefers-contrast") {
		static const char *const values[] = { "no-preference", "more", "less", "custom" };
		return values[CLAMP(env.prefers_contrast, 0, 3)];
	}
	if (n == "forced-colors") {
		return env.forced_colors ? "active" : "none";
	}
	if (n == "inverted-colors") {
		return "none";
	}
	if (n == "update") {
		return "fast";
	}
	if (n == "scripting") {
		return "enabled";
	}
	if (n == "display-mode") {
		return "browser";
	}
	if (n == "color-gamut") {
		return "srgb";
	}
	if (n == "dynamic-range") {
		return "standard";
	}
	if (n == "overflow-block" || n == "overflow-inline") {
		return "scroll";
	}
	if (n == "scan") {
		return "progressive";
	}
	if (n == "prefers-reduced-transparency") {
		return env.prefers_reduced_transparency ? "reduce" : "no-preference";
	}
	if (n == "-godot-prefers-reduced-sound") {
		return env.prefers_reduced_sound ? "reduce" : "no-preference";
	}
	if (n == "prefers-reduced-data") {
		return "no-preference";
	}
	r_known = false;
	return String();
}

Tri eval_feature(TokenReader inner, MediaEval &me) {
	const CssToken *first = inner.peek();
	if (!first) {
		return T_UNKNOWN;
	}
	// Plain / boolean: name [: value].
	if (first->type == CSS_TOKEN_IDENT) {
		TokenReader probe = inner;
		probe.next();
		if (probe.at_end() || probe.peek_type(CSS_TOKEN_COLON)) {
			String name = first->value.to_lower();
			inner.next();
			bool has_value = inner.accept(CSS_TOKEN_COLON);
			FeatureValue val;
			if (has_value && (!read_feature_value(inner, me, val) || !inner.at_end())) {
				return T_UNKNOWN;
			}
			int prefix = 0; // 1 min, 2 max
			if (name.begins_with("min-")) {
				prefix = 1;
				name = name.substr(4);
			} else if (name.begins_with("max-")) {
				prefix = 2;
				name = name.substr(4);
			}
			double fv = 0.0;
			FeatureValue::Kind fk;
			if (numeric_feature(name, me, fv, fk)) {
				if (!has_value) {
					return prefix ? T_UNKNOWN : (fv != 0 ? T_TRUE : T_FALSE);
				}
				if (!compatible(fk, val)) {
					return T_UNKNOWN;
				}
				if (prefix == 1) {
					return compare_op(fv, 3, val.number) ? T_TRUE : T_FALSE;
				}
				if (prefix == 2) {
					return compare_op(fv, 1, val.number) ? T_TRUE : T_FALSE;
				}
				return compare_op(fv, 4, val.number) ? T_TRUE : T_FALSE;
			}
			if (prefix) {
				return T_UNKNOWN;
			}
			if (!me.cq && (name == "-godot-input" || name == "input")) {
				if (!has_value) {
					return me.env.input_gamepad ? T_TRUE : T_FALSE;
				}
				if (val.kind != FeatureValue::IDENT) {
					return T_UNKNOWN;
				}
				if (val.ident == "gamepad") {
					return me.env.input_gamepad ? T_TRUE : T_FALSE;
				}
				if (val.ident == "mouse" || val.ident == "keyboard" || val.ident == "pointer") {
					return me.env.input_gamepad ? T_FALSE : T_TRUE;
				}
				return T_FALSE;
			}
			bool known = false;
			String current = discrete_feature(name, me, known);
			if (!known) {
				return T_UNKNOWN;
			}
			if (!has_value) {
				return (current == "none" || current == "no-preference" || current == "false") ? T_FALSE : T_TRUE;
			}
			if (val.kind != FeatureValue::IDENT) {
				return T_UNKNOWN;
			}
			return current == val.ident ? T_TRUE : T_FALSE;
		}
	}
	// Range: [value op name], [name op value], [value op name op value].
	struct Item {
		bool is_name = false;
		String name;
		FeatureValue value;
	};
	Item items[3];
	int ops[2] = {};
	int n = 0, nops = 0;
	while (!inner.at_end()) {
		if (n > nops + 0 && n == nops) {
			break;
		}
		Item it;
		const CssToken *k = inner.peek();
		if (k->type == CSS_TOKEN_IDENT && numeric_feature(k->value.to_lower(), me, it.value.number, it.value.kind)) {
			it.is_name = true;
			it.name = k->value.to_lower();
			inner.next();
		} else if (!read_feature_value(inner, me, it.value)) {
			return T_UNKNOWN;
		}
		if (n >= 3) {
			return T_UNKNOWN;
		}
		items[n++] = it;
		if (inner.at_end()) {
			break;
		}
		// Operator.
		int op = 0;
		if (inner.accept_delim('<')) {
			op = inner.accept_delim('=') ? 1 : 0;
		} else if (inner.accept_delim('>')) {
			op = inner.accept_delim('=') ? 3 : 2;
		} else if (inner.accept_delim('=')) {
			op = 4;
		} else {
			return T_UNKNOWN;
		}
		if (nops >= 2) {
			return T_UNKNOWN;
		}
		ops[nops++] = op;
	}
	if (n != nops + 1 || n < 2) {
		return T_UNKNOWN;
	}
	// Evaluate each comparison in turn.
	for (int i = 0; i < nops; i++) {
		const Item &a = items[i], &b = items[i + 1];
		if (a.is_name == b.is_name) {
			return T_UNKNOWN;
		}
		const Item &feat = a.is_name ? a : b;
		const Item &val = a.is_name ? b : a;
		double fv = 0.0;
		FeatureValue::Kind fk;
		if (!numeric_feature(feat.name, me, fv, fk) || !compatible(fk, val.value)) {
			return T_UNKNOWN;
		}
		if (!compare_op(a.is_name ? fv : val.value.number, ops[i], b.is_name ? fv : val.value.number)) {
			return T_FALSE;
		}
	}
	return T_TRUE;
}

Tri eval_condition(TokenReader &r, MediaEval &me, bool p_allow_or);

// anchored(fallback: <try option> | none) and the engine's anchored(-godot-side: top | right | bottom | left | overlap | none), which
// asks which position-try fallback the anchored container uses, and on which side of its anchor it ended up. A box placed diagonally
// answers the side it is nearer to; anchored(-godot-corner: top-left | top-right | bottom-left | bottom-right | none) says which diagonal.
// -godot-side also takes block-start, block-end, inline-start and inline-end: the same side as the box's own writing mode flows it.
Tri eval_anchored(TokenReader inner, MediaEval &me) {
	if (!me.cq || !me.cq->anchored_known) {
		return T_FALSE;
	}
	const CssToken *name = inner.next();
	if (!name || name->type != CSS_TOKEN_IDENT || !inner.accept(CSS_TOKEN_COLON)) {
		return T_UNKNOWN;
	}
	const String n = name->value.to_lower();
	if (n == "-godot-side") {
		const CssToken *v = inner.next();
		if (!v || v->type != CSS_TOKEN_IDENT || !inner.at_end()) {
			return T_UNKNOWN;
		}
		static const char *names[] = { "none", "top", "right", "bottom", "left", "overlap" };
		const String want = v->value.to_lower();
		for (int i = 0; i < 6; i++) {
			if (want == names[i]) {
				return me.cq->side == i ? T_TRUE : T_FALSE;
			}
		}
		// The logical names: the physical side the box is on, seen from its own writing mode. The block axis is the vertical one in a
		// horizontal writing mode and the horizontal one in a vertical mode; a side is on the start of its axis when the box is on the
		// low (top, left) end of the anchor and the axis starts low, or the high end and it starts high.
		static const char *logical[] = { "block-start", "block-end", "inline-start", "inline-end" };
		for (int i = 0; i < 4; i++) {
			if (want != logical[i]) {
				continue;
			}
			const uint8_t side = me.cq->side;
			if (side != ANCHOR_SIDE_TOP && side != ANCHOR_SIDE_RIGHT && side != ANCHOR_SIDE_BOTTOM && side != ANCHOR_SIDE_LEFT) {
				return T_FALSE;
			}
			const bool vertical_mode = me.cq->writing & ANCHOR_WRITING_VERTICAL;
			const bool horizontal_side = side == ANCHOR_SIDE_LEFT || side == ANCHOR_SIDE_RIGHT;
			const bool high = side == ANCHOR_SIDE_RIGHT || side == ANCHOR_SIDE_BOTTOM;
			const bool block_axis = horizontal_side == vertical_mode;
			const bool start_high = (me.cq->writing & (block_axis ? ANCHOR_WRITING_BLOCK_START_HI : ANCHOR_WRITING_INLINE_START_HI)) != 0;
			const bool at_start = high == start_high;
			const bool want_block = i < 2;
			const bool want_start = (i % 2) == 0;
			return (want_block == block_axis && want_start == at_start) ? T_TRUE : T_FALSE;
		}
		return T_UNKNOWN;
	}
	if (n == "-godot-corner") {
		const CssToken *v = inner.next();
		if (!v || v->type != CSS_TOKEN_IDENT || !inner.at_end()) {
			return T_UNKNOWN;
		}
		static const char *corners[] = { "none", "top-left", "top-right", "bottom-left", "bottom-right" };
		const String want = v->value.to_lower();
		for (int i = 0; i < 5; i++) {
			if (want == corners[i]) {
				return me.cq->corner == i ? T_TRUE : T_FALSE;
			}
		}
		return T_UNKNOWN;
	}
	if (n != "fallback") {
		return T_UNKNOWN;
	}
	if (inner.accept_ident("none")) {
		return inner.at_end() ? (me.cq->fallback_used ? T_FALSE : T_TRUE) : T_UNKNOWN;
	}
	Vector<PositionTryOption> options;
	if (!css_parse_position_try_fallbacks(inner, options) || options.size() != 1) {
		return T_UNKNOWN;
	}
	return me.cq->fallback_used && me.cq->fallback == options[0] ? T_TRUE : T_FALSE;
}

// Why a parenthesised condition the engine cannot evaluate is never true: noted for the lint (css_media_query_problems()).
void note_problem(MediaEval &me, TokenReader p_inner, bool p_function, const CssToken *p_function_token) {
	if (!me.problems) {
		return;
	}
	CssMediaProblem pr;
	int first = -1, last = -1;
	String name;
	for (int i = p_inner.i; i < p_inner.n; i++) {
		const CssToken &t = p_inner.t[i];
		if (t.type == CSS_TOKEN_WHITESPACE || t.type == CSS_TOKEN_EOF) {
			continue;
		}
		if (first < 0) {
			first = i;
		}
		last = i;
		if (name.is_empty() && t.type == CSS_TOKEN_IDENT) {
			name = t.value.to_lower();
		}
	}
	if (first < 0) {
		return;
	}
	pr.span.begin = p_inner.t[first].span.begin;
	pr.span.end = p_inner.t[last].span.end;
	for (const CssMediaProblem &o : *me.problems) {
		if (o.span.begin == pr.span.begin) {
			return; // a nested condition tried first and read again as a feature
		}
	}
	if (p_function && p_function_token) {
		pr.name = p_function_token->value.to_lower();
		pr.message = vformat("'%s()' is not a media condition this engine evaluates, so the condition is never true.", pr.name);
		me.problems->push_back(pr);
		return;
	}
	if (name.is_empty()) {
		pr.message = "This is not a media condition the engine can read, so it is never true.";
		me.problems->push_back(pr);
		return;
	}
	String bare = name;
	bool prefixed = false;
	if (bare.begins_with("min-") || bare.begins_with("max-")) {
		bare = bare.substr(4);
		prefixed = true;
	}
	double fv = 0.0;
	FeatureValue::Kind fk;
	bool known = numeric_feature(bare, me, fv, fk);
	const bool numeric = known;
	if (!known) {
		bool discrete_known = false;
		(void)discrete_feature(bare, me, discrete_known);
		known = discrete_known || bare == "-godot-input" || bare == "input";
	}
	pr.name = name;
	if (!known) {
		pr.message = vformat("'%s' is not a media feature this engine evaluates, so the condition is never true.", name);
	} else if (prefixed && !numeric) {
		pr.message = vformat("min- and max- only work with numeric features such as width, '%s' is never true.", name);
	} else {
		pr.value_problem = true;
		pr.message = vformat("What is written for '%s' is not something it accepts, so the condition is never true.", bare);
	}
	me.problems->push_back(pr);
}

Tri eval_in_parens(TokenReader &r, MediaEval &me) {
	const CssToken *k = r.peek();
	if (!k) {
		return T_UNKNOWN;
	}
	if (k->type == CSS_TOKEN_OPEN_PAREN) {
		TokenReader inner;
		r.enter_block(inner);
		// A nested condition starts with `not` or another parenthesis.
		if (inner.peek_ident("not") || inner.peek_type(CSS_TOKEN_OPEN_PAREN)) {
			if (me.depth >= MAX_CONDITION_DEPTH) {
				WARN_PRINT_ONCE(vformat("HtmlView: a media, container or supports condition nests parentheses more than %d deep; it is never true.", MAX_CONDITION_DEPTH));
				return T_UNKNOWN;
			}
			TokenReader copy = inner;
			me.depth++;
			Tri t = eval_condition(copy, me, true);
			me.depth--;
			if (copy.at_end()) {
				return t;
			}
		}
		const TokenReader before = inner;
		const Tri feature = eval_feature(inner, me);
		if (feature == T_UNKNOWN) {
			note_problem(me, before, false, nullptr);
		}
		return feature;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		const bool anchored = me.cq && css_ascii_eq(k->value, "anchored");
		TokenReader inner;
		r.enter_block(inner);
		if (anchored) {
			return eval_anchored(inner, me);
		}
		note_problem(me, inner, true, k);
		return T_UNKNOWN; // <general-enclosed>
	}
	return T_UNKNOWN;
}

Tri eval_condition(TokenReader &r, MediaEval &me, bool p_allow_or) {
	if (r.accept_ident("not")) {
		return tri_not(eval_in_parens(r, me));
	}
	Tri result = eval_in_parens(r, me);
	int mode = 0; // 1 and, 2 or
	while (!r.at_end()) {
		int m = 0;
		if (r.accept_ident("and")) {
			m = 1;
		} else if (p_allow_or && r.accept_ident("or")) {
			m = 2;
		} else {
			break;
		}
		if (mode != 0 && mode != m) {
			return T_UNKNOWN;
		}
		mode = m;
		Tri next = eval_in_parens(r, me);
		if (m == 1) {
			result = (result == T_FALSE || next == T_FALSE) ? T_FALSE : (result == T_UNKNOWN || next == T_UNKNOWN ? T_UNKNOWN : T_TRUE);
		} else {
			result = (result == T_TRUE || next == T_TRUE) ? T_TRUE : (result == T_UNKNOWN || next == T_UNKNOWN ? T_UNKNOWN : T_FALSE);
		}
	}
	return result;
}

} // namespace

uint64_t css_condition_style_make_count() {
	return condition_styles_made.get();
}

namespace {

bool media_query_matches(const CssTokenList &p_prelude, MediaEval &me) {
	TokenReader all(p_prelude);
	if (all.at_end()) {
		return true;
	}
	bool any = false;
	TokenReader part;
	while (all.split_comma(part)) {
		bool negate = false, only = false;
		if (part.accept_ident("not")) {
			negate = true;
		} else if (part.accept_ident("only")) {
			only = true;
		}
		(void)only;
		Tri result;
		const CssToken *k = part.peek();
		if (!k) {
			continue;
		}
		if (k->type == CSS_TOKEN_IDENT) {
			String type = k->value.to_lower();
			part.next();
			bool type_match = type == "all" || type == "screen";
			if (part.accept_ident("and")) {
				Tri cond = eval_condition(part, me, false);
				result = (type_match ? cond : T_FALSE);
			} else {
				result = type_match ? T_TRUE : T_FALSE;
			}
			if (!part.at_end()) {
				result = T_UNKNOWN;
			}
			if (negate) {
				result = tri_not(result);
			}
		} else {
			if (negate) {
				// `not (cond)` was consumed as the keyword; evaluate the rest and negate.
				result = tri_not(eval_in_parens(part, me));
				while (!part.at_end() && (part.accept_ident("and"))) {
					Tri next = eval_in_parens(part, me);
					result = (result == T_FALSE || next == T_FALSE) ? T_FALSE : (result == T_UNKNOWN || next == T_UNKNOWN ? T_UNKNOWN : T_TRUE);
				}
			} else {
				result = eval_condition(part, me, true);
			}
			if (!part.at_end()) {
				result = T_UNKNOWN;
			}
		}
		if (result == T_TRUE) {
			if (!me.problems) {
				return true;
			}
			any = true; // the lint reads every part
		}
	}
	return any;
}

} // namespace

bool css_media_query_matches(const CssTokenList &p_prelude, const MediaEnvironment &p_env) {
	MediaEval me(p_env);
	return media_query_matches(p_prelude, me);
}

void css_media_query_problems(const CssTokenList &p_prelude, Vector<CssMediaProblem> &r_problems) {
	const MediaEnvironment env;
	MediaEval me(env);
	me.problems = &r_problems;
	media_query_matches(p_prelude, me);
}

// ---- Container queries ----

uint8_t css_container_query_axes(const CssTokenList &p_prelude, bool p_has_name) {
	uint8_t axes = 0;
	int depth = 0; // Inside a function such as style(): not size features.
	int i = 0;
	while (i < p_prelude.size() && p_prelude[i].type == CSS_TOKEN_WHITESPACE) {
		i++;
	}
	if (p_has_name) {
		i++;
	}
	for (; i < p_prelude.size(); i++) {
		const CssToken &t = p_prelude[i];
		if (t.type == CSS_TOKEN_FUNCTION) {
			if (depth == 0 && css_ascii_eq(t.value, "anchored")) {
				axes |= CONTAINER_AXIS_ANCHORED;
			}
			depth++;
		} else if (t.type == CSS_TOKEN_OPEN_PAREN && depth > 0) {
			depth++;
		} else if (t.type == CSS_TOKEN_CLOSE_PAREN && depth > 0) {
			depth--;
		} else if (t.type == CSS_TOKEN_IDENT && depth == 0) {
			String n = t.value.to_lower();
			if (n.begins_with("min-") || n.begins_with("max-")) {
				n = n.substr(4);
			}
			if (n == "width" || n == "inline-size") {
				axes |= CONTAINER_AXIS_INLINE;
			} else if (n == "height" || n == "block-size") {
				axes |= CONTAINER_AXIS_BLOCK;
			} else if (n == "aspect-ratio" || n == "orientation") {
				axes |= CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK;
			}
		}
	}
	return axes;
}

bool css_container_query_matches(const CssTokenList &p_prelude, bool p_has_name, const ContainerQueryInput &p_container, const MediaEnvironment &p_env, float p_root_font_size) {
	MediaEval me(p_env);
	me.cq = &p_container;
	me.style.font_size = p_container.font_size;
	me.ctx.root_font_size = p_root_font_size;
	TokenReader r(p_prelude);
	if (p_has_name) {
		r.next();
	}
	if (r.at_end()) {
		return false;
	}
	const Tri t = eval_condition(r, me, true);
	return t == T_TRUE && r.at_end();
}

// ---- @supports ----

static Tri supports_in_parens(TokenReader &r);

static thread_local int g_supports_depth = 0; // open parentheses of the @supports condition being read (MAX_CONDITION_DEPTH)

static Tri supports_condition(TokenReader &r) {
	if (r.accept_ident("not")) {
		return tri_not(supports_in_parens(r));
	}
	Tri result = supports_in_parens(r);
	int mode = 0;
	while (!r.at_end()) {
		int m = 0;
		if (r.accept_ident("and")) {
			m = 1;
		} else if (r.accept_ident("or")) {
			m = 2;
		} else {
			return T_UNKNOWN;
		}
		if (mode && mode != m) {
			return T_UNKNOWN;
		}
		mode = m;
		Tri next = supports_in_parens(r);
		if (m == 1) {
			result = (result == T_TRUE && next == T_TRUE) ? T_TRUE : T_FALSE;
		} else {
			result = (result == T_TRUE || next == T_TRUE) ? T_TRUE : T_FALSE;
		}
	}
	return result;
}

static Tri supports_in_parens(TokenReader &r) {
	const CssToken *k = r.peek();
	if (!k) {
		return T_FALSE;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		bool is_selector = css_ascii_eq(k->value, "selector");
		TokenReader inner;
		r.enter_block(inner);
		if (is_selector) {
			CssTokenList toks;
			while (!inner.at_end()) {
				toks.push_back(*inner.next());
			}
			SelectorList list;
			return css_parse_selector_list(toks, list) ? T_TRUE : T_FALSE;
		}
		return T_FALSE;
	}
	if (k->type != CSS_TOKEN_OPEN_PAREN) {
		return T_FALSE;
	}
	TokenReader inner;
	r.enter_block(inner);
	if (inner.peek_ident("not") || inner.peek_type(CSS_TOKEN_OPEN_PAREN)) {
		if (g_supports_depth >= MAX_CONDITION_DEPTH) {
			WARN_PRINT_ONCE(vformat("HtmlView: a media, container or supports condition nests parentheses more than %d deep; it is never true.", MAX_CONDITION_DEPTH));
			return T_FALSE;
		}
		TokenReader copy = inner;
		g_supports_depth++;
		Tri t = supports_condition(copy);
		g_supports_depth--;
		if (copy.at_end()) {
			return t;
		}
	}
	// (property: value)
	const CssToken *name = inner.next();
	if (!name || name->type != CSS_TOKEN_IDENT || !inner.accept(CSS_TOKEN_COLON)) {
		return T_FALSE;
	}
	CssTokenList value;
	while (!inner.at_end()) {
		value.push_back(*inner.next());
	}
	// A trailing `!important` is allowed in the test, and ignored: `(display: grid !important)` is true where `(display: grid)` is.
	auto trim_end = [&]() {
		while (!value.is_empty() && value[value.size() - 1].type == CSS_TOKEN_WHITESPACE) {
			value.remove_at(value.size() - 1);
		}
	};
	trim_end();
	if (value.size() >= 2 && value[value.size() - 1].type == CSS_TOKEN_IDENT && css_ascii_eq(value[value.size() - 1].value, "important")) {
		int bang = value.size() - 2;
		while (bang >= 0 && value[bang].type == CSS_TOKEN_WHITESPACE) {
			bang--;
		}
		if (bang >= 0 && value[bang].type == CSS_TOKEN_DELIM && value[bang].value == "!") {
			value.resize(bang);
			trim_end();
		}
	}
	return css_declaration_is_valid(StringName(name->value.begins_with("--") ? name->value : name->value.to_lower()), value) ? T_TRUE : T_FALSE;
}

bool css_supports_condition_matches(const CssTokenList &p_prelude) {
	TokenReader r(p_prelude);
	Tri t = supports_condition(r);
	return t == T_TRUE && r.at_end();
}

} // namespace HtmlUI
