/**************************************************************************/
/*  text_effects.h                                                        */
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

#include "core/math/color.h"
#include "core/object/ref_counted.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Per-glyph text effects (`-godot-text-effect`, task 292). The property is a list of effects; each effect is a few CSS math
// expressions, one per channel (a translation, a rotation, a scale, an opacity, a colour), evaluated for every glyph of the
// text, every frame, in paint: nothing here touches layout.
//
// The expressions are CSS Values 4's math (calc(), sin(), cos(), clamp(), pow(), round(), mod() ...) with the units px, em, s, ms,
// deg, rad, turn and %, plus the functions the engine adds, in the manner of Values 5's sibling-index() and sibling-count(), which
// give an element its place among its siblings: char-index(), char-count(), word-index(), word-count() give a glyph its place in
// the text of the element the effect is on, elapsed() the time since that text appeared, and age() the time since the glyph itself
// was revealed (the same as elapsed() without a typewriter). rand(a, b, ...) is a repeatable pseudo random number in [0, 1) made
// from its arguments.
//
// The named effects (wave, shake, tornado, jitter, pulse, rainbow, fade-in, pop) are not code: they are templates in this form,
// listed in text_effects.cpp, so what a preset does can be read, copied and changed in a style sheet. Anything else with arguments
// is a script effect: an HtmlTextEffect registered under that name (view/html_text_effect.h).

namespace HtmlUI {

struct TokenReader;
struct StyleContext;

// What a value is, to catch a wrong channel at parse time (a time given as a rotation) and to know how a bare number is read: a
// number is px for a translation, degrees for an angle, a percentage figure for the saturation and lightness of hsl().
enum TextFxKind : uint8_t {
	TFK_NUM,
	TFK_LEN, // px
	TFK_TIME, // seconds
	TFK_ANGLE, // radians
	TFK_PCT, // a fraction
};

// The glyph an expression is evaluated for.
struct TextFxEnv {
	float char_index = 0.0f; // the glyph's grapheme cluster, counted in logical order from 0 in the element the effect is on
	float char_count = 1.0f;
	float word_index = 0.0f;
	float word_count = 1.0f;
	float elapsed = 0.0f; // seconds since the element's text appeared
	float age = 0.0f; // seconds since the glyph was revealed
};

class TextFxExpr {
public:
	enum Op : uint8_t {
		OP_CONST,
		OP_CHAR_INDEX,
		OP_CHAR_COUNT,
		OP_WORD_INDEX,
		OP_WORD_COUNT,
		OP_ELAPSED,
		OP_AGE,
		OP_ADD,
		OP_SUB,
		OP_MUL,
		OP_DIV,
		OP_NEG,
		OP_SIN,
		OP_COS,
		OP_TAN,
		OP_ASIN,
		OP_ACOS,
		OP_ATAN,
		OP_ATAN2,
		OP_ABS,
		OP_SIGN,
		OP_MIN,
		OP_MAX,
		OP_CLAMP,
		OP_MOD,
		OP_REM,
		OP_POW,
		OP_SQRT,
		OP_HYPOT,
		OP_EXP,
		OP_LOG,
		OP_ROUND, // value: 0 nearest, 1 up, 2 down, 3 to-zero
		OP_RAND,
	};
	struct Node {
		Op op = OP_CONST;
		TextFxKind kind = TFK_NUM;
		int32_t a = -1;
		int32_t b = -1;
		int32_t c = -1;
		double value = 0.0;
	};
	Vector<Node> nodes; // the root is the last
	// Made by optimise(): the constants in their places, and the nodes that are not constants, in order, so evaluating works those out and
	// copies the rest. Empty when the expression was not optimised (then every node is worked out).
	Vector<double> plan_values;
	Vector<int32_t> plan_ops;
	bool uses_elapsed = false; // reads elapsed() or age(): it changes as time goes by

	bool is_empty() const { return nodes.is_empty(); }
	TextFxKind kind() const { return nodes.is_empty() ? TFK_NUM : nodes[nodes.size() - 1].kind; }
	double eval(const TextFxEnv &p_env) const;
	// Folds the nodes whose inputs are all constants into constants, merges nodes that are the same, and drops what the root does not
	// read, so evaluating walks as few nodes as the expression needs. The numbers it gives do not change (a folded node is evaluated by
	// the same code, in the same order).
	void optimise();
	// By what the channel means of a number: px for a length, radians for an angle (a bare number is degrees), a fraction for a
	// percentage (a bare number is a percentage figure), seconds for a time.
	double eval_px(const TextFxEnv &p_env) const { return eval(p_env); }
	double eval_radians(const TextFxEnv &p_env) const;
	double eval_fraction(const TextFxEnv &p_env, bool p_bare_is_percent) const;
	static TextFxExpr make_const(double p_value, TextFxKind p_kind = TFK_NUM);
	// Parses the tokens, up to the end of the reader or a top level comma, as an additive expression of terms.
	static bool parse(TokenReader &r_reader, const StyleContext &p_ctx, TextFxExpr &r_out);

private:
	// The value of one node, from the values of the nodes before it (every node's inputs come first, the root is last).
	static double _apply(const Node &p_node, const double *p_values, const TextFxEnv &p_env);
};

// What the effects together made of one glyph. Rotation and scale turn about the middle of the glyph's cell.
struct GlyphFx {
	float dx = 0.0f; // px
	float dy = 0.0f;
	float rotation = 0.0f; // radians
	float sx = 1.0f;
	float sy = 1.0f;
	Color tint = Color(1, 1, 1, 1); // multiplies the glyph's colour; with replace_rgb its rgb replaces it
	bool replace_rgb = false;
	bool visible = true; // false: the glyph is not drawn (not revealed yet)

	bool is_identity() const { return visible && dx == 0.0f && dy == 0.0f && rotation == 0.0f && sx == 1.0f && sy == 1.0f && !replace_rgb && tint == Color(1, 1, 1, 1); }
	bool has_linear_transform() const { return rotation != 0.0f || sx != 1.0f || sy != 1.0f; }
	bool has_transform() const { return dx != 0.0f || dy != 0.0f || rotation != 0.0f || sx != 1.0f || sy != 1.0f; }
};

// One effect of the list: a few channel expressions, or a script effect called by name.
struct TextFxEffect {
	TextFxExpr tx, ty; // px
	TextFxExpr rot; // an angle
	TextFxExpr sx, sy; // scale factors (a percentage is a fraction)
	TextFxExpr opacity;
	TextFxExpr hue, sat, light, alpha; // hsl(): the colour's channels, `alpha` empty is opaque
	bool has_static_color = false;
	Color static_color;
	// Time after which the effect no longer changes (fade-in, pop): the expression gives seconds, with char_count set. Empty: it
	// never settles as long as it reads elapsed() or age().
	TextFxExpr settle;
	// A script effect: an HtmlTextEffect registered under this name, with these arguments (evaluated at parse time).
	StringName script;
	Vector<double> args;

	bool is_script() const { return script != StringName(); }
	bool has_color() const { return has_static_color || !hue.is_empty(); }
	bool uses_elapsed() const;
};

// The computed value of `-godot-text-effect`, shared by every style that has it.
class TextFxProgram : public RefCounted {
public:
	Vector<TextFxEffect> effects;
	String source; // serialised, which is also what two programs are compared by
	bool uses_elapsed = false;
	bool has_script = false;
};

// A hook the script effects go through, which the view implements.
class TextFxScriptHost {
public:
	virtual ~TextFxScriptHost() {}
	// Lets the effect called p_name change p_fx; false when none is registered under that name.
	virtual bool apply_script_effect(const StringName &p_name, const Vector<double> &p_args, const TextFxEnv &p_env, bool p_reduced_motion, GlyphFx &r_fx) = 0;
};

// Runs every effect of the program on one glyph. Under reduced motion the movement is left out (translation, rotation, scale) and
// the rest is shown at rest: the colours as at elapsed() 0, an opacity as it is once settled.
void text_fx_eval(const TextFxProgram &p_program, const TextFxEnv &p_env, bool p_reduced_motion, TextFxScriptHost *p_host, GlyphFx &r_fx);
// The seconds after which nothing in the program changes any more for a text of p_count graphemes, or -1 when it never settles.
double text_fx_settle_time(const TextFxProgram &p_program, int p_char_count);

// What the effects did, for tests and tuning (task 691): counted only between text_fx_stats_enable(true) and (false), on one thread.
struct TextFxStats {
	uint64_t program_builds = 0; // a declaration read into a program
	uint64_t program_hits = 0; // a declaration answered by a program read before
	uint64_t node_visits = 0; // expression nodes the evaluator touched
};
void text_fx_stats_enable(bool p_enable);
// For tests: false reads expressions as written, with no folding, so the folded ones can be held against them.
void text_fx_optimise_enable(bool p_enable);
// Frees the programs kept for declarations read before (at exit).
void css_text_effects_cache_clear();
TextFxStats text_fx_stats();
void text_fx_stats_reset();

// `-godot-text-effect: none | <effect>+`. Fails on anything it cannot read (the declaration is then dropped).
bool css_parse_text_effects(TokenReader &r_reader, const StyleContext &p_ctx, Ref<TextFxProgram> &r_out);
String css_serialize_text_effects(const Ref<TextFxProgram> &p_program);

} // namespace HtmlUI
