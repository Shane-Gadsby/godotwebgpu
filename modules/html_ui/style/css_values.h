/**************************************************************************/
/*  css_values.h                                                          */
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

#include "computed_style.h"
#include "css_properties.gen.h"
#include "style_engine.h"

// Internal API of the style package: value parsing, computation and serialisation. Not a contract header.

namespace HtmlUI {

// ---- Small helpers ----

// How many times a value was computed from the size of the viewport (a vw, vh, vmin or cq unit with no container, a media feature on
// the width, the height, the aspect ratio or the orientation). A style engine that sees this count move while it styles knows its
// styles depend on the viewport's size; one that never does can take a resize without restyling anything.
uint32_t css_viewport_read_count();
// Reads of the font's own measures (ex, ch, cap, ic and lh lengths) while a style is worked out: the style engine compares it before and
// after one, and a style that read any is marked (ComputedStyle::reads_font_metrics) so a face that arrives later restyles it.
uint32_t css_font_metric_read_count();
void css_note_viewport_read();
// The same for the viewport's height alone (a vh, vb, vmin or vmax unit, cqh with no container, a media feature on the height, the aspect
// ratio or the orientation): an HtmlView whose styles read it has no content height of its own to give as a minimum, or its minimum would
// follow its height and the view would grow every frame (a 100vh div with a margin around it).
uint32_t css_viewport_height_read_count();
void css_note_viewport_height_read();

// ASCII case-insensitive comparison of a token's text with a lower-case C string.
bool css_ascii_eq(const String &p_text, const char *p_lower);

struct CssKeyword {
	const char *name;
	int value;
};
// Index into p_table (count entries) of the keyword equal to p_ident, ASCII case-insensitively; -1 if none.
int css_find_keyword(const String &p_ident, const CssKeyword *p_table, int p_count);
template <int N>
_FORCE_INLINE_ int css_find_keyword(const String &p_ident, const CssKeyword (&p_table)[N]) {
	int i = css_find_keyword(p_ident, p_table, N);
	return i < 0 ? -1 : p_table[i].value;
}
template <int N>
_FORCE_INLINE_ const char *css_keyword_name(int p_value, const CssKeyword (&p_table)[N]) {
	for (int i = 0; i < N; i++) {
		if (p_table[i].value == p_value) {
			return p_table[i].name;
		}
	}
	return "";
}

// A cursor over a token list that skips whitespace.
struct TokenReader {
	const CssToken *t = nullptr;
	int n = 0;
	int i = 0;

	TokenReader() {}
	TokenReader(const CssTokenList &p_list) :
			t(p_list.ptr()), n(p_list.size()) {}
	TokenReader(const CssToken *p_tokens, int p_count) :
			t(p_tokens), n(p_count) {}

	void skip_ws() {
		while (i < n && t[i].type == CSS_TOKEN_WHITESPACE) {
			i++;
		}
	}
	bool at_end() {
		skip_ws();
		return i >= n || t[i].type == CSS_TOKEN_EOF;
	}
	const CssToken *peek() {
		return at_end() ? nullptr : &t[i];
	}
	const CssToken *next() {
		if (at_end()) {
			return nullptr;
		}
		return &t[i++];
	}
	bool peek_type(CssTokenType p_type) {
		const CssToken *k = peek();
		return k && k->type == p_type;
	}
	bool peek_ident(const char *p_lower) {
		const CssToken *k = peek();
		return k && k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, p_lower);
	}
	bool accept_ident(const char *p_lower) {
		if (peek_ident(p_lower)) {
			i++;
			return true;
		}
		return false;
	}
	bool accept(CssTokenType p_type) {
		if (peek_type(p_type)) {
			i++;
			return true;
		}
		return false;
	}
	bool peek_delim(char32_t p_c) {
		const CssToken *k = peek();
		return k && k->type == CSS_TOKEN_DELIM && k->value.length() == 1 && k->value[0] == p_c;
	}
	bool accept_delim(char32_t p_c) {
		if (peek_delim(p_c)) {
			i++;
			return true;
		}
		return false;
	}
	// Positioned on a FUNCTION or OPEN_PAREN / OPEN_SQUARE token: consumes through the matching close and returns the
	// tokens inside in r_inner.
	bool enter_block(TokenReader &r_inner);
	// Reads the tokens up to (not including) the next top-level comma into r_part and consumes the comma. False when
	// the reader is at its end.
	bool split_comma(TokenReader &r_part);
	TokenReader rest() const {
		return TokenReader(t + i, n - i);
	}
};

// ---- Font metrics ----

struct FontMetrics {
	float ascent = 0.0f;
	float descent = 0.0f;
	float line_gap = 0.0f;
	float x_height = 0.0f;
	float cap_height = 0.0f;
	float zero_advance = 0.0f; // advance of "0" ('ch')
	float ideograph_advance = 0.0f; // 'ic'
};
// The fields of FontMetrics that cost a glyph measurement: a provider fills them only when asked (ascent, descent, line_gap and
// ideograph_advance are always filled).
enum FontMetricField : uint32_t {
	FONT_METRIC_X_HEIGHT = 1,
	FONT_METRIC_CAP_HEIGHT = 2,
	FONT_METRIC_ZERO_ADVANCE = 4,
	FONT_METRIC_ALL = 7,
};
typedef bool (*FontMetricsProvider)(const ComputedStyle &p_style, FontMetrics &r_metrics, uint32_t p_fields);
// The layout package registers the real font lookup; without one, proportional estimates of a typical serif font are used.
void css_set_font_metrics_provider(FontMetricsProvider p_provider);
FontMetrics css_get_font_metrics(const ComputedStyle &p_style, uint32_t p_fields = FONT_METRIC_ALL);

// ---- Calc ----

class CalcNode : public RefCounted {
	GDCLASS(CalcNode, RefCounted);

public:
	enum Op : uint8_t {
		OP_LEAF, // px + pct%
		OP_SUM, // args[0] + args[1]
		OP_SCALE, // args[0] * scale
		OP_MIN, // min(args...)
		OP_MAX, // max(args...)
		OP_CLAMP, // max(args[0], min(args[1], args[2]))
		OP_ANCHOR, // anchor(<name>? <side>, <fallback>?): the edge of an anchor box; args[0] is the fallback when there is one
		OP_ANCHOR_SIZE, // anchor-size(<name>? <size>, <fallback>?)
		OP_SIZE, // `size` inside calc-size(): the size the basis keyword stands for (eval()'s p_size)
	};
	// anchor()'s side and anchor-size()'s size keywords.
	enum AnchorSide : uint8_t {
		ANCHOR_TOP,
		ANCHOR_RIGHT,
		ANCHOR_BOTTOM,
		ANCHOR_LEFT,
		ANCHOR_START,
		ANCHOR_END,
		ANCHOR_SELF_START,
		ANCHOR_SELF_END,
		ANCHOR_CENTER,
		ANCHOR_INSIDE,
		ANCHOR_OUTSIDE,
		ANCHOR_PERCENT, // anchor_percent
		ANCHOR_SIZE_WIDTH,
		ANCHOR_SIZE_HEIGHT,
		ANCHOR_SIZE_BLOCK,
		ANCHOR_SIZE_INLINE,
		ANCHOR_SIZE_SELF_BLOCK,
		ANCHOR_SIZE_SELF_INLINE,
	};
	// What anchor() and anchor-size() ask while a box with anchors is being laid out (layout/anchor_layout.cpp installs one).
	struct AnchorResolver {
		bool failed = false; // an anchor() or anchor-size() without a fallback found no anchor: the property computes as auto
		virtual bool anchor(const StringName &p_name, bool p_has_name, uint8_t p_side, float p_percent, float &r_value) = 0;
		virtual bool anchor_size(const StringName &p_name, bool p_has_name, uint8_t p_size, float &r_value) = 0;
		virtual ~AnchorResolver() {}
	};
	static AnchorResolver *anchor_resolver;
	bool uses_anchor() const;
	StringName anchor_name;
	bool anchor_has_name = false;
	uint8_t anchor_side = ANCHOR_TOP;
	float anchor_percent = 0.0f;
	Op op = OP_LEAF;
	float px = 0.0f;
	float pct = 0.0f;
	float scale = 1.0f;
	Vector<Ref<CalcNode>> args;

	// p_size is what `size` stands for in a calc-size() (the intrinsic size the basis keyword gives); 0 elsewhere.
	float eval(float p_basis, float p_size = 0.0f) const;
	bool uses_size() const; // an OP_SIZE leaf somewhere
	// A copy of this tree with every `size` leaf replaced by p_with (calc-size() with a length or another calc-size() as its basis).
	Ref<CalcNode> substitute_size(const Ref<CalcNode> &p_with) const;
	String to_text() const; // The inside of calc(): "10px + 50%", used for serialisation.
	static bool equal(const CalcNode *p_a, const CalcNode *p_b);
	static Ref<CalcNode> make_leaf(float p_px, float p_pct);
};

// The result of parsing a calc()/min()/max()/clamp() (or a plain numeric token) in some value context.
struct CalcValue {
	enum Type : uint8_t {
		NUMBER,
		LENGTH_PERCENT, // <length>, <percentage> or a mix (px, pct)
		ANGLE, // number holds degrees
		TIME, // number holds seconds
	};
	Type type = NUMBER;
	double number = 0.0;
	float px = 0.0f;
	float pct = 0.0f;
	Ref<CalcNode> node; // Set when the expression cannot be reduced to px + pct.
	bool has_length = false; // A length (px) component took part; false for a pure percentage.

	bool is_linear() const { return node.is_null(); }
};

// ---- Computation context ----

struct StyleContext {
	ComputedStyle *style = nullptr; // The style being built (scratch for validation).
	const ComputedStyle *parent = nullptr;
	const ComputedStyle *font_basis = nullptr; // What em/ex/ch/lh refer to: style normally, parent for font-size.
	float root_font_size = 16.0f;
	float text_scale = 1.0f; // MediaEnvironment::text_scale
	float device_pixel_ratio = 1.0f; // MediaEnvironment::device_pixel_ratio (image-set() picks by it)
	bool prefers_dark = false; // MediaEnvironment::prefers_dark (color-scheme: light dark follows it)
	bool allow_hdr_colors = false; // MediaEnvironment::allow_hdr_colors
	float absolute_scale = 1.0f; // Multiplies absolute and viewport lengths; set to text_scale only while font-size is parsed
	float viewport_w = 1280.0f;
	float viewport_h = 720.0f;
	// Container query length units (cqw, cqh, cqi, cqb, cqmin, cqmax): the content box of the nearest ancestor query container
	// that contains that axis, in px. Negative: there is none, and the unit is the small viewport unit instead.
	float cq_width = -1.0f;
	float cq_height = -1.0f;
	const String *base_path = nullptr; // For url() resolution.
	// The direction of the element being styled, which the inline-start and inline-end properties resolve against (the
	// cascade sets it once `direction` has been applied; validation leaves it at ltr).
	bool rtl = false;
	// The writing mode of the element being styled (WritingMode), which the block-start and block-end properties and the inline
	// ones resolve against with `rtl`; set like rtl, once `writing-mode` has been applied.
	uint8_t wm = 0;
	// The document is in quirks mode: width, margin, padding, border-width and a few more take a unitless length (px), and color,
	// background-color and border-color a hex colour without its `#` (the Quirks Mode Standard's unitless length and hashless hex
	// colour quirks); css_apply_longhand() handles both, shorthands only for margin, padding, border-width and border-color.
	bool quirks = false;
	const Dom *dom = nullptr; // For attr().
	NodeId node = INVALID_NODE;
	// Written by the font-size property: 0..7 for xx-small..xxx-large, 8 for any other value, -1 untouched.
	mutable int font_size_keyword = -1;
	// Percentages of font-size-relative values etc. never need more than this.
	const ComputedStyle &basis() const { return font_basis ? *font_basis : *style; }
	Color current_color() const { return style ? style->color : Color(0, 0, 0); }
};

// ---- Numbers, lengths, angles, times ----

String css_format_number(double p_value); // Up to 6 significant digits, no trailing zeros, "-0" -> "0".
// The number a script's double is once it has been written as CSS text and read back (css_format_number() then the tokenizer), made without the
// text: the 6 significant digits, whether the text would have had a decimal point. False for NaN and infinity, which have no number.
bool css_round_number(double p_value, double &r_number, bool &r_integer);

enum LengthFlags : uint32_t {
	LP_AUTO = 1 << 0,
	LP_NONE = 1 << 1,
	LP_CONTENT_KEYWORDS = 1 << 2, // min-content, max-content, fit-content
	LP_NORMAL = 1 << 3,
	LP_NO_PERCENT = 1 << 4,
	LP_NON_NEGATIVE = 1 << 5,
	LP_FIT_CONTENT_FUNCTION = 1 << 6,
};

// Converts a dimension with a length unit to px. False for an unknown unit.
bool css_length_unit_to_px(const String &p_unit, double p_value, const StyleContext &p_ctx, float &r_px);

bool css_parse_calc(TokenReader &r_reader, const StyleContext &p_ctx, CalcValue &r_out); // At a FUNCTION token.
Length css_length_from_calc(const CalcValue &p_value);

// <length-percentage> and the keywords p_flags allow. Consumes the value on success; on failure the reader is unspecified.
bool css_parse_length_percentage(TokenReader &r_reader, const StyleContext &p_ctx, Length &r_out, uint32_t p_flags = 0);
bool css_parse_length(TokenReader &r_reader, const StyleContext &p_ctx, float &r_px, bool p_non_negative = false); // Also bare 0.
bool css_parse_number(TokenReader &r_reader, const StyleContext &p_ctx, double &r_out); // <number> or calc() to a number.
bool css_parse_integer(TokenReader &r_reader, const StyleContext &p_ctx, int &r_out);
bool css_parse_angle(TokenReader &r_reader, const StyleContext &p_ctx, double &r_degrees, bool p_zero_ok = false);
bool css_parse_time(TokenReader &r_reader, const StyleContext &p_ctx, double &r_seconds);
bool css_parse_percentage_or_number(TokenReader &r_reader, const StyleContext &p_ctx, double &r_fraction); // 50% and 0.5 -> 0.5
bool css_parse_position(TokenReader &r_reader, const StyleContext &p_ctx, Length r_out[2], int p_max_items = 4); // <position>, 1 to 4 values.

// ---- Colours ----

// Named colours, hex, rgb()/rgba()/hsl()/hsla()/hwb()/lab()/lch()/oklab()/oklch()/color()/color-mix(), transparent,
// currentcolor (resolved from p_ctx.style) and the system colours.
bool css_parse_color(TokenReader &r_reader, const StyleContext &p_ctx, Color &r_out);
String css_serialize_color(const Color &p_color); // "rgb(0, 0, 0)" / "rgba(0, 0, 0, 0.5)" as getComputedStyle does.
// A `color-mix()` as Chrome serialises one: the space (oklab and a shorter hue are left out), the colours (currentcolor kept, the others as
// rgb()), and the percentages completed to a pair unless they are the even split. p_computed is a registered custom property's computed
// value: named colours become rgb() and a pair over 100% is scaled to it. Empty when the tokens are not one color-mix() function.
String css_serialize_color_mix(const CssToken *p_tokens, int p_count, bool p_computed);
bool css_named_color(const String &p_name, Color &r_out);
// The names compared by css_named_color() since the process began (a work counter for the tests: a lookup is a search of the sorted
// table, a handful of comparisons, not a scan of every name), and the lookup the old way (a scan of the table), the tests' oracle.
uint64_t css_named_color_compare_count();
bool css_named_color_by_scan(const String &p_name, Color &r_out);
// Every named colour the parser knows (red, rebeccapurple ...), in the table's order: the names an editor offers for a colour value.
Vector<String> css_get_named_color_names();
// The name of an opaque colour that has one (`red`, `rebeccapurple`), empty for any other.
String css_color_name_of(const Color &p_color);
// A colour as the components of a CSS colour function: hsl (degrees, 0..1, 0..1), hwb (degrees, 0..1, 0..1), lab, lch (L 0..100, chroma, degrees),
// oklab and oklch (L 0..1). False for any other name. The editor writes a picked colour back in the notation it replaces.
bool css_color_components(const Color &p_color, const String &p_space, double r_values[3]);
// The scheme a style is drawn with: dark when color-scheme says dark alone, or light and dark while the user prefers dark.
bool css_resolve_scheme_dark(uint8_t p_scheme, bool p_prefers_dark);
bool css_dark_system_color(const String &p_name, Color &r_out); // the system colours Chrome changes under color-scheme: dark
Color css_srgb_to_linear(const Color &p_c);
Color css_linear_to_srgb(const Color &p_c);

// ---- Images ----

bool css_parse_gradient(TokenReader &r_reader, const StyleContext &p_ctx, Gradient &r_out); // At a *-gradient( FUNCTION.
String css_resolve_url(const String &p_url, const String &p_base_path);
bool css_parse_url(TokenReader &r_reader, const StyleContext &p_ctx, String &r_url); // url(...) token or function.
bool css_parse_image(TokenReader &r_reader, const StyleContext &p_ctx, BackgroundLayer &r_layer, bool p_allow_shader = false); // none, url(), image-set(), gradient, and shader() when p_allow_shader
bool css_parse_image_set(TokenReader &r_reader, const StyleContext &p_ctx, String &r_url, float &r_resolution); // the option for the device pixel ratio

// ---- Shader values (style/css_shader_value.cpp) ----

// A value for a shader uniform whose type is not known yet: one to four numbers (lengths are px, percentages fractions) as a float or
// Vector2/3/4, a url() as a String, true/false as a bool, anything else a colour as a Color.
bool css_parse_shader_value(TokenReader &r_reader, const StyleContext &p_ctx, Variant &r_out);
bool css_parse_shader_param(TokenReader &r_part, const StyleContext &p_ctx, ShaderParam &r_out); // `name value`
// `shader(url(x.gdshader) | "x.gdshader" [, name value]*)`, at the `shader(` function.
bool css_parse_shader_function(TokenReader &r_reader, const StyleContext &p_ctx, String &r_url, Vector<ShaderParam> &r_args);

// ---- Misc value grammars ----

bool css_parse_easing(TokenReader &r_reader, const StyleContext &p_ctx, EasingFunction &r_out);
String css_serialize_easing(const EasingFunction &p_easing);
float css_easing_eval(const EasingFunction &p_easing, float p_t);
bool css_parse_shadow_list(TokenReader &r_reader, const StyleContext &p_ctx, bool p_box, Vector<Shadow> &r_out);
bool css_parse_transform_list(TokenReader &r_reader, const StyleContext &p_ctx, Vector<TransformFunction> &r_out);
// filter / backdrop-filter: none, or a list of filter functions (and url() of a ShaderMaterial, a fork extension). Percentages become numbers.
bool css_parse_filter_list(TokenReader &r_reader, const StyleContext &p_ctx, Vector<FilterFunction> &r_out, bool p_allow_shader = false); // shader() only for `filter`: a backdrop has no element picture of its own to hand a shader
// offset-path and its companions (style/css_motion_path.cpp).
bool css_parse_offset_path(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out);
bool css_parse_offset_rotate(TokenReader &r_reader, const StyleContext &p_ctx, bool &r_auto, float &r_angle);
bool css_parse_offset_position(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out);
bool css_parse_offset_anchor(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out);
String css_serialize_offset_path(const MotionStyle &p_motion);
String css_serialize_offset_rotate(const MotionStyle &p_motion);
String css_serialize_offset_anchor(const MotionStyle &p_motion);
String css_serialize_offset_position(const MotionStyle &p_motion);
String css_serialize_offset(const MotionStyle &p_motion); // the shorthand
// -1: not one of the five longhands, 0: invalid value, 1: stored.
int css_apply_motion_longhand(CssProp p_prop, TokenReader &r_reader, const StyleContext &p_ctx, ComputedStyle &r_style);
bool css_copy_motion_property(CssProp p_prop, const ComputedStyle &p_from, ComputedStyle &r_to);
bool css_motion_styles_differ(const ComputedStyle &p_a, const ComputedStyle &p_b);
String css_serialize_motion_property(CssProp p_prop, const ComputedStyle &p_style);
bool css_lerp_motion(CssProp p_prop, const ComputedStyle &p_a, const ComputedStyle &p_b, double p_t, ComputedStyle &r_out);
// clip-path and -webkit-box-reflect (style/css_clip_mask.cpp).
bool css_parse_clip_path(TokenReader &r_reader, const StyleContext &p_ctx, ClipPath &r_out);
String css_serialize_basic_shape(const BasicShape &p_shape);
String css_serialize_clip_path(const ClipPath &p_clip);
// Basic shapes of the same kind blend; false when the two do not (the value then flips halfway).
bool css_lerp_clip_path(const ClipPath &p_a, const ClipPath &p_b, double p_t, ClipPath &r_out);
bool css_parse_box_reflect(TokenReader &r_reader, const StyleContext &p_ctx, BoxReflect &r_out);
String css_serialize_box_reflect(const BoxReflect &p_reflect, const String &p_image);
// The mask longhands, -webkit-text-stroke-*, -webkit-text-fill-color, paint-order, clip-path, -webkit-box-reflect. -1: not one of them,
// 0: invalid value, 1: stored.
int css_apply_masking_longhand(CssProp p_prop, TokenReader &r_reader, const StyleContext &p_ctx, ComputedStyle &r_style);
bool css_copy_masking_property(CssProp p_prop, const ComputedStyle &p_from, ComputedStyle &r_to);
bool css_masking_styles_differ(const ComputedStyle &p_a, const ComputedStyle &p_b);
bool css_serialize_masking_property(CssProp p_prop, const ComputedStyle &p_style, String &r_out, const String &p_reflect_image, const Vector<String> &p_mask_images, const String &p_mask_border_source);
// `<slice> / <width> / <outset> <repeat>`: the part of a mask box image's computed value after its source.
String css_serialize_box_image_geometry(const BorderImageGeometry &p_geometry);
bool css_lerp_mask_position(const ComputedStyle &p_a, const ComputedStyle &p_b, double p_t, ComputedStyle &r_out);
bool css_parse_grid_track_list(TokenReader &r_reader, const StyleContext &p_ctx, GridTrackList &r_out, bool p_allow_line_names = true);
bool css_parse_grid_auto_tracks(TokenReader &r_reader, const StyleContext &p_ctx, Vector<GridTrackSize> &r_out);
bool css_parse_grid_line(TokenReader &r_reader, const StyleContext &p_ctx, GridLine &r_out);
bool css_parse_position_area(TokenReader &r_reader, PositionArea &r_out); // style/css_anchor_values.cpp
String css_serialize_position_area(const PositionArea &p_area);
bool css_parse_position_try_fallbacks(TokenReader &r_reader, Vector<PositionTryOption> &r_out);
String css_serialize_position_try_fallbacks(const Vector<PositionTryOption> &p_list);
bool css_parse_align_value(TokenReader &r_reader, AlignValue &r_out, int p_kind); // 0 content, 1 items, 2 self

// ---- Custom properties and var() ----

// True when the token list contains var(), env(), sibling-index() or sibling-count() (at any depth): a value that is made for each element
// it reaches.
bool css_has_var(const CssTokenList &p_tokens);
bool css_has_var(const CssToken *p_tokens, int p_count);
// The same without the tree counting functions: var() or env(), which only the cascade can answer.
bool css_has_var_function(const CssToken *p_tokens, int p_count);
inline bool css_has_var_function(const CssTokenList &p_tokens) {
	return css_has_var_function(p_tokens.ptr(), p_tokens.size());
}
// Which of the tree counting functions the token list has (CSS_TREE_INDEX: sibling-index(), CSS_TREE_COUNT: sibling-count()), 0 for none.
enum : uint8_t {
	CSS_TREE_INDEX = 1,
	CSS_TREE_COUNT = 2,
};
uint8_t css_tree_functions(const CssToken *p_tokens, int p_count);
inline uint8_t css_tree_functions(const CssTokenList &p_tokens) {
	return css_tree_functions(p_tokens.ptr(), p_tokens.size());
}
// What sibling-index() and sibling-count() answer for the element a value is made for (CSS Values 5, section 8.2): the place of the
// element among the elements of its parent, counted from 1, and how many there are.
struct TreeCounts {
	virtual int sibling_index() = 0;
	virtual int sibling_count() = 0;
	virtual ~TreeCounts() {}
};
// Where var() looks custom properties up. lookup() returns null for a missing or invalid (guaranteed-invalid) property.
struct VarLookup {
	// The environment variables env() reads (MediaEnvironment::env_vars), as CSS text; null when there are none.
	const HashMap<StringName, String> *env_vars = nullptr;
	// The element's place among its siblings. Null for the value of a custom property (which keeps sibling-index() as it is, to be
	// worked out where a property uses it) and wherever there is no element: a function left in a value is then invalid.
	TreeCounts *tree = nullptr;
	virtual const CssTokenList *lookup(const StringName &p_name) = 0;
	virtual ~VarLookup() {}
};
// A copy of the tokens with sibling-index() and sibling-count() replaced by their number, for the check of a declaration before there is
// an element to ask (1 for both). False when a function is written with arguments.
bool css_replace_tree_functions(const CssToken *p_tokens, int p_count, int p_index, int p_count_value, CssTokenList &r_out);
// The most tokens a value made by var() substitution may have, and the longest chain of custom properties that refer to the next.
static constexpr int CSS_MAX_SUBSTITUTED_TOKENS = 65536;
static constexpr int CSS_MAX_VAR_CHAIN = 256;
// Substitutes var() references. False when a reference has no value and no fallback ("invalid at computed-value time").
// Also false when the result would pass CSS_MAX_SUBSTITUTED_TOKENS tokens.
bool css_substitute_var(const CssToken *p_tokens, int p_count, VarLookup &p_lookup, CssTokenList &r_out, int p_depth = 0);
String css_serialize_tokens(const CssToken *p_tokens, int p_count);
String css_serialize_tokens(const CssTokenList &p_tokens);

// ---- Registered custom properties (@property, CSS Properties and Values API Level 1; style/css_registered.cpp) ----

// One alternative of a syntax string: a data type (with an optional `+` / `#` multiplier) or a keyword.
struct CssSyntaxComponent {
	enum Type : uint8_t {
		IDENT, // A keyword: `auto`.
		LENGTH,
		NUMBER,
		PERCENTAGE,
		LENGTH_PERCENTAGE,
		COLOR,
		IMAGE,
		URL,
		INTEGER,
		ANGLE,
		TIME,
		RESOLUTION,
		TRANSFORM_FUNCTION,
		TRANSFORM_LIST,
		CUSTOM_IDENT,
	};
	enum Multiplier : uint8_t {
		MULT_NONE,
		MULT_SPACE, // `+`: a space separated list.
		MULT_COMMA, // `#`: a comma separated list.
	};
	Type type = IDENT;
	Multiplier multiplier = MULT_NONE;
	String ident; // IDENT only.
};

// A parsed `syntax` descriptor. The universal syntax `*` accepts any value and is never typed.
struct CssSyntax {
	bool universal = true;
	Vector<CssSyntaxComponent> components;
};

// Parses a syntax string ("<length> | auto", "<color>#", "*"). False for a string the specification rejects.
bool css_parse_syntax(const String &p_text, CssSyntax &r_syntax);
// Matches a (var()-free) value against the syntax and writes its computed value: lengths in px, angles in deg, times in s,
// colours resolved (currentcolor stays), numbers normalised. False when the value does not match any alternative.
bool css_syntax_compute(const CssSyntax &p_syntax, const CssTokenList &p_value, const StyleContext &p_ctx, CssTokenList &r_computed);
// The texts of computed values of registered properties that were tokenised since the process began (a work counter for the tests: a
// value computed for a thousand elements is tokenised once).
uint64_t css_registered_value_tokenise_count();
// How many times the tokens of a computed value were asked for (what the tokenisations were before the texts were kept).
uint64_t css_registered_value_token_asks();
// The styles made to evaluate media and container conditions in (a work counter for the tests: a thread makes one and reuses it).
uint64_t css_condition_style_make_count();
// A value that depends on nothing outside itself (@property initial-value): no var(), env(), attr(), font or root relative
// units, container units or currentcolor.
bool css_value_is_computationally_independent(const CssTokenList &p_value);
// A value the universal syntax `*` takes as an initial-value: at least one token, balanced, no top-level `;`, `!` or bad token, and not
// a CSS-wide keyword.
bool css_value_is_valid_universal(const CssTokenList &p_value);
// A value with em, ex, ch, ic, lh, cap and the like: its computed value changes with the element's font.
bool css_value_has_font_relative_units(const CssTokenList &p_value);
// Interpolates two computed values of a typed syntax (CSS Properties and Values API, "Animation behavior of custom
// properties"): by component when both match the same alternative, item by item for lists of equal length, otherwise
// (and for keywords, urls, images and the universal syntax) discretely, switching at 50%. p_current resolves currentcolor.
void css_syntax_interpolate(const CssSyntax &p_syntax, const CssTokenList &p_from, const CssTokenList &p_to, double p_t, const Color &p_current, CssTokenList &r_out);
// A pair of computed values of one typed syntax, matched once, so that each tick of an animation or a transition mixes the numbers and
// nothing more (task 686, VAL-4): set() does what css_syntax_interpolate() does before the mixing, at() the mixing, and gives what
// css_syntax_interpolate() gives for the same pair and time.
class CssSyntaxLerp : public RefCounted {
	struct Data;
	Data *data = nullptr;

public:
	void set(const CssSyntax &p_syntax, const CssTokenList &p_from, const CssTokenList &p_to);
	void at(double p_t, const Color &p_current, CssTokenList &r_out) const;
	CssSyntaxLerp();
	~CssSyntaxLerp();
};
// The pairs css_syntax_interpolate() and CssSyntaxLerp::set() matched since the process began (a work counter for the tests).
uint64_t css_syntax_lerp_set_count();
// Shared interpolation helpers (style_animation.cpp).
Color css_lerp_color(const Color &p_a, const Color &p_b, double p_t);
Length css_lerp_length(const Length &p_a, const Length &p_b, double p_t);
bool css_lerp_transforms(const Vector<TransformFunction> &p_a, const Vector<TransformFunction> &p_b, double p_t, Vector<TransformFunction> &r_out);
// Filter lists interpolate function by function; a shorter list is padded with the neutral value of the longer one's functions. False
// when the lists cannot be interpolated (a different function at some position, or a url()): the caller flips halfway.
bool css_lerp_filters(const Vector<FilterFunction> &p_a, const Vector<FilterFunction> &p_b, double p_t, Vector<FilterFunction> &r_out);

// ---- Property machinery (style_apply.cpp, style_shorthand.cpp) ----

CssProp css_property_from_name(const StringName &p_name); // Longhands, shorthands and aliases; CSS_PROP_INVALID if unknown.
bool css_is_inherited(CssProp p_prop);
// Whether a declaration of this property name reaches the descendants: an inherited property, a shorthand that sets one, or a custom
// property (what an "Inherited from" section of a styles pane lists).
bool css_property_name_is_inherited(const String &p_name);
// Whether a declaration of p_declared (a longhand, a shorthand, an alias or a custom property, as written) sets p_property (a longhand
// or custom property name): `margin` sets `margin-top`, `--x` sets only `--x`.
bool css_declaration_sets_property(const String &p_declared, const String &p_property);
_FORCE_INLINE_ bool css_is_shorthand(CssProp p_prop) {
	return p_prop >= CSS_PROP_LONGHAND_COUNT && p_prop < CSS_PROP_COUNT;
}
const CssPropertyInfo &css_property_info(CssProp p_prop);
// Logical properties that depend on the element's direction: margin-inline-start, border-start-end-radius, ... They have no
// field of their own; the cascade applies each as the physical property it names for the element's `direction`.
_FORCE_INLINE_ bool css_is_logical(CssProp p_prop) {
	return p_prop >= CSS_PROP_MARGIN_INLINE_START && p_prop <= CSS_PROP_OVERFLOW_INLINE;
}
// p_prop itself when it is not logical. p_wm is a WritingMode: the block axis and the side the inline axis starts on follow it.
CssProp css_logical_to_physical(CssProp p_prop, bool p_rtl, uint8_t p_wm = 0);

// One longhand's value after shorthand expansion.
struct LonghandValue {
	CssProp prop = CSS_PROP_INVALID;
	CssTokenList value;
};
// Splits a shorthand's value into per-longhand token lists (CSS Cascade: unlisted longhands get their initial value, so
// they are included with an explicit initial). False when the value does not match the shorthand's grammar.
bool css_expand_shorthand(CssProp p_shorthand, const CssTokenList &p_value, const StyleContext &p_ctx, Vector<LonghandValue> &r_out);

// Applies one longhand's value (tokens, without !important) to p_ctx.style. CSS-wide keywords are handled by the caller.
// False when the tokens do not match the property's grammar.
bool css_apply_longhand(CssProp p_prop, const CssToken *p_tokens, int p_count, const StyleContext &p_ctx);
// How many times css_apply_longhand() has parsed a value (any thread). A declared value that a rule gives many elements is parsed once
// when its rule is indexed (css_value_is_context_free()), so this count does not grow with the elements.
uint64_t css_longhand_parse_count();
// Whether the typed value of a declaration is the same for every element it reaches, whatever the element's font, colour, direction,
// parent or the viewport are: only then may it be parsed once into a style (StyleEngine's prepared values) and copied. Judged from the
// tokens and the property alone: a font-relative, viewport or container unit, var(), env(), attr(), url(), currentcolor, a system colour
// and anything unknown say no. A logical property, a shorthand and the properties whose value reads the parent (font-size, font-weight,
// text-align, float, clear, direction, writing-mode, color-scheme, ...) are never context free.
bool css_value_is_context_free(CssProp p_prop, const CssToken *p_tokens, int p_count);
// The position of each longhand in the order css_property_apply_order() gives (CSS_PROP_LONGHAND_COUNT entries).
const uint16_t *css_property_apply_ranks();
// Copies one longhand from p_from to p_to (inherit / initial / unset / animation).
void css_copy_property(CssProp p_prop, const ComputedStyle &p_from, ComputedStyle &p_to);
// Field accessors for animation and serialisation; nullptr when the property is not stored that way.
Length *css_length_field(CssProp p_prop, ComputedStyle &p_style);
float *css_float_field(CssProp p_prop, ComputedStyle &p_style);
Color *css_color_field(CssProp p_prop, ComputedStyle &p_style);
const ComputedStyle &css_initial_style();
void css_style_inherit_from(const ComputedStyle &p_parent, ComputedStyle &r_style); // Copies the inherited longhands.
TextDecoration css_own_decoration(const ComputedStyle &p_style); // what the element's own text-decoration draws
// What a child of p_style has drawn on its text: the lists above p_style and its own line. The style keeps the list it made, so the children of
// one parent share it (they were a list each).
Ref<TextDecorationList> css_decorations_for_children(const ComputedStyle &p_style);
void css_settle_decorations(ComputedStyle &r_style, bool p_marker); // After display, position and float are known: which of the decorations above reach it.
// Post-cascade fix-ups: border/outline widths (0 for none, snapped), blockification, overflow combinations.
void css_style_finalize(ComputedStyle &r_style, const ComputedStyle *p_parent, bool p_is_root);
// Applies the font-size keyword (0..7, from StyleContext::font_size_keyword) for the style's family: monospace is 13px at medium.
void css_apply_font_size_keyword(ComputedStyle &r_style, int p_keyword, float p_scale = 1.0f);
// forced-colors: active (style/forced_colors.cpp): replaces the author colours of a computed style by the system palette
// (CSS Color Adjust 1 section 3), unless the element says forced-color-adjust: none.
void css_apply_forced_colors(ComputedStyle &r_style, const ComputedStyle *p_parent, const Dom &p_dom, NodeId p_node, bool p_is_root, bool p_dark);
// Orders properties so that dependencies (font-size, color, line-height) compute first.
const uint16_t *css_property_apply_order(int &r_count);

// Bit set describing what changed between two styles.
enum StyleDiff : uint8_t {
	STYLE_DIFF_LAYOUT = 1,
	STYLE_DIFF_PAINT = 2,
	STYLE_DIFF_CONTAINING = 8, // Only whether the element is the containing block of absolute and fixed descendants: layout, if it has any.
	STYLE_DIFF_MOVED = 16, // The transform, or what it is worked out with: no layout, but the scroll range around the element may change. Comes with STYLE_DIFF_PAINT.
	STYLE_DIFF_OTHER = 4, // Neither (cursor, pointer-events): still "changed".
	// With STYLE_DIFF_LAYOUT: what changed may alter which boxes the element has (display, position, float, content, text, lists, tables ...), not only how big and
	// where they are. A layout change without it moved a size, a margin, a padding, a border width, a gap or a flex factor and nothing else (task 696): the element
	// keeps its boxes and is laid out again. A diff made by hand, for a style that is new or whose cause is unknown, says STYLE_DIFF_LAYOUT_SHAPE too.
	STYLE_DIFF_LAYOUT_SHAPE = 32,
};
// A layout change that may alter the boxes: what the code that has no field to look at (a new style, a pseudo-element) reports.
constexpr uint8_t STYLE_DIFF_LAYOUT_BOXES = STYLE_DIFF_LAYOUT | STYLE_DIFF_LAYOUT_SHAPE;
uint8_t css_diff_styles(const ComputedStyle &p_a, const ComputedStyle &p_b, bool *r_paint_other = nullptr);
// Whether a value written for p_prop only changes that one field of a computed style: a plain number, px or percentage, or a list of
// transform functions of them, for a property that is not inherited and that nothing else of the style is computed from.
bool css_is_patchable(CssProp p_prop, const CssToken *p_tokens, int p_count);
// Writes such a value into p_ctx's style and says in r_diff what css_diff_styles() would. False, with the style as it was, when it cannot.
bool css_patch_property(CssProp p_prop, const CssToken *p_tokens, int p_count, StyleContext &p_ctx, uint8_t &r_diff);
// Animating in place (style_animation.cpp, StyleEngine::animate()): the longhands whose animated value lives in one field that no
// other longhand shares, and whose change css_diff_styles() reports through that field alone: colours, lengths and numbers with a
// plain field, border radii, the transform family, filters and shadows. An element whose animations touch only these takes its
// frame by writing those fields into its style, with no copy or diff of the whole style.
bool css_property_animates_in_place(CssProp p_prop);
// What css_diff_styles() reports for the one longhand p_prop (STYLE_DIFF_* bits), read from p_a and p_b's field for it only. Not the
// "makes a containing block" part of the diff, which looks at several fields: ask css_property_may_make_containing_block().
uint8_t css_diff_animated_property(CssProp p_prop, const ComputedStyle &p_a, const ComputedStyle &p_b);
// Whether a change of this longhand can change ComputedStyle::makes_containing_block() (the diff then adds STYLE_DIFF_CONTAINING).
bool css_property_may_make_containing_block(CssProp p_prop);
// Whether a change of this longhand moves a size, margin, padding, border width, gap or flex factor and nothing the boxes are made from (a layout change with no STYLE_DIFF_LAYOUT_SHAPE).
bool css_property_is_geometry(CssProp p_prop);
bool css_styles_equal_property(CssProp p_prop, const ComputedStyle &p_a, const ComputedStyle &p_b);

// ---- Serialisation (getComputedStyle) ----

String css_serialize_length(const Length &p_length);
String css_serialize_property(CssProp p_prop, const ComputedStyle &p_style); // Longhands and the common shorthands.
const char *css_cursor_name(uint8_t p_cursor);
const char *css_list_style_type_name(uint8_t p_type);

// True when p_name is a supported property (or a custom property) and p_value parses for it. var() is taken as valid.
bool css_declaration_is_valid(const StringName &p_name, const CssTokenList &p_value);

// ---- Media queries and @supports (style_media.cpp) ----

bool css_media_query_matches(const CssTokenList &p_prelude, const MediaEnvironment &p_env);
bool css_supports_condition_matches(const CssTokenList &p_prelude);

// A parenthesised condition of a media query the engine cannot evaluate, which makes it false without a word (the lint's finding).
struct CssMediaProblem {
	String name; // the feature (as written, lower case) or function
	String message;
	SourceSpan span; // the condition's tokens inside the parentheses
	bool value_problem = false; // the feature is known, what is written for it is not
};
// Every such condition in a @media prelude, in source order.
void css_media_query_problems(const CssTokenList &p_prelude, Vector<CssMediaProblem> &r_problems);

// ---- Container queries (style_media.cpp) ----

// The size query container a container query is evaluated against: the container's content box.
struct ContainerQueryInput {
	float width = 0.0f;
	float height = 0.0f;
	float font_size = 16.0f; // The container's, for em units in the condition.
	// An anchored container (container-type: anchored): where layout placed it. anchored() asks about these.
	bool anchored_known = false;
	bool fallback_used = false; // a position-try fallback is in use (otherwise the box is where its own styles put it)
	PositionTryOption fallback; // which, when one is
	uint8_t side = 0; // AnchorSide
	uint8_t corner = 0; // AnchorCorner
	uint8_t writing = 0; // AnchorWriting bits
};
// The axes (ContainerAxis bits) the size features in an @container prelude read: the query container must contain them all.
// p_has_name: the first token is a container name, not part of the condition.
uint8_t css_container_query_axes(const CssTokenList &p_prelude, bool p_has_name);
bool css_container_query_matches(const CssTokenList &p_prelude, bool p_has_name, const ContainerQueryInput &p_container, const MediaEnvironment &p_env, float p_root_font_size);

// ---- Animation hooks used by the engine (style_animation.cpp) ----

bool css_interpolate_property(CssProp p_prop, const ComputedStyle &p_from, const ComputedStyle &p_to, double p_t, ComputedStyle &r_out);
bool css_property_is_animatable(CssProp p_prop, bool p_allow_discrete);

} // namespace HtmlUI
