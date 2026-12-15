/**************************************************************************/
/*  text_effects.cpp                                                      */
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

#include "text_effects.h"

#include "css_values.h"

#include "core/math/math_funcs.h"

using namespace HtmlUI;

// See text_effects.h. The expression evaluator, its parser, the presets and the parser of the property's value.

namespace {

const int MAX_DEPTH = 24;
const int MAX_NODES = 512;
const double PI_D = Math::PI;

// ---- The presets ----
// Every named effect is this text with its arguments (p0 to p3) put in; the defaults are what an omitted argument means.
struct Preset {
	const char *name;
	int param_count;
	const char *defaults[4];
	const char *body;
	const char *settle; // seconds after which the effect holds still, in the same terms; null: it never does
};

const Preset presets[] = {
	// wave(<amplitude>, <period>, <step>): a sine along the line, each glyph `step` later than the one before.
	{ "wave", 3, { "4px", "1.2s", "0.1s", "" }, "transform(translateY(calc(sin(2 * pi * (elapsed() - char-index() * p2) / p1) * p0)))", nullptr },
	// shake(<amplitude>, <rate>): every glyph jumps to a new random place, `rate` times a second.
	{ "shake", 2, { "2px", "30", "", "" }, "transform(translate(calc((rand(char-index(), round(down, elapsed() / 1s * p1, 1)) - 0.5) * 2 * p0), calc((rand(char-index() + 0.37, round(down, elapsed() / 1s * p1, 1)) - 0.5) * 2 * p0)))", nullptr },
	// jitter(<angle>, <rate>): every glyph is turned a random way, `rate` times a second.
	{ "jitter", 2, { "6deg", "10", "", "" }, "transform(rotate(calc((rand(char-index(), 91, round(down, elapsed() / 1s * p1, 1)) - 0.5) * 2 * p0)))", nullptr },
	// tornado(<radius>, <period>, <step>): every glyph goes round a circle.
	{ "tornado", 3, { "3px", "1s", "60ms", "" }, "transform(translate(calc(cos(2 * pi * (elapsed() - char-index() * p2) / p1) * p0), calc(sin(2 * pi * (elapsed() - char-index() * p2) / p1) * p0)))", nullptr },
	// pulse(<scale>, <period>, <step>): the glyph grows to <scale> times its size and back.
	{ "pulse", 3, { "1.25", "0.9s", "0s", "" }, "transform(scale(calc(1 + (p0 - 1) * (0.5 - 0.5 * cos(2 * pi * (elapsed() - char-index() * p2) / p1)))))", nullptr },
	// rainbow(<period>, <step>, <saturation>, <lightness>): the hue goes round once in <period>.
	{ "rainbow", 4, { "2s", "60ms", "85%", "62%" }, "color(hsl(calc(360 * (elapsed() / p0 - char-index() * p1 / p0)) p2 p3))", nullptr },
	// fade-in(<duration>, <step>): from clear to the colour of the text.
	{ "fade-in", 2, { "0.3s", "0s", "", "" }, "opacity(clamp(0, (age() - char-index() * p1) / p0, 1))", "p0 + p1 * char-count()" },
	// pop(<from>, <duration>, <step>): from <from> times its size to its size, overshooting a little (ease out back).
	{ "pop", 3, { "0", "0.25s", "0s", "" }, "transform(scale(calc(p0 + (1 - p0) * (1 + 2.70158 * pow(clamp(0, (age() - char-index() * p2) / p1, 1) - 1, 3) + 1.70158 * pow(clamp(0, (age() - char-index() * p2) / p1, 1) - 1, 2)))))", "p1 + p2 * char-count()" },
};

const Preset *find_preset(const String &p_name) {
	for (const Preset &p : presets) {
		if (css_ascii_eq(p_name, p.name)) {
			return &p;
		}
	}
	return nullptr;
}

// ---- Parsing ----

struct ExprParser {
	const StyleContext &ctx;
	TextFxExpr &out;
	const TextFxExpr *params = nullptr; // p0, p1 ... of a preset
	int param_count = 0;
	int depth = 0;

	ExprParser(const StyleContext &p_ctx, TextFxExpr &r_out) :
			ctx(p_ctx), out(r_out) {}

	int add(const TextFxExpr::Node &p_node) {
		if (out.nodes.size() >= MAX_NODES) {
			return -1;
		}
		out.nodes.push_back(p_node);
		return out.nodes.size() - 1;
	}
	int add_const(double p_value, TextFxKind p_kind) {
		TextFxExpr::Node n;
		n.op = TextFxExpr::OP_CONST;
		n.kind = p_kind;
		n.value = p_value;
		return add(n);
	}
	TextFxKind kind_of(int p_node) const { return out.nodes[p_node].kind; }

	// A copy of another expression's nodes in this one; its root's index.
	int inject(const TextFxExpr &p_expr) {
		if (p_expr.nodes.is_empty() || out.nodes.size() + p_expr.nodes.size() > MAX_NODES) {
			return -1;
		}
		const int base = out.nodes.size();
		for (int i = 0; i < p_expr.nodes.size(); i++) {
			TextFxExpr::Node n = p_expr.nodes[i];
			n.a = n.a >= 0 ? n.a + base : -1;
			n.b = n.b >= 0 ? n.b + base : -1;
			n.c = n.c >= 0 ? n.c + base : -1;
			out.nodes.push_back(n);
		}
		out.uses_elapsed = out.uses_elapsed || p_expr.uses_elapsed;
		return out.nodes.size() - 1;
	}

	// The kind of a sum of two values: the same, or a number beside anything (a bare number is lenient), else not allowed.
	static bool combine(TextFxKind p_a, TextFxKind p_b, TextFxKind &r_kind) {
		if (p_a == p_b) {
			r_kind = p_a;
			return true;
		}
		if (p_a == TFK_NUM) {
			r_kind = p_b;
			return true;
		}
		if (p_b == TFK_NUM) {
			r_kind = p_a;
			return true;
		}
		return false;
	}

	int binary(TextFxExpr::Op p_op, int p_a, int p_b, TextFxKind p_kind) {
		if (p_a < 0 || p_b < 0) {
			return -1;
		}
		TextFxExpr::Node n;
		n.op = p_op;
		n.kind = p_kind;
		n.a = p_a;
		n.b = p_b;
		return add(n);
	}

	int parse_sum(TokenReader &r) {
		int left = parse_product(r);
		while (left >= 0) {
			const bool plus = r.peek_delim('+');
			const bool minus = r.peek_delim('-');
			if (!plus && !minus) {
				break;
			}
			r.next();
			const int right = parse_product(r);
			if (right < 0) {
				return -1;
			}
			TextFxKind kind;
			if (!combine(kind_of(left), kind_of(right), kind)) {
				return -1;
			}
			left = binary(plus ? TextFxExpr::OP_ADD : TextFxExpr::OP_SUB, left, right, kind);
		}
		return left;
	}

	int parse_product(TokenReader &r) {
		int left = parse_unary(r);
		while (left >= 0) {
			const bool mul = r.peek_delim('*');
			const bool div = r.peek_delim('/');
			if (!mul && !div) {
				break;
			}
			r.next();
			const int right = parse_unary(r);
			if (right < 0) {
				return -1;
			}
			const TextFxKind ka = kind_of(left), kb = kind_of(right);
			TextFxKind kind = TFK_NUM;
			if (mul) {
				if (ka == TFK_NUM) {
					kind = kb;
				} else if (kb == TFK_NUM) {
					kind = ka;
				} else {
					return -1;
				}
			} else if (kb == TFK_NUM) {
				kind = ka;
			} else if (ka == kb) {
				kind = TFK_NUM;
			} else {
				return -1;
			}
			left = binary(mul ? TextFxExpr::OP_MUL : TextFxExpr::OP_DIV, left, right, kind);
		}
		return left;
	}

	int parse_unary(TokenReader &r) {
		if (r.peek_delim('-')) {
			r.next();
			const int v = parse_unary(r);
			if (v < 0) {
				return -1;
			}
			TextFxExpr::Node n;
			n.op = TextFxExpr::OP_NEG;
			n.kind = kind_of(v);
			n.a = v;
			return add(n);
		}
		if (r.peek_delim('+')) {
			r.next();
		}
		return parse_primary(r);
	}

	// Parses a block's tokens as a whole expression.
	int parse_block(TokenReader &r_inner) {
		const int v = parse_sum(r_inner);
		return v >= 0 && r_inner.at_end() ? v : -1;
	}

	bool split_args(TokenReader &r_inner, Vector<TokenReader> &r_args) {
		TokenReader part;
		while (r_inner.split_comma(part)) {
			r_args.push_back(part);
		}
		return !r_args.is_empty();
	}

	int parse_primary(TokenReader &r) {
		const CssToken *k = r.peek();
		if (!k || depth > MAX_DEPTH) {
			return -1;
		}
		switch (k->type) {
			case CSS_TOKEN_NUMBER: {
				const double v = k->number;
				r.next();
				return add_const(v, TFK_NUM);
			}
			case CSS_TOKEN_PERCENTAGE: {
				const double v = k->number / 100.0;
				r.next();
				return add_const(v, TFK_PCT);
			}
			case CSS_TOKEN_DIMENSION: {
				const String unit = k->value.to_lower();
				const double n = k->number;
				if (unit == "s") {
					r.next();
					return add_const(n, TFK_TIME);
				}
				if (unit == "ms") {
					r.next();
					return add_const(n / 1000.0, TFK_TIME);
				}
				if (unit == "deg") {
					r.next();
					return add_const(n * PI_D / 180.0, TFK_ANGLE);
				}
				if (unit == "rad") {
					r.next();
					return add_const(n, TFK_ANGLE);
				}
				if (unit == "grad") {
					r.next();
					return add_const(n * PI_D / 200.0, TFK_ANGLE);
				}
				if (unit == "turn") {
					r.next();
					return add_const(n * 2.0 * PI_D, TFK_ANGLE);
				}
				// A length: the style package's own parser knows em, rem, vw, pt and the rest.
				TokenReader one(k, 1);
				float px = 0.0f;
				if (!css_parse_length(one, ctx, px)) {
					return -1;
				}
				r.next();
				return add_const(px, TFK_LEN);
			}
			case CSS_TOKEN_IDENT: {
				const String name = k->value.to_lower();
				if (name == "pi") {
					r.next();
					return add_const(PI_D, TFK_NUM);
				}
				if (name == "e") {
					r.next();
					return add_const(Math::E, TFK_NUM);
				}
				if (name.length() == 2 && name[0] == 'p' && name[1] >= '0' && name[1] <= '9' && params) {
					const int idx = name[1] - '0';
					if (idx < param_count) {
						r.next();
						return inject(params[idx]);
					}
				}
				return -1;
			}
			case CSS_TOKEN_OPEN_PAREN: {
				TokenReader inner;
				r.enter_block(inner);
				depth++;
				const int v = parse_block(inner);
				depth--;
				return v;
			}
			case CSS_TOKEN_FUNCTION:
				return parse_function(r, k->value.to_lower());
			default:
				return -1;
		}
	}

	int env_function(TokenReader &r, TextFxExpr::Op p_op, TextFxKind p_kind) {
		TokenReader inner;
		r.enter_block(inner);
		if (!inner.at_end()) {
			return -1;
		}
		TextFxExpr::Node n;
		n.op = p_op;
		n.kind = p_kind;
		if (p_op == TextFxExpr::OP_ELAPSED || p_op == TextFxExpr::OP_AGE) {
			out.uses_elapsed = true;
		}
		return add(n);
	}

	int parse_function(TokenReader &r, const String &p_name) {
		if (p_name == "char-index") {
			return env_function(r, TextFxExpr::OP_CHAR_INDEX, TFK_NUM);
		}
		if (p_name == "char-count") {
			return env_function(r, TextFxExpr::OP_CHAR_COUNT, TFK_NUM);
		}
		if (p_name == "word-index") {
			return env_function(r, TextFxExpr::OP_WORD_INDEX, TFK_NUM);
		}
		if (p_name == "word-count") {
			return env_function(r, TextFxExpr::OP_WORD_COUNT, TFK_NUM);
		}
		if (p_name == "elapsed") {
			return env_function(r, TextFxExpr::OP_ELAPSED, TFK_TIME);
		}
		if (p_name == "age") {
			return env_function(r, TextFxExpr::OP_AGE, TFK_TIME);
		}
		TokenReader inner;
		r.enter_block(inner);
		depth++;
		const int v = parse_math(inner, p_name);
		depth--;
		return v;
	}

	int parse_math(TokenReader &r_inner, const String &p_name) {
		if (p_name == "calc" || p_name == "-webkit-calc") {
			return parse_block(r_inner);
		}
		// round(<strategy>?, a, b?)
		int round_mode = 0;
		bool is_round = p_name == "round";
		if (is_round) {
			static const CssKeyword strategies[] = { { "nearest", 0 }, { "up", 1 }, { "down", 2 }, { "to-zero", 3 } };
			TokenReader probe = r_inner;
			const CssToken *k = probe.peek();
			const int m = k && k->type == CSS_TOKEN_IDENT ? css_find_keyword(k->value, strategies) : -1;
			if (m >= 0) {
				round_mode = m;
				r_inner.next();
				if (!r_inner.accept(CSS_TOKEN_COMMA)) {
					return -1;
				}
			}
		}
		Vector<int> args;
		TokenReader part;
		while (r_inner.split_comma(part)) {
			const int v = parse_block(part);
			if (v < 0) {
				return -1;
			}
			args.push_back(v);
		}
		const int n = args.size();
		if (n == 0) {
			return -1;
		}
		TextFxExpr::Node node;
		node.a = args[0];
		node.kind = kind_of(args[0]);
		auto fixed = [&](TextFxExpr::Op p_op, int p_count, TextFxKind p_kind) {
			if (n != p_count) {
				return -1;
			}
			node.op = p_op;
			node.kind = p_kind;
			node.b = p_count > 1 ? args[1] : -1;
			node.c = p_count > 2 ? args[2] : -1;
			return add(node);
		};
		if (p_name == "sin") {
			return fixed(TextFxExpr::OP_SIN, 1, TFK_NUM);
		}
		if (p_name == "cos") {
			return fixed(TextFxExpr::OP_COS, 1, TFK_NUM);
		}
		if (p_name == "tan") {
			return fixed(TextFxExpr::OP_TAN, 1, TFK_NUM);
		}
		if (p_name == "asin") {
			return fixed(TextFxExpr::OP_ASIN, 1, TFK_ANGLE);
		}
		if (p_name == "acos") {
			return fixed(TextFxExpr::OP_ACOS, 1, TFK_ANGLE);
		}
		if (p_name == "atan") {
			return fixed(TextFxExpr::OP_ATAN, 1, TFK_ANGLE);
		}
		if (p_name == "atan2") {
			TextFxKind k;
			if (n != 2 || !combine(kind_of(args[0]), kind_of(args[1]), k)) {
				return -1;
			}
			return fixed(TextFxExpr::OP_ATAN2, 2, TFK_ANGLE);
		}
		if (p_name == "abs") {
			return fixed(TextFxExpr::OP_ABS, 1, kind_of(args[0]));
		}
		if (p_name == "sign") {
			return fixed(TextFxExpr::OP_SIGN, 1, TFK_NUM);
		}
		if (p_name == "sqrt") {
			return fixed(TextFxExpr::OP_SQRT, 1, TFK_NUM);
		}
		if (p_name == "exp") {
			return fixed(TextFxExpr::OP_EXP, 1, TFK_NUM);
		}
		if (p_name == "log") {
			return fixed(TextFxExpr::OP_LOG, 1, TFK_NUM);
		}
		if (p_name == "pow") {
			return fixed(TextFxExpr::OP_POW, 2, TFK_NUM);
		}
		if (p_name == "min" || p_name == "max" || p_name == "hypot") {
			const TextFxExpr::Op op = p_name == "min" ? TextFxExpr::OP_MIN : p_name == "max" ? TextFxExpr::OP_MAX
																							 : TextFxExpr::OP_HYPOT;
			int acc = args[0];
			TextFxKind kind = kind_of(acc);
			for (int i = 1; i < n; i++) {
				if (!combine(kind, kind_of(args[i]), kind)) {
					return -1;
				}
				acc = binary(op, acc, args[i], kind);
				if (acc < 0) {
					return -1;
				}
			}
			out.nodes.write[acc].kind = kind;
			return acc;
		}
		if (p_name == "clamp") {
			TextFxKind k1, k2;
			if (n != 3 || !combine(kind_of(args[0]), kind_of(args[1]), k1) || !combine(k1, kind_of(args[2]), k2)) {
				return -1;
			}
			return fixed(TextFxExpr::OP_CLAMP, 3, k2);
		}
		if (p_name == "mod" || p_name == "rem") {
			TextFxKind k;
			if (n != 2 || !combine(kind_of(args[0]), kind_of(args[1]), k)) {
				return -1;
			}
			return fixed(p_name == "mod" ? TextFxExpr::OP_MOD : TextFxExpr::OP_REM, 2, k);
		}
		if (is_round) {
			if (n > 2) {
				return -1;
			}
			TextFxKind k = kind_of(args[0]);
			if (n == 2 && !combine(k, kind_of(args[1]), k)) {
				return -1;
			}
			node.value = round_mode;
			return fixed(TextFxExpr::OP_ROUND, n, k);
		}
		if (p_name == "rand") {
			int acc = args[0];
			for (int i = 1; i < n; i++) {
				acc = binary(TextFxExpr::OP_RAND, acc, args[i], TFK_NUM);
				if (acc < 0) {
					return -1;
				}
			}
			if (n == 1) {
				TextFxExpr::Node r;
				r.op = TextFxExpr::OP_RAND;
				r.kind = TFK_NUM;
				r.a = acc;
				return add(r);
			}
			return acc;
		}
		return -1;
	}
};

bool parse_expr_arg(TokenReader &r_part, const StyleContext &p_ctx, TextFxExpr &r_out, const TextFxExpr *p_params, int p_param_count) {
	r_out = TextFxExpr();
	ExprParser parser(p_ctx, r_out);
	parser.params = p_params;
	parser.param_count = p_param_count;
	const int root = parser.parse_sum(r_part);
	if (root < 0 || !r_part.at_end()) {
		r_out = TextFxExpr();
		return false;
	}
	// Every production adds its node last, so the root of a parsed expression is the last node.
	if (root != r_out.nodes.size() - 1) {
		r_out = TextFxExpr();
		return false;
	}
	return true;
}

// ---- Effects ----

// hsl(): the channels of a colour, as expressions.
bool parse_hsl(TokenReader &r_inner, const StyleContext &p_ctx, const TextFxExpr *p_params, int p_param_count, TextFxEffect &r_effect) {
	// Split off `/ alpha` at the top level, then the three channels by commas or by spaces.
	const CssToken *toks = r_inner.t + r_inner.i;
	const int count = r_inner.n - r_inner.i;
	int depth = 0, slash = -1;
	for (int i = 0; i < count; i++) {
		const CssTokenType t = toks[i].type;
		if (t == CSS_TOKEN_FUNCTION || t == CSS_TOKEN_OPEN_PAREN) {
			depth++;
		} else if (t == CSS_TOKEN_CLOSE_PAREN) {
			depth--;
		} else if (depth == 0 && t == CSS_TOKEN_DELIM && toks[i].value.length() == 1 && toks[i].value[0] == '/') {
			slash = i;
			break;
		}
	}
	TokenReader main_part(toks, slash >= 0 ? slash : count);
	Vector<TextFxExpr> channels;
	bool commas = false;
	int comma_depth = 0;
	for (int i = 0; i < (slash >= 0 ? slash : count); i++) {
		const CssTokenType t = toks[i].type;
		if (t == CSS_TOKEN_FUNCTION || t == CSS_TOKEN_OPEN_PAREN) {
			comma_depth++;
		} else if (t == CSS_TOKEN_CLOSE_PAREN) {
			comma_depth--;
		} else if (comma_depth == 0 && t == CSS_TOKEN_COMMA) {
			commas = true;
		}
	}
	if (commas) {
		TokenReader part;
		while (main_part.split_comma(part)) {
			TextFxExpr e;
			if (!parse_expr_arg(part, p_ctx, e, p_params, p_param_count)) {
				return false;
			}
			channels.push_back(e);
		}
	} else {
		while (!main_part.at_end() && channels.size() < 4) {
			TextFxExpr e;
			ExprParser parser(p_ctx, e);
			parser.params = p_params;
			parser.param_count = p_param_count;
			const int root = parser.parse_sum(main_part);
			if (root < 0 || root != e.nodes.size() - 1) {
				return false;
			}
			channels.push_back(e);
		}
		if (!main_part.at_end()) {
			return false;
		}
	}
	if (channels.size() == 4 && slash < 0) {
		// hsla(h, s, l, a)
	} else if (channels.size() != 3) {
		return false;
	}
	if (slash >= 0) {
		TokenReader alpha(toks + slash + 1, count - slash - 1);
		TextFxExpr a;
		if (!parse_expr_arg(alpha, p_ctx, a, p_params, p_param_count)) {
			return false;
		}
		channels.push_back(a);
	}
	r_effect.hue = channels[0];
	r_effect.sat = channels[1];
	r_effect.light = channels[2];
	if (channels.size() > 3) {
		r_effect.alpha = channels[3];
	}
	r_inner.i = r_inner.n;
	return true;
}

bool kind_is_fraction_like(TextFxKind p_kind) {
	return p_kind == TFK_NUM || p_kind == TFK_PCT;
}

// One entry of the list, or of a preset's body, added to r_effects.
bool parse_effect_item(TokenReader &r, const StyleContext &p_ctx, const TextFxExpr *p_params, int p_param_count, Vector<TextFxEffect> &r_effects, int p_depth);

bool parse_transform_block(TokenReader &r_inner, const StyleContext &p_ctx, const TextFxExpr *p_params, int p_param_count, TextFxEffect &r_effect) {
	auto combine = [&](TextFxExpr &r_dst, const TextFxExpr &p_src, TextFxExpr::Op p_op) {
		if (r_dst.is_empty()) {
			r_dst = p_src;
			return;
		}
		TextFxExpr merged;
		ExprParser p(p_ctx, merged);
		const int a = p.inject(r_dst);
		const int b = p.inject(p_src);
		TextFxExpr::Node n;
		n.op = p_op;
		n.kind = r_dst.kind();
		n.a = a;
		n.b = b;
		merged.nodes.push_back(n);
		r_dst = merged;
	};
	bool any = false;
	while (!r_inner.at_end()) {
		const CssToken *k = r_inner.peek();
		if (!k || k->type != CSS_TOKEN_FUNCTION) {
			return false;
		}
		const String name = k->value.to_lower();
		TokenReader args_reader;
		r_inner.enter_block(args_reader);
		Vector<TextFxExpr> args;
		TokenReader part;
		while (args_reader.split_comma(part)) {
			TextFxExpr e;
			if (!parse_expr_arg(part, p_ctx, e, p_params, p_param_count)) {
				return false;
			}
			args.push_back(e);
		}
		const int n = args.size();
		auto length_like = [](const TextFxExpr &e) { return e.kind() == TFK_LEN || e.kind() == TFK_NUM; };
		auto angle_like = [](const TextFxExpr &e) { return e.kind() == TFK_ANGLE || e.kind() == TFK_NUM; };
		if (name == "translate" || name == "translatex" || name == "translatey") {
			if (n < 1 || n > (name == "translate" ? 2 : 1) || !length_like(args[0]) || (n > 1 && !length_like(args[1]))) {
				return false;
			}
			if (name == "translatey") {
				combine(r_effect.ty, args[0], TextFxExpr::OP_ADD);
			} else {
				combine(r_effect.tx, args[0], TextFxExpr::OP_ADD);
				if (n > 1) {
					combine(r_effect.ty, args[1], TextFxExpr::OP_ADD);
				}
			}
		} else if (name == "rotate" || name == "rotatez") {
			if (n != 1 || !angle_like(args[0])) {
				return false;
			}
			// A bare number is degrees: bring it to radians so the sum is in one unit.
			TextFxExpr rad = args[0];
			if (rad.kind() == TFK_NUM) {
				TextFxExpr scaled;
				ExprParser p(p_ctx, scaled);
				const int a = p.inject(rad);
				const int c = p.add_const(PI_D / 180.0, TFK_NUM);
				TextFxExpr::Node m;
				m.op = TextFxExpr::OP_MUL;
				m.kind = TFK_ANGLE;
				m.a = a;
				m.b = c;
				scaled.nodes.push_back(m);
				rad = scaled;
			}
			combine(r_effect.rot, rad, TextFxExpr::OP_ADD);
		} else if (name == "scale" || name == "scalex" || name == "scaley") {
			if (n < 1 || n > (name == "scale" ? 2 : 1)) {
				return false;
			}
			for (int i = 0; i < n; i++) {
				if (!kind_is_fraction_like(args[i].kind())) {
					return false;
				}
			}
			if (name == "scalex") {
				combine(r_effect.sx, args[0], TextFxExpr::OP_MUL);
			} else if (name == "scaley") {
				combine(r_effect.sy, args[0], TextFxExpr::OP_MUL);
			} else {
				combine(r_effect.sx, args[0], TextFxExpr::OP_MUL);
				combine(r_effect.sy, n > 1 ? args[1] : args[0], TextFxExpr::OP_MUL);
			}
		} else {
			return false;
		}
		any = true;
	}
	return any;
}

bool parse_effect_item(TokenReader &r, const StyleContext &p_ctx, const TextFxExpr *p_params, int p_param_count, Vector<TextFxEffect> &r_effects, int p_depth) {
	const CssToken *k = r.peek();
	if (!k || p_depth > 2) {
		return false;
	}
	String name;
	TokenReader inner;
	if (k->type == CSS_TOKEN_IDENT) {
		name = k->value.to_lower();
		r.next();
	} else if (k->type == CSS_TOKEN_FUNCTION) {
		name = k->value.to_lower();
		r.enter_block(inner);
	} else {
		return false;
	}
	TextFxEffect fx;
	if (name == "transform") {
		if (!parse_transform_block(inner, p_ctx, p_params, p_param_count, fx)) {
			return false;
		}
	} else if (name == "opacity") {
		if (!parse_expr_arg(inner, p_ctx, fx.opacity, p_params, p_param_count) || !kind_is_fraction_like(fx.opacity.kind())) {
			return false;
		}
	} else if (name == "color") {
		const CssToken *c = inner.peek();
		if (c && c->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(c->value, "hsl") || css_ascii_eq(c->value, "hsla"))) {
			TokenReader hsl;
			inner.enter_block(hsl);
			if (!parse_hsl(hsl, p_ctx, p_params, p_param_count, fx) || !inner.at_end()) {
				return false;
			}
		} else {
			Color col;
			if (!css_parse_color(inner, p_ctx, col) || !inner.at_end()) {
				return false;
			}
			fx.has_static_color = true;
			fx.static_color = col;
		}
	} else if (const Preset *preset = find_preset(name)) {
		if (p_depth > 0) {
			return false; // a preset's body does not use presets
		}
		Vector<TextFxExpr> params;
		params.resize(preset->param_count);
		int given = 0;
		if (k->type == CSS_TOKEN_FUNCTION) {
			TokenReader part;
			while (inner.split_comma(part)) {
				if (given >= preset->param_count || !parse_expr_arg(part, p_ctx, params.write[given], nullptr, 0)) {
					return false;
				}
				given++;
			}
		}
		for (int i = given; i < preset->param_count; i++) {
			CssTokenList toks;
			css_tokenize(preset->defaults[i], toks);
			TokenReader dr(toks);
			if (!parse_expr_arg(dr, p_ctx, params.write[i], nullptr, 0)) {
				return false;
			}
		}
		CssTokenList body;
		css_tokenize(preset->body, body);
		TokenReader br(body);
		if (!parse_effect_item(br, p_ctx, params.ptr(), params.size(), r_effects, p_depth + 1)) {
			return false;
		}
		if (preset->settle) {
			CssTokenList st;
			css_tokenize(preset->settle, st);
			TokenReader sr(st);
			TextFxEffect &last = r_effects.write[r_effects.size() - 1];
			if (!parse_expr_arg(sr, p_ctx, last.settle, params.ptr(), params.size())) {
				return false;
			}
		}
		return true;
	} else {
		if (name == "none") {
			return false;
		}
		// A script effect: its arguments are numbers, known now.
		fx.script = StringName(name);
		if (k->type == CSS_TOKEN_FUNCTION) {
			TokenReader part;
			while (inner.split_comma(part)) {
				TextFxExpr e;
				if (!parse_expr_arg(part, p_ctx, e, nullptr, 0) || e.uses_elapsed) {
					return false;
				}
				fx.args.push_back(e.eval(TextFxEnv()));
			}
		}
		if (fx.args.size() > 16) {
			return false;
		}
	}
	r_effects.push_back(fx);
	return true;
}

} // namespace

// ---- Evaluation ----

double TextFxExpr::_eval(int p_node, const TextFxEnv &p_env) const {
	const Node &n = nodes[p_node];
	auto a = [&]() { return _eval(n.a, p_env); };
	auto b = [&]() { return _eval(n.b, p_env); };
	switch (n.op) {
		case OP_CONST:
			return n.value;
		case OP_CHAR_INDEX:
			return p_env.char_index;
		case OP_CHAR_COUNT:
			return p_env.char_count;
		case OP_WORD_INDEX:
			return p_env.word_index;
		case OP_WORD_COUNT:
			return p_env.word_count;
		case OP_ELAPSED:
			return p_env.elapsed;
		case OP_AGE:
			return p_env.age;
		case OP_ADD:
			return a() + b();
		case OP_SUB:
			return a() - b();
		case OP_MUL:
			return a() * b();
		case OP_DIV: {
			const double d = b();
			return d == 0.0 ? 0.0 : a() / d;
		}
		case OP_NEG:
			return -a();
		case OP_SIN:
			return Math::sin(a());
		case OP_COS:
			return Math::cos(a());
		case OP_TAN:
			return Math::tan(a());
		case OP_ASIN:
			return Math::asin(CLAMP(a(), -1.0, 1.0));
		case OP_ACOS:
			return Math::acos(CLAMP(a(), -1.0, 1.0));
		case OP_ATAN:
			return Math::atan(a());
		case OP_ATAN2:
			return Math::atan2(a(), b());
		case OP_ABS:
			return Math::abs(a());
		case OP_SIGN: {
			const double v = a();
			return v > 0 ? 1.0 : v < 0 ? -1.0
									   : 0.0;
		}
		case OP_MIN:
			return MIN(a(), b());
		case OP_MAX:
			return MAX(a(), b());
		case OP_CLAMP: {
			const double lo = a(), hi = _eval(n.c, p_env);
			return MAX(lo, MIN(b(), hi));
		}
		case OP_MOD: {
			const double d = b();
			if (d == 0.0) {
				return 0.0;
			}
			const double v = a();
			return v - d * Math::floor(v / d);
		}
		case OP_REM: {
			const double d = b();
			return d == 0.0 ? 0.0 : Math::fmod(a(), d);
		}
		case OP_POW:
			return Math::pow(a(), b());
		case OP_SQRT:
			return Math::sqrt(MAX(a(), 0.0));
		case OP_HYPOT: {
			const double x = a(), y = b();
			return Math::sqrt(x * x + y * y);
		}
		case OP_EXP:
			return Math::exp(a());
		case OP_LOG: {
			const double v = a();
			return v > 0.0 ? Math::log(v) : 0.0;
		}
		case OP_ROUND: {
			const double step = n.b >= 0 ? b() : 1.0;
			if (step == 0.0) {
				return a();
			}
			const double q = a() / step;
			double r = 0.0;
			switch ((int)n.value) {
				case 1:
					r = Math::ceil(q);
					break;
				case 2:
					r = Math::floor(q);
					break;
				case 3:
					r = q < 0 ? Math::ceil(q) : Math::floor(q);
					break;
				default:
					r = Math::floor(q + 0.5);
					break;
			}
			return r * step;
		}
		case OP_RAND: {
			// A hash of the arguments' bits, folded left to right: a(b(c)) with `a` the seed so far.
			const double x = a();
			double y = 0.0;
			if (n.b >= 0) {
				y = b();
			}
			uint64_t h = 0x9E3779B97F4A7C15ULL;
			auto mix = [&](double p_v) {
				const float f = (float)p_v;
				uint32_t bits = 0;
				memcpy(&bits, &f, sizeof(bits));
				h ^= bits + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
				h *= 0xBF58476D1CE4E5B9ULL;
				h ^= h >> 29;
			};
			mix(x);
			mix(y);
			return (double)(h >> 40) / (double)(1ULL << 24);
		}
	}
	return 0.0;
}

double TextFxExpr::eval(const TextFxEnv &p_env) const {
	if (nodes.is_empty()) {
		return 0.0;
	}
	const double v = _eval(nodes.size() - 1, p_env);
	return Math::is_finite(v) ? v : 0.0;
}

double TextFxExpr::eval_radians(const TextFxEnv &p_env) const {
	const double v = eval(p_env);
	return kind() == TFK_ANGLE ? v : v * PI_D / 180.0;
}

double TextFxExpr::eval_fraction(const TextFxEnv &p_env, bool p_bare_is_percent) const {
	const double v = eval(p_env);
	return kind() == TFK_NUM && p_bare_is_percent ? v / 100.0 : v;
}

TextFxExpr TextFxExpr::make_const(double p_value, TextFxKind p_kind) {
	TextFxExpr e;
	Node n;
	n.op = OP_CONST;
	n.kind = p_kind;
	n.value = p_value;
	e.nodes.push_back(n);
	return e;
}

bool TextFxExpr::parse(TokenReader &r_reader, const StyleContext &p_ctx, TextFxExpr &r_out) {
	return parse_expr_arg(r_reader, p_ctx, r_out, nullptr, 0);
}

bool TextFxEffect::uses_elapsed() const {
	return tx.uses_elapsed || ty.uses_elapsed || rot.uses_elapsed || sx.uses_elapsed || sy.uses_elapsed || opacity.uses_elapsed || hue.uses_elapsed || sat.uses_elapsed || light.uses_elapsed || alpha.uses_elapsed || is_script();
}

namespace {
Color hsl_to_color(double p_h_deg, double p_s, double p_l, double p_a) {
	const double h = Math::fposmod(p_h_deg, 360.0) / 60.0;
	const double s = CLAMP(p_s, 0.0, 1.0), l = CLAMP(p_l, 0.0, 1.0);
	const double c = (1.0 - Math::abs(2.0 * l - 1.0)) * s;
	const double x = c * (1.0 - Math::abs(Math::fmod(h, 2.0) - 1.0));
	double r = 0, g = 0, b = 0;
	if (h < 1) {
		r = c, g = x;
	} else if (h < 2) {
		r = x, g = c;
	} else if (h < 3) {
		g = c, b = x;
	} else if (h < 4) {
		g = x, b = c;
	} else if (h < 5) {
		r = x, b = c;
	} else {
		r = c, b = x;
	}
	const double m = l - c / 2.0;
	return Color((float)(r + m), (float)(g + m), (float)(b + m), (float)CLAMP(p_a, 0.0, 1.0));
}
} // namespace

void HtmlUI::text_fx_eval(const TextFxProgram &p_program, const TextFxEnv &p_env, bool p_reduced_motion, TextFxScriptHost *p_host, GlyphFx &r_fx) {
	TextFxEnv env = p_env;
	if (p_reduced_motion) {
		env.elapsed = 0.0f;
		env.age = 1e9f; // settled
	}
	for (const TextFxEffect &e : p_program.effects) {
		if (e.is_script()) {
			if (p_host) {
				p_host->apply_script_effect(e.script, e.args, env, p_reduced_motion, r_fx);
			}
			continue;
		}
		if (!p_reduced_motion) {
			if (!e.tx.is_empty()) {
				r_fx.dx += (float)e.tx.eval_px(env);
			}
			if (!e.ty.is_empty()) {
				r_fx.dy += (float)e.ty.eval_px(env);
			}
			if (!e.rot.is_empty()) {
				r_fx.rotation += (float)e.rot.eval_radians(env);
			}
			if (!e.sx.is_empty()) {
				r_fx.sx *= (float)e.sx.eval_fraction(env, false);
			}
			if (!e.sy.is_empty()) {
				r_fx.sy *= (float)e.sy.eval_fraction(env, false);
			}
		}
		if (!e.opacity.is_empty()) {
			r_fx.tint.a *= (float)CLAMP(e.opacity.eval_fraction(env, false), 0.0, 1.0);
		}
		if (e.has_static_color) {
			r_fx.tint.r = e.static_color.r;
			r_fx.tint.g = e.static_color.g;
			r_fx.tint.b = e.static_color.b;
			r_fx.tint.a *= e.static_color.a;
			r_fx.replace_rgb = true;
		} else if (!e.hue.is_empty()) {
			double h = e.hue.eval(env);
			if (e.hue.kind() == TFK_ANGLE) {
				h = h * 180.0 / PI_D;
			}
			const double s = e.sat.eval_fraction(env, true);
			const double l = e.light.eval_fraction(env, true);
			const double a = e.alpha.is_empty() ? 1.0 : e.alpha.eval_fraction(env, false);
			const Color c = hsl_to_color(h, s, l, a);
			r_fx.tint.r = c.r;
			r_fx.tint.g = c.g;
			r_fx.tint.b = c.b;
			r_fx.tint.a *= c.a;
			r_fx.replace_rgb = true;
		}
	}
}

double HtmlUI::text_fx_settle_time(const TextFxProgram &p_program, int p_char_count) {
	double settle = 0.0;
	TextFxEnv env;
	env.char_count = (float)p_char_count;
	for (const TextFxEffect &e : p_program.effects) {
		if (!e.uses_elapsed()) {
			continue;
		}
		if (e.is_script() || e.settle.is_empty()) {
			return -1.0;
		}
		settle = MAX(settle, e.settle.eval(env));
	}
	return settle;
}

// ---- The property ----

bool HtmlUI::css_parse_text_effects(TokenReader &r_reader, const StyleContext &p_ctx, Ref<TextFxProgram> &r_out) {
	r_out.unref();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	const int start = r_reader.i;
	Ref<TextFxProgram> program;
	program.instantiate();
	while (!r_reader.at_end()) {
		if (program->effects.size() >= 16) {
			return false;
		}
		if (!parse_effect_item(r_reader, p_ctx, nullptr, 0, program->effects, 0)) {
			return false;
		}
	}
	if (program->effects.is_empty()) {
		return false;
	}
	for (const TextFxEffect &e : program->effects) {
		program->uses_elapsed = program->uses_elapsed || e.uses_elapsed();
		program->has_script = program->has_script || e.is_script();
	}
	program->source = css_serialize_tokens(r_reader.t + start, r_reader.i - start).strip_edges();
	r_out = program;
	return true;
}

String HtmlUI::css_serialize_text_effects(const Ref<TextFxProgram> &p_program) {
	return p_program.is_valid() ? p_program->source : String("none");
}
