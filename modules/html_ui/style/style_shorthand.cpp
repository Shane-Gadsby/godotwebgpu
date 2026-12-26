/**************************************************************************/
/*  style_shorthand.cpp                                                   */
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

#include "css_keyword_tables.h"
#include "css_values.h"

// Shorthand expansion: splits a shorthand's value into per-longhand token lists (CSS Cascade 5 section 7.1; each shorthand's
// grammar in its own specification). Unspecified longhands get the explicit keyword `initial`.

namespace HtmlUI {

namespace {

typedef CssTokenList Toks;

Toks tok(const char *p_text) {
	Toks t;
	css_tokenize(String(p_text), t);
	while (!t.is_empty() && (t[t.size() - 1].type == CSS_TOKEN_EOF || t[t.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		t.remove_at(t.size() - 1);
	}
	return t;
}

Toks tok_str(const String &p_text) {
	Toks t;
	css_tokenize(p_text, t);
	while (!t.is_empty() && (t[t.size() - 1].type == CSS_TOKEN_EOF || t[t.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		t.remove_at(t.size() - 1);
	}
	return t;
}

Toks initial_value() {
	// Every longhand a shorthand leaves out gets one, and tokenising the word each time was a fifth of a page's first shorthand
	// expansions (task 514): built once (a function-local static is initialised under the compiler's lock, and a copy shares the tokens).
	static const Toks initial = tok("initial");
	return initial;
}

CssToken ws_token() {
	CssToken w;
	w.type = CSS_TOKEN_WHITESPACE;
	w.value = " ";
	return w;
}

// Whitespace-separated top-level components (a function or bracket group is one component).
void split_components(const CssToken *t, int n, Vector<Toks> &r_out) {
	int i = 0;
	while (i < n) {
		if (t[i].type == CSS_TOKEN_WHITESPACE || t[i].type == CSS_TOKEN_EOF) {
			i++;
			continue;
		}
		int start = i;
		int depth = 0;
		do {
			CssTokenType k = t[i].type;
			if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
				depth++;
			} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
				depth--;
			}
			i++;
		} while (i < n && depth > 0);
		Toks c;
		for (int j = start; j < i; j++) {
			c.push_back(t[j]);
		}
		r_out.push_back(c);
	}
}

Toks join(const Vector<Toks> &p_parts, int p_from = 0, int p_to = -1) {
	Toks out;
	if (p_to < 0) {
		p_to = p_parts.size();
	}
	for (int i = p_from; i < p_to; i++) {
		if (!out.is_empty()) {
			out.push_back(ws_token());
		}
		out.append_array(p_parts[i]);
	}
	return out;
}

// Splits at top-level occurrences of a delimiter: comma tokens or the delim '/'.
void split_top(const CssToken *t, int n, bool p_comma, Vector<Toks> &r_out) {
	Toks cur;
	int depth = 0;
	for (int i = 0; i < n; i++) {
		CssTokenType k = t[i].type;
		if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
			depth++;
		} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
			depth--;
		}
		bool is_sep = depth == 0 && (p_comma ? k == CSS_TOKEN_COMMA : (k == CSS_TOKEN_DELIM && t[i].value == "/"));
		if (is_sep) {
			r_out.push_back(cur);
			cur = Toks();
		} else {
			cur.push_back(t[i]);
		}
	}
	r_out.push_back(cur);
}

void trim(Toks &r_t) {
	while (!r_t.is_empty() && r_t[0].type == CSS_TOKEN_WHITESPACE) {
		r_t.remove_at(0);
	}
	while (!r_t.is_empty() && r_t[r_t.size() - 1].type == CSS_TOKEN_WHITESPACE) {
		r_t.remove_at(r_t.size() - 1);
	}
}

void put(Vector<LonghandValue> &r_out, CssProp p_prop, const Toks &p_value) {
	LonghandValue v;
	v.prop = p_prop;
	v.value = p_value;
	r_out.push_back(v);
}

struct Scratch {
	ComputedStyle style;
	StyleContext ctx;
	Scratch(const StyleContext &p_ctx) {
		ctx = p_ctx;
		ctx.style = &style;
		ctx.font_size_keyword = -1;
	}
	bool ok(CssProp p_prop, const Toks &p_value) {
		return css_apply_longhand(p_prop, p_value.ptr(), p_value.size(), ctx);
	}
};

bool is_ident(const Toks &c, const char *w) {
	return c.size() == 1 && c[0].type == CSS_TOKEN_IDENT && css_ascii_eq(c[0].value, w);
}

template <int N>
bool is_kw(const Toks &c, const CssKeyword (&p_table)[N]) {
	return c.size() == 1 && c[0].type == CSS_TOKEN_IDENT && css_find_keyword(c[0].value, p_table, N) >= 0;
}

CssProp side_prop(CssProp p_base, int p_side) {
	return (CssProp)(p_base + p_side);
}

// ---- Individual shorthands ----

_NO_INLINE_ bool expand_box4(const CssPropertyInfo &info, CssProp sh, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 4) {
		return false;
	}
	const Toks *by_side[4];
	by_side[0] = &c[0];
	by_side[1] = c.size() > 1 ? &c[1] : &c[0];
	by_side[2] = c.size() > 2 ? &c[2] : &c[0];
	by_side[3] = c.size() > 3 ? &c[3] : (c.size() > 1 ? &c[1] : &c[0]);
	for (int i = 0; i < 4; i++) {
		put(out, (CssProp)css_shorthand_longhands[info.longhand_start + i], *by_side[i]);
	}
	return true;
}

_NO_INLINE_ bool expand_box2(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start], c[0]);
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start + 1], c.size() > 1 ? c[1] : c[0]);
	return true;
}

// border, border-top, border-inline ...: width || style || color.
_NO_INLINE_ bool expand_border_like(const CssPropertyInfo &info, const Toks &v, Scratch &sc, Vector<LonghandValue> &out, CssProp p_w, CssProp p_s, CssProp p_c) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 3) {
		return false;
	}
	Toks w, s, col;
	bool hw = false, hs = false, hc = false;
	for (const Toks &comp : c) {
		if (!hs && sc.ok(p_s, comp)) {
			s = comp;
			hs = true;
		} else if (!hw && sc.ok(p_w, comp)) {
			w = comp;
			hw = true;
		} else if (!hc && sc.ok(p_c, comp)) {
			col = comp;
			hc = true;
		} else {
			return false;
		}
	}
	for (int i = 0; i < info.longhand_count; i++) {
		CssProp lp = (CssProp)css_shorthand_longhands[info.longhand_start + i];
		const char *name = css_property_table[lp].name;
		String n = name;
		if (n.ends_with("-width")) {
			put(out, lp, hw ? w : initial_value());
		} else if (n.ends_with("-style")) {
			put(out, lp, hs ? s : initial_value());
		} else {
			put(out, lp, hc ? col : initial_value());
		}
	}
	return true;
}

_NO_INLINE_ bool expand_radius(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> halves;
	split_top(v.ptr(), v.size(), false, halves);
	if (halves.size() > 2) {
		return false;
	}
	Vector<Toks> hc, vc;
	split_components(halves[0].ptr(), halves[0].size(), hc);
	if (halves.size() == 2) {
		split_components(halves[1].ptr(), halves[1].size(), vc);
	} else {
		vc = hc;
	}
	if (hc.is_empty() || hc.size() > 4 || vc.is_empty() || vc.size() > 4) {
		return false;
	}
	auto corner = [](const Vector<Toks> &l, int i) -> const Toks & {
		// TL, TR, BR, BL.
		switch (l.size()) {
			case 1:
				return l[0];
			case 2:
				return l[i % 2 == 0 ? 0 : 1];
			case 3:
				return i == 0 ? l[0] : (i == 1 || i == 3 ? l[1] : l[2]);
			default:
				return l[i];
		}
	};
	for (int i = 0; i < 4; i++) {
		Toks t = corner(hc, i);
		t.push_back(ws_token());
		t.append_array(corner(vc, i));
		put(out, (CssProp)css_shorthand_longhands[info.longhand_start + i], t);
	}
	return true;
}

bool is_position_start(const CssToken &k) {
	if (k.type == CSS_TOKEN_IDENT) {
		return css_ascii_eq(k.value, "left") || css_ascii_eq(k.value, "right") || css_ascii_eq(k.value, "top") || css_ascii_eq(k.value, "bottom") || css_ascii_eq(k.value, "center");
	}
	return k.type == CSS_TOKEN_DIMENSION || k.type == CSS_TOKEN_PERCENTAGE || k.type == CSS_TOKEN_NUMBER || (k.type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k.value, "calc") || css_ascii_eq(k.value, "min") || css_ascii_eq(k.value, "max") || css_ascii_eq(k.value, "clamp")));
}

String length_text(const Length &l) {
	return css_serialize_length(l);
}

// A background-position component: a written 0% stays 0% (length_text answers a zero length as 0px), which getComputedStyle reads back
// the way Chrome does.
String position_text(const Length &p_l) {
	return p_l.kind == Length::FIXED && p_l.calc.is_null() && p_l.percent_unit && p_l.px == 0.0f && p_l.percent == 0.0f ? String("0%") : css_serialize_length(p_l);
}

_NO_INLINE_ bool expand_background(const CssPropertyInfo &info, const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> layers;
	split_top(v.ptr(), v.size(), true, layers);
	Vector<String> image, px, py, size, repeat, origin, clip, attach;
	Toks color_toks;
	bool have_color = false;
	for (int li = 0; li < layers.size(); li++) {
		Toks &layer = layers.write[li];
		trim(layer);
		if (layer.is_empty()) {
			return false;
		}
		TokenReader r(layer);
		String s_image = "none", s_px = "0%", s_py = "0%", s_size = "auto", s_repeat = "repeat", s_origin = "padding-box", s_clip = "border-box", s_attach = "scroll";
		bool hi = false, hp = false, hr = false, ha = false, ho = false, hc = false;
		bool origin_set = false, clip_set = false;
		while (!r.at_end()) {
			const CssToken *k = r.peek();
			int start = r.i;
			if (k->type == CSS_TOKEN_IDENT && !hr && (css_ascii_eq(k->value, "repeat-x") || css_ascii_eq(k->value, "repeat-y") || css_find_keyword(k->value, kw_bg_repeat1, 4) >= 0)) {
				r.next();
				String t = k->value.to_lower();
				const CssToken *k2 = r.peek();
				if (k2 && k2->type == CSS_TOKEN_IDENT && t != "repeat-x" && t != "repeat-y" && css_find_keyword(k2->value, kw_bg_repeat1, 4) >= 0) {
					t += " " + k2->value.to_lower();
					r.next();
				}
				s_repeat = t;
				hr = true;
			} else if (k->type == CSS_TOKEN_IDENT && !ha && css_find_keyword(k->value, kw_bg_attachment, 3) >= 0) {
				s_attach = k->value.to_lower();
				r.next();
				ha = true;
			} else if (k->type == CSS_TOKEN_IDENT && css_find_keyword(k->value, kw_bg_box, 4) >= 0 && !(css_ascii_eq(k->value, "text") && false)) {
				String b = k->value.to_lower();
				r.next();
				if (!ho) {
					s_origin = b;
					ho = true;
					origin_set = true;
				} else if (!clip_set) {
					s_clip = b;
					clip_set = true;
				} else {
					return false;
				}
			} else if (!hi && ((k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) || k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "url") || css_ascii_eq(k->value, "image-set") || css_ascii_eq(k->value, "-webkit-image-set") || css_ascii_eq(k->value, "shader") || k->value.to_lower().ends_with("gradient"))))) {
				int b = r.i;
				if (k->type == CSS_TOKEN_IDENT) {
					r.next();
				} else if (k->type == CSS_TOKEN_URL) {
					r.next();
				} else {
					TokenReader inner;
					r.enter_block(inner);
				}
				s_image = css_serialize_tokens(layer.ptr() + b, r.i - b);
				hi = true;
			} else if (!hp && is_position_start(*k)) {
				Length pos[2];
				if (!css_parse_position(r, sc.ctx, pos)) {
					return false;
				}
				s_px = position_text(pos[0]);
				s_py = position_text(pos[1]);
				hp = true;
				if (r.accept_delim('/')) {
					int b = r.i;
					if (r.accept_ident("cover") || r.accept_ident("contain")) {
					} else {
						Length l;
						if (!css_parse_length_percentage(r, sc.ctx, l, LP_AUTO | LP_NON_NEGATIVE)) {
							return false;
						}
						const CssToken *k2 = r.peek();
						if (k2 && (k2->type == CSS_TOKEN_DIMENSION || k2->type == CSS_TOKEN_PERCENTAGE || k2->type == CSS_TOKEN_NUMBER || (k2->type == CSS_TOKEN_IDENT && css_ascii_eq(k2->value, "auto")) || (k2->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k2->value, "calc")))) {
							if (!css_parse_length_percentage(r, sc.ctx, l, LP_AUTO | LP_NON_NEGATIVE)) {
								return false;
							}
						}
					}
					s_size = css_serialize_tokens(layer.ptr() + b, r.i - b);
				}
			} else if (!hc) {
				Color c;
				TokenReader save = r;
				if (!css_parse_color(r, sc.ctx, c)) {
					return false;
				}
				if (li != layers.size() - 1) {
					return false;
				}
				color_toks.clear();
				for (int j = save.i; j < r.i; j++) {
					color_toks.push_back(layer[j]);
				}
				have_color = true;
				hc = true;
			} else {
				return false;
			}
			(void)start;
		}
		if (origin_set && !clip_set) {
			s_clip = s_origin;
		}
		image.push_back(s_image);
		px.push_back(s_px);
		py.push_back(s_py);
		size.push_back(s_size);
		repeat.push_back(s_repeat);
		origin.push_back(s_origin);
		clip.push_back(s_clip);
		attach.push_back(s_attach);
	}
	// A longhand that the one layer left at its initial value is the keyword `initial`, not a list of one: `background: red` (the
	// commonest one) then makes no layer and no lists to throw away (task 682).
	auto joined = [](const Vector<String> &l, const char *p_initial) {
		// (one layer only: with more, the longhand's computed value has an entry for each layer)
		const bool all_initial = l.size() == 1 && l[0] == p_initial;
		if (all_initial) {
			return initial_value();
		}
		String s;
		for (int i = 0; i < l.size(); i++) {
			s += (i ? ", " : "") + l[i];
		}
		return tok_str(s);
	};
	for (int i = 0; i < info.longhand_count; i++) {
		CssProp lp = (CssProp)css_shorthand_longhands[info.longhand_start + i];
		switch (lp) {
			case CSS_PROP_BACKGROUND_COLOR:
				put(out, lp, have_color ? color_toks : initial_value());
				break;
			case CSS_PROP_BACKGROUND_IMAGE:
				put(out, lp, joined(image, "none"));
				break;
			case CSS_PROP_BACKGROUND_POSITION_X:
				put(out, lp, joined(px, "0%"));
				break;
			case CSS_PROP_BACKGROUND_POSITION_Y:
				put(out, lp, joined(py, "0%"));
				break;
			case CSS_PROP_BACKGROUND_SIZE:
				put(out, lp, joined(size, "auto"));
				break;
			case CSS_PROP_BACKGROUND_REPEAT:
				put(out, lp, joined(repeat, "repeat"));
				break;
			case CSS_PROP_BACKGROUND_ORIGIN:
				put(out, lp, joined(origin, "padding-box"));
				break;
			case CSS_PROP_BACKGROUND_CLIP:
				put(out, lp, joined(clip, "border-box"));
				break;
			default:
				put(out, lp, joined(attach, "scroll"));
				break;
		}
	}
	return true;
}

// mask: <mask-layer># where a layer is <image> || <position> [/ <size>] || <repeat> || <geometry-box> || [<geometry-box> | no-clip]
// || <compositing-operator> || <masking-mode>.
_NO_INLINE_ bool expand_mask(const CssPropertyInfo &info, const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> layers;
	split_top(v.ptr(), v.size(), true, layers);
	Vector<String> image, pos, size, repeat, origin, clip, composite, mode;
	auto is_box = [](const String &w) {
		return w == "border-box" || w == "padding-box" || w == "content-box" || w == "margin-box" || w == "fill-box" || w == "stroke-box" || w == "view-box";
	};
	for (int li = 0; li < layers.size(); li++) {
		Toks &layer = layers.write[li];
		trim(layer);
		if (layer.is_empty()) {
			return false;
		}
		TokenReader r(layer);
		String s_image = "none", s_pos = "0% 0%", s_size = "auto", s_repeat = "repeat", s_origin = "border-box", s_clip = "border-box", s_composite = "add", s_mode = "match-source";
		bool hi = false, hp = false, hr = false, ho = false, hclip = false, hc = false, hm = false;
		while (!r.at_end()) {
			const CssToken *k = r.peek();
			if (k->type == CSS_TOKEN_IDENT) {
				const String w = k->value.to_lower();
				if (!hr && (w == "repeat-x" || w == "repeat-y" || w == "repeat" || w == "no-repeat" || w == "space" || w == "round")) {
					r.next();
					String t = w;
					const CssToken *k2 = r.peek();
					if (k2 && k2->type == CSS_TOKEN_IDENT && w != "repeat-x" && w != "repeat-y") {
						const String w2 = k2->value.to_lower();
						if (w2 == "repeat" || w2 == "no-repeat" || w2 == "space" || w2 == "round") {
							t += " " + w2;
							r.next();
						}
					}
					s_repeat = t;
					hr = true;
					continue;
				}
				if (is_box(w) || (w == "no-clip" && ho)) {
					r.next();
					if (!ho && w != "no-clip") {
						s_origin = w;
						s_clip = w;
						ho = true;
					} else if (!hclip) {
						s_clip = w;
						hclip = true;
					} else {
						return false;
					}
					continue;
				}
				if (!hc && (w == "add" || w == "subtract" || w == "intersect" || w == "exclude")) {
					s_composite = w;
					hc = true;
					r.next();
					continue;
				}
				if (!hm && (w == "alpha" || w == "luminance" || w == "match-source")) {
					s_mode = w;
					hm = true;
					r.next();
					continue;
				}
				if (w == "no-clip" && !ho) {
					r.next();
					s_clip = w;
					s_origin = "border-box";
					ho = hclip = true;
					continue;
				}
			}
			if (!hi && ((k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) || k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "url") || k->value.to_lower().ends_with("gradient"))))) {
				const int b = r.i;
				if (k->type == CSS_TOKEN_FUNCTION) {
					TokenReader inner;
					r.enter_block(inner);
				} else {
					r.next();
				}
				s_image = css_serialize_tokens(layer.ptr() + b, r.i - b);
				hi = true;
			} else if (!hp && is_position_start(*k)) {
				Length p2[2];
				if (!css_parse_position(r, sc.ctx, p2)) {
					return false;
				}
				s_pos = length_text(p2[0]) + " " + length_text(p2[1]);
				hp = true;
				if (r.accept_delim('/')) {
					const int b = r.i;
					if (r.accept_ident("cover") || r.accept_ident("contain")) {
					} else {
						Length l;
						if (!css_parse_length_percentage(r, sc.ctx, l, LP_AUTO | LP_NON_NEGATIVE)) {
							return false;
						}
						const CssToken *k2 = r.peek();
						if (k2 && (k2->type == CSS_TOKEN_DIMENSION || k2->type == CSS_TOKEN_PERCENTAGE || k2->type == CSS_TOKEN_NUMBER || (k2->type == CSS_TOKEN_IDENT && css_ascii_eq(k2->value, "auto")) || (k2->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k2->value, "calc")))) {
							if (!css_parse_length_percentage(r, sc.ctx, l, LP_AUTO | LP_NON_NEGATIVE)) {
								return false;
							}
						}
					}
					s_size = css_serialize_tokens(layer.ptr() + b, r.i - b);
				}
			} else {
				return false;
			}
		}
		image.push_back(s_image);
		pos.push_back(s_pos);
		size.push_back(s_size);
		repeat.push_back(s_repeat);
		origin.push_back(s_origin);
		clip.push_back(s_clip);
		composite.push_back(s_composite);
		mode.push_back(s_mode);
	}
	auto joined = [](const Vector<String> &l) {
		String s;
		for (int i = 0; i < l.size(); i++) {
			s += (i ? ", " : "") + l[i];
		}
		return tok_str(s);
	};
	for (int i = 0; i < info.longhand_count; i++) {
		const CssProp lp = (CssProp)css_shorthand_longhands[info.longhand_start + i];
		switch (lp) {
			case CSS_PROP_MASK_IMAGE:
				put(out, lp, joined(image));
				break;
			case CSS_PROP_MASK_POSITION:
				put(out, lp, joined(pos));
				break;
			case CSS_PROP_MASK_SIZE:
				put(out, lp, joined(size));
				break;
			case CSS_PROP_MASK_REPEAT:
				put(out, lp, joined(repeat));
				break;
			case CSS_PROP_MASK_ORIGIN:
				put(out, lp, joined(origin));
				break;
			case CSS_PROP_MASK_CLIP:
				put(out, lp, joined(clip));
				break;
			case CSS_PROP_MASK_COMPOSITE:
				put(out, lp, joined(composite));
				break;
			default:
				put(out, lp, joined(mode));
				break;
		}
	}
	return true;
}

// -webkit-text-stroke: <line-width> || <color>.
_NO_INLINE_ bool expand_textstroke(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	Toks w = initial_value(), col = initial_value();
	bool hw = false, hc = false;
	for (const Toks &comp : c) {
		if (!hw && sc.ok(CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH, comp)) {
			w = comp;
			hw = true;
		} else if (!hc && (is_ident(comp, "currentcolor") || sc.ok(CSS_PROP__WEBKIT_TEXT_STROKE_COLOR, comp))) {
			col = comp;
			hc = true;
		} else {
			return false;
		}
	}
	put(out, CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH, w);
	put(out, CSS_PROP__WEBKIT_TEXT_STROKE_COLOR, col);
	return true;
}

// -godot-effect: none | glow(<length> || <color>) | dissolve(<fraction> || <color>) | shine(<fraction> || <color>) | colorize(<fraction>)
// | crt(<fraction>) (task 661). A built-in shader (paint/css_effects.h) on the element's one material layer: the shorthand is the three
// longhands that make it, so the uniforms animate and transition as -godot-shader-params do, and a script or a `--shader-*` custom property
// can still drive them. <fraction> is a number or a percentage.
bool effect_fraction(TokenReader &r, const StyleContext &ctx, double &r_out) {
	if (const CssToken *k = r.peek(); k && k->type == CSS_TOKEN_PERCENTAGE) {
		r_out = k->number / 100.0;
		r.next();
		return true;
	}
	return css_parse_number(r, ctx, r_out);
}

_NO_INLINE_ bool expand_godoteffect(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	TokenReader r(v.ptr(), v.size());
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) {
		r.next();
		if (!r.at_end()) {
			return false;
		}
		put(out, CSS_PROP__GODOT_MATERIAL, tok("none"));
		put(out, CSS_PROP__GODOT_SHADER_PARAMS, tok("none"));
		put(out, CSS_PROP__GODOT_MATERIAL_MARGIN, initial_value());
		return true;
	}
	if (k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	const String name = String(k->value).to_lower();
	TokenReader in;
	if (!r.enter_block(in) || !r.at_end()) {
		return false;
	}
	double amount = 0.0;
	float radius = 4.0f;
	Color color;
	bool have_amount = false, have_color = false;
	const bool glow = name == "glow";
	const bool has_color = glow || name == "dissolve" || name == "shine";
	if (!glow && name != "dissolve" && name != "shine" && name != "colorize" && name != "crt") {
		return false;
	}
	if (name == "dissolve") {
		color = Color(1.0f, 0.45f, 0.1f, 1.0f);
	} else if (name == "shine") {
		color = Color(1.0f, 1.0f, 1.0f, 0.7f);
	} else if (glow) {
		color = Color(1.0f, 0.8f, 0.0f, 1.0f);
	}
	// A colour of the effect is a colour, not currentcolor: the scratch style this is read in is not the element's.
	double defaults = name == "colorize" || name == "crt" ? 1.0 : 0.0;
	amount = defaults;
	while (!in.at_end()) {
		float length = 0.0f;
		double number = 0.0;
		Color c;
		if (in.peek_ident("currentcolor")) {
			return false;
		}
		if (has_color && !have_color && css_parse_color(in, sc.ctx, c)) {
			color = c;
			have_color = true;
		} else if (glow && !have_amount && css_parse_length(in, sc.ctx, length, true)) {
			radius = length;
			have_amount = true;
		} else if (!glow && !have_amount && effect_fraction(in, sc.ctx, number)) {
			amount = number;
			have_amount = true;
		} else {
			return false;
		}
	}
	const String colour_text = css_serialize_color(color);
	String params;
	String margin = "0px";
	if (glow) {
		params = "radius " + String::num(radius, 4) + ", glow_color " + colour_text;
		margin = String::num(Math::ceil(radius * 1.2f) + 2.0f, 0) + "px";
	} else if (name == "dissolve") {
		params = "progress " + String::num(amount, 4) + ", edge_color " + colour_text;
	} else if (name == "shine") {
		params = "position " + String::num(amount, 4) + ", shine_color " + colour_text;
	} else if (name == "colorize") {
		params = "amount " + String::num(amount, 4);
	} else {
		params = "strength " + String::num(amount, 4);
	}
	put(out, CSS_PROP__GODOT_MATERIAL, tok_str("url(html-effect:" + name + ")"));
	put(out, CSS_PROP__GODOT_SHADER_PARAMS, tok_str(params));
	put(out, CSS_PROP__GODOT_MATERIAL_MARGIN, tok_str(margin));
	return true;
}

// offset: [ <offset-position>? [ <offset-path> [ <offset-distance> || <offset-rotate> ]? ]? ]! [ / <offset-anchor> ]?
_NO_INLINE_ bool expand_offset(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	TokenReader r(v.ptr(), v.size());
	MotionStyle m;
	bool have_any = false;
	const CssToken *k = r.peek();
	const bool path_first = k && (k->type == CSS_TOKEN_FUNCTION || k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_IDENT && (css_ascii_eq(k->value, "none") || String(k->value).ends_with("-box"))));
	if (k && !path_first) {
		if (!css_parse_offset_position(r, sc.ctx, m)) {
			return false;
		}
		have_any = true;
	}
	if (!r.at_end() && !r.peek_delim('/')) {
		if (!css_parse_offset_path(r, sc.ctx, m)) {
			return false;
		}
		have_any = true;
		bool have_distance = false, have_rotate = false;
		while (!r.at_end() && !r.peek_delim('/')) {
			if (!have_distance && css_parse_length_percentage(r, sc.ctx, m.distance, 0)) {
				have_distance = true;
			} else if (!have_rotate && css_parse_offset_rotate(r, sc.ctx, m.rotate_auto, m.rotate_angle)) {
				have_rotate = true;
			} else {
				return false;
			}
		}
	}
	if (r.accept_delim('/')) {
		if (!css_parse_offset_anchor(r, sc.ctx, m)) {
			return false;
		}
	}
	if (!have_any || !r.at_end()) {
		return false;
	}
	put(out, CSS_PROP_OFFSET_POSITION, tok_str(css_serialize_offset_position(m)));
	put(out, CSS_PROP_OFFSET_PATH, tok_str(css_serialize_offset_path(m)));
	put(out, CSS_PROP_OFFSET_DISTANCE, tok_str(css_serialize_length(m.distance)));
	put(out, CSS_PROP_OFFSET_ROTATE, tok_str(css_serialize_offset_rotate(m)));
	put(out, CSS_PROP_OFFSET_ANCHOR, tok_str(css_serialize_offset_anchor(m)));
	return true;
}

_NO_INLINE_ bool expand_bgpos(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> layers;
	split_top(v.ptr(), v.size(), true, layers);
	String xs, ys;
	for (int i = 0; i < layers.size(); i++) {
		TokenReader r(layers[i]);
		Length pos[2];
		if (!css_parse_position(r, sc.ctx, pos) || !r.at_end()) {
			return false;
		}
		xs += (i ? ", " : "") + position_text(pos[0]);
		ys += (i ? ", " : "") + position_text(pos[1]);
	}
	put(out, CSS_PROP_BACKGROUND_POSITION_X, tok_str(xs));
	put(out, CSS_PROP_BACKGROUND_POSITION_Y, tok_str(ys));
	return true;
}

_NO_INLINE_ bool expand_font(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	Toks style = initial_value(), weight = initial_value(), stretch = initial_value();
	int i = 0;
	bool hs = false, hw = false, ht = false;
	for (; i < c.size(); i++) {
		const Toks &comp = c[i];
		if (is_ident(comp, "normal")) {
			continue;
		}
		if (!hs && sc.ok(CSS_PROP_FONT_STYLE, comp) && !is_ident(comp, "normal")) {
			style = comp;
			hs = true;
			if (is_ident(comp, "oblique") && i + 1 < c.size() && c[i + 1].size() == 1 && c[i + 1][0].type == CSS_TOKEN_DIMENSION) {
				i++; // oblique <angle>
				style = comp;
			}
			continue;
		}
		if (!hw && sc.ok(CSS_PROP_FONT_WEIGHT, comp)) {
			weight = comp;
			hw = true;
			continue;
		}
		if (!ht && comp.size() == 1 && comp[0].type == CSS_TOKEN_IDENT && sc.ok(CSS_PROP_FONT_STRETCH, comp)) {
			stretch = comp;
			ht = true;
			continue;
		}
		if (is_ident(comp, "small-caps")) {
			continue;
		}
		break; // The size.
	}
	if (i >= c.size()) {
		return false;
	}
	// The size may carry "/line-height" inside one component's tail or as separate components.
	Toks rest;
	for (int j = i; j < c.size(); j++) {
		if (!rest.is_empty()) {
			rest.push_back(ws_token());
		}
		rest.append_array(c[j]);
	}
	// Split off the family list: first component is the size (maybe with /lh), the families start after it.
	Toks lh_toks = initial_value();
	Vector<Toks> rc;
	split_components(rest.ptr(), rest.size(), rc);
	int fam_start = 1;
	const Toks &first = rc[0];
	// Cases: "16px", "16px/1.5", "16px /1.5", "16px / 1.5".
	Toks size_part;
	bool slash_seen = false;
	Toks lh_part;
	for (int t = 0; t < first.size(); t++) {
		if (first[t].type == CSS_TOKEN_DELIM && first[t].value == "/") {
			slash_seen = true;
			continue;
		}
		(slash_seen ? lh_part : size_part).push_back(first[t]);
	}
	if (!slash_seen && fam_start < rc.size() && rc[fam_start].size() == 1 && rc[fam_start][0].type == CSS_TOKEN_DELIM && rc[fam_start][0].value == "/") {
		slash_seen = true;
		fam_start++;
	}
	if (slash_seen && lh_part.is_empty()) {
		if (fam_start >= rc.size()) {
			return false;
		}
		lh_part = rc[fam_start];
		fam_start++;
	}
	if (fam_start >= rc.size()) {
		return false;
	}
	if (slash_seen) {
		lh_toks = lh_part;
	}
	Toks family;
	for (int j = fam_start; j < rc.size(); j++) {
		if (!family.is_empty() && !(family[family.size() - 1].type == CSS_TOKEN_COMMA)) {
			family.push_back(ws_token());
		} else if (!family.is_empty()) {
			family.push_back(ws_token());
		}
		family.append_array(rc[j]);
	}
	if (size_part.is_empty() || !sc.ok(CSS_PROP_FONT_SIZE, size_part) || !sc.ok(CSS_PROP_FONT_FAMILY, family)) {
		return false;
	}
	if (slash_seen && !sc.ok(CSS_PROP_LINE_HEIGHT, lh_toks)) {
		return false;
	}
	put(out, CSS_PROP_FONT_STYLE, style);
	put(out, CSS_PROP_FONT_WEIGHT, weight);
	put(out, CSS_PROP_FONT_STRETCH, stretch);
	put(out, CSS_PROP_FONT_SIZE, size_part);
	put(out, CSS_PROP_LINE_HEIGHT, lh_toks);
	put(out, CSS_PROP_FONT_FAMILY, family);
	return true;
}

_NO_INLINE_ bool expand_flex(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 3) {
		return false;
	}
	if (c.size() == 1 && is_ident(c[0], "none")) {
		put(out, CSS_PROP_FLEX_GROW, tok("0"));
		put(out, CSS_PROP_FLEX_SHRINK, tok("0"));
		put(out, CSS_PROP_FLEX_BASIS, tok("auto"));
		return true;
	}
	if (c.size() == 1 && is_ident(c[0], "auto")) {
		put(out, CSS_PROP_FLEX_GROW, tok("1"));
		put(out, CSS_PROP_FLEX_SHRINK, tok("1"));
		put(out, CSS_PROP_FLEX_BASIS, tok("auto"));
		return true;
	}
	Toks grow, shrink, basis;
	int numbers = 0;
	bool have_basis = false;
	for (const Toks &comp : c) {
		bool is_num = comp.size() == 1 && comp[0].type == CSS_TOKEN_NUMBER;
		if (is_num && numbers < 2 && !(numbers == 1 && false)) {
			if (numbers == 0) {
				grow = comp;
			} else {
				shrink = comp;
			}
			numbers++;
		} else if (!have_basis) {
			basis = comp;
			have_basis = true;
		} else {
			return false;
		}
	}
	if (numbers == 0 && !have_basis) {
		return false;
	}
	// `flex: 1 0` could also be grow + basis 0 only when the second number is not a valid shrink; the spec says shrink.
	put(out, CSS_PROP_FLEX_GROW, numbers > 0 ? grow : tok("1"));
	put(out, CSS_PROP_FLEX_SHRINK, numbers > 1 ? shrink : tok("1"));
	put(out, CSS_PROP_FLEX_BASIS, have_basis ? basis : tok("0%"));
	return true;
}

_NO_INLINE_ bool expand_two_any_order(const Toks &v, Scratch &sc, CssProp a, CssProp b, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	Toks ta = initial_value(), tb = initial_value();
	bool ha = false, hb = false;
	for (const Toks &comp : c) {
		if (!ha && sc.ok(a, comp)) {
			ta = comp;
			ha = true;
		} else if (!hb && sc.ok(b, comp)) {
			tb = comp;
			hb = true;
		} else {
			return false;
		}
	}
	put(out, a, ta);
	put(out, b, tb);
	return true;
}

// text-emphasis: <text-emphasis-style> || <color>, where the style itself can be two words (`filled sesame`).
_NO_INLINE_ bool expand_textemphasis(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 3) {
		return false;
	}
	Toks color = initial_value();
	bool have_color = false;
	Vector<Toks> style_parts;
	for (const Toks &comp : c) {
		if (!have_color && sc.ok(CSS_PROP_TEXT_EMPHASIS_COLOR, comp)) {
			color = comp;
			have_color = true;
		} else {
			style_parts.push_back(comp);
		}
	}
	Toks style = style_parts.is_empty() ? initial_value() : join(style_parts);
	if (!style_parts.is_empty() && !sc.ok(CSS_PROP_TEXT_EMPHASIS_STYLE, style)) {
		return false;
	}
	put(out, CSS_PROP_TEXT_EMPHASIS_STYLE, style);
	put(out, CSS_PROP_TEXT_EMPHASIS_COLOR, color);
	return true;
}

_NO_INLINE_ bool expand_gap(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start], c[0]);
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start + 1], c.size() > 1 ? c[1] : c[0]);
	return true;
}

// contain-intrinsic-size: [ auto? [ none | <length> ] ]{1,2}: width then height, the one value for both when there is one.
_NO_INLINE_ bool expand_contain_intrinsic(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	Vector<Toks> parts; // each value, with its auto
	for (int i = 0; i < c.size(); i++) {
		Toks part = c[i];
		if (is_ident(c[i], "auto")) {
			if (i + 1 >= c.size()) {
				return false;
			}
			part.push_back(ws_token());
			for (const CssToken &t : c[i + 1]) {
				part.push_back(t);
			}
			i++;
		}
		parts.push_back(part);
	}
	if (parts.is_empty() || parts.size() > 2) {
		return false;
	}
	put(out, CSS_PROP_CONTAIN_INTRINSIC_WIDTH, parts[0]);
	put(out, CSS_PROP_CONTAIN_INTRINSIC_HEIGHT, parts.size() > 1 ? parts[1] : parts[0]);
	return true;
}

// container: <'container-name'> [ / <'container-type'> ]?
_NO_INLINE_ bool expand_container(const Toks &v, Vector<LonghandValue> &out) {
	int slash = -1;
	for (int i = 0; i < v.size(); i++) {
		if (v[i].type == CSS_TOKEN_DELIM && v[i].value == "/") {
			if (slash >= 0) {
				return false;
			}
			slash = i;
		}
	}
	Toks name, type;
	for (int i = 0; i < v.size(); i++) {
		if (slash < 0 || i < slash) {
			name.push_back(v[i]);
		} else if (i > slash) {
			type.push_back(v[i]);
		}
	}
	trim(name);
	trim(type);
	if (name.is_empty() || (slash >= 0 && type.is_empty())) {
		return false;
	}
	put(out, CSS_PROP_CONTAINER_NAME, name);
	put(out, CSS_PROP_CONTAINER_TYPE, slash >= 0 ? type : tok("normal"));
	return true;
}

// position-try: <'position-try-order'>? <'position-try-fallbacks'>
_NO_INLINE_ bool expand_positiontry(const Toks &v, Vector<LonghandValue> &out) {
	Toks order, fallbacks;
	int start = 0;
	for (int i = 0; i < v.size(); i++) {
		if (v[i].type == CSS_TOKEN_WHITESPACE) {
			continue;
		}
		if (v[i].type == CSS_TOKEN_IDENT) {
			const String w = v[i].value.to_lower();
			if (w == "normal" || w == "most-width" || w == "most-height" || w == "most-block-size" || w == "most-inline-size") {
				order.push_back(v[i]);
				start = i + 1;
			}
		}
		break;
	}
	for (int i = start; i < v.size(); i++) {
		fallbacks.push_back(v[i]);
	}
	trim(fallbacks);
	if (fallbacks.is_empty()) {
		return false;
	}
	put(out, CSS_PROP_POSITION_TRY_ORDER, order.is_empty() ? tok("normal") : order);
	put(out, CSS_PROP_POSITION_TRY_FALLBACKS, fallbacks);
	return true;
}

_NO_INLINE_ bool expand_textdecoration(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty()) {
		return false;
	}
	Toks lines, style = initial_value(), color = initial_value(), thick = initial_value();
	bool hs = false, hc = false, ht = false;
	for (const Toks &comp : c) {
		if (comp.size() == 1 && comp[0].type == CSS_TOKEN_IDENT && sc.ok(CSS_PROP_TEXT_DECORATION_LINE, comp)) {
			if (!lines.is_empty()) {
				lines.push_back(ws_token());
			}
			lines.append_array(comp);
		} else if (!hs && sc.ok(CSS_PROP_TEXT_DECORATION_STYLE, comp)) {
			style = comp;
			hs = true;
		} else if (!ht && sc.ok(CSS_PROP_TEXT_DECORATION_THICKNESS, comp)) {
			thick = comp;
			ht = true;
		} else if (!hc && sc.ok(CSS_PROP_TEXT_DECORATION_COLOR, comp)) {
			color = comp;
			hc = true;
		} else {
			return false;
		}
	}
	if (lines.is_empty()) {
		lines = initial_value();
	}
	put(out, CSS_PROP_TEXT_DECORATION_LINE, lines);
	put(out, CSS_PROP_TEXT_DECORATION_STYLE, style);
	put(out, CSS_PROP_TEXT_DECORATION_COLOR, color);
	put(out, CSS_PROP_TEXT_DECORATION_THICKNESS, thick);
	return true;
}

bool is_easing_comp(const Toks &c) {
	if (c.size() == 1 && c[0].type == CSS_TOKEN_IDENT) {
		static const char *kw[] = { "ease", "linear", "ease-in", "ease-out", "ease-in-out", "step-start", "step-end" };
		for (const char *w : kw) {
			if (css_ascii_eq(c[0].value, w)) {
				return true;
			}
		}
		return false;
	}
	return !c.is_empty() && c[0].type == CSS_TOKEN_FUNCTION && (css_ascii_eq(c[0].value, "cubic-bezier") || css_ascii_eq(c[0].value, "steps") || css_ascii_eq(c[0].value, "linear"));
}

bool is_time_comp(const Toks &c) {
	return c.size() == 1 && c[0].type == CSS_TOKEN_DIMENSION && (css_ascii_eq(c[0].value, "s") || css_ascii_eq(c[0].value, "ms"));
}

_NO_INLINE_ bool expand_transition(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> items;
	split_top(v.ptr(), v.size(), true, items);
	String props, durs, easings, delays, behaviors;
	for (int i = 0; i < items.size(); i++) {
		Vector<Toks> c;
		split_components(items[i].ptr(), items[i].size(), c);
		if (c.is_empty()) {
			return false;
		}
		String prop = "all", dur = "0s", ease = "ease", delay = "0s", beh = "normal";
		int times = 0;
		bool hp = false, he = false, hb = false;
		for (const Toks &comp : c) {
			if (is_time_comp(comp)) {
				if (times == 0) {
					dur = css_serialize_tokens(comp);
				} else if (times == 1) {
					delay = css_serialize_tokens(comp);
				} else {
					return false;
				}
				times++;
			} else if (!he && is_easing_comp(comp)) {
				ease = css_serialize_tokens(comp);
				he = true;
			} else if (!hb && (is_ident(comp, "allow-discrete") || (is_ident(comp, "normal") && hp))) {
				beh = css_serialize_tokens(comp);
				hb = true;
			} else if (!hp && comp.size() == 1 && comp[0].type == CSS_TOKEN_IDENT) {
				prop = comp[0].value;
				hp = true;
			} else {
				return false;
			}
		}
		if (items.size() > 1 && prop == "none") {
			return false;
		}
		auto add = [&](String &dst, const String &s) { dst += (i ? ", " : "") + s; };
		add(props, prop);
		add(durs, dur);
		add(easings, ease);
		add(delays, delay);
		add(behaviors, beh);
	}
	for (int i = 0; i < info.longhand_count; i++) {
		CssProp lp = (CssProp)css_shorthand_longhands[info.longhand_start + i];
		switch (lp) {
			case CSS_PROP_TRANSITION_PROPERTY:
				put(out, lp, tok_str(props));
				break;
			case CSS_PROP_TRANSITION_DURATION:
				put(out, lp, tok_str(durs));
				break;
			case CSS_PROP_TRANSITION_TIMING_FUNCTION:
				put(out, lp, tok_str(easings));
				break;
			case CSS_PROP_TRANSITION_DELAY:
				put(out, lp, tok_str(delays));
				break;
			default:
				put(out, lp, tok_str(behaviors));
				break;
		}
	}
	return true;
}

_NO_INLINE_ bool expand_animation(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> items;
	split_top(v.ptr(), v.size(), true, items);
	String names, durs, easings, delays, iters, dirs, fills, states;
	for (int i = 0; i < items.size(); i++) {
		Vector<Toks> c;
		split_components(items[i].ptr(), items[i].size(), c);
		if (c.is_empty()) {
			return false;
		}
		String name = "none", dur = "0s", ease = "ease", delay = "0s", iter = "1", dir = "normal", fill = "none", state = "running";
		int times = 0;
		bool he = false, hi = false, hd = false, hf = false, hs = false, hn = false;
		for (const Toks &comp : c) {
			if (is_time_comp(comp)) {
				if (times == 0) {
					dur = css_serialize_tokens(comp);
				} else if (times == 1) {
					delay = css_serialize_tokens(comp);
				} else {
					return false;
				}
				times++;
			} else if (!he && is_easing_comp(comp)) {
				ease = css_serialize_tokens(comp);
				he = true;
			} else if (!hi && comp.size() == 1 && (comp[0].type == CSS_TOKEN_NUMBER || (comp[0].type == CSS_TOKEN_IDENT && css_ascii_eq(comp[0].value, "infinite")))) {
				iter = css_serialize_tokens(comp);
				hi = true;
			} else if (!hd && is_kw(comp, kw_anim_direction)) {
				dir = css_serialize_tokens(comp);
				hd = true;
			} else if (!hf && is_kw(comp, kw_anim_fill) && !is_ident(comp, "none")) {
				fill = css_serialize_tokens(comp);
				hf = true;
			} else if (!hs && (is_ident(comp, "running") || is_ident(comp, "paused"))) {
				state = css_serialize_tokens(comp);
				hs = true;
			} else if (!hn && comp.size() == 1 && (comp[0].type == CSS_TOKEN_IDENT || comp[0].type == CSS_TOKEN_STRING)) {
				name = comp[0].type == CSS_TOKEN_STRING ? "\"" + comp[0].value + "\"" : comp[0].value;
				hn = true;
			} else if (is_ident(comp, "none") && !hf) {
				hf = true; // `none` is both a fill mode and a name; names win and the fill stays none.
			} else {
				return false;
			}
		}
		auto add = [&](String &dst, const String &s) { dst += (i ? ", " : "") + s; };
		add(names, name);
		add(durs, dur);
		add(easings, ease);
		add(delays, delay);
		add(iters, iter);
		add(dirs, dir);
		add(fills, fill);
		add(states, state);
	}
	for (int i = 0; i < info.longhand_count; i++) {
		CssProp lp = (CssProp)css_shorthand_longhands[info.longhand_start + i];
		String s;
		switch (lp) {
			case CSS_PROP_ANIMATION_NAME:
				s = names;
				break;
			case CSS_PROP_ANIMATION_DURATION:
				s = durs;
				break;
			case CSS_PROP_ANIMATION_TIMING_FUNCTION:
				s = easings;
				break;
			case CSS_PROP_ANIMATION_DELAY:
				s = delays;
				break;
			case CSS_PROP_ANIMATION_ITERATION_COUNT:
				s = iters;
				break;
			case CSS_PROP_ANIMATION_DIRECTION:
				s = dirs;
				break;
			case CSS_PROP_ANIMATION_FILL_MODE:
				s = fills;
				break;
			case CSS_PROP_ANIMATION_TIMELINE:
				s = "auto"; // the shorthand takes no timeline: it resets it, as Chrome's does (a later animation-timeline sets it)
				break;
			case CSS_PROP_ANIMATION_RANGE_START:
			case CSS_PROP_ANIMATION_RANGE_END:
				s = "normal"; // ... and the range, which is reset-only too
				break;
			default:
				s = states;
				break;
		}
		put(out, lp, tok_str(s));
	}
	return true;
}

_NO_INLINE_ bool expand_liststyle(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 3) {
		return false;
	}
	Toks type = initial_value(), pos = initial_value(), image = initial_value();
	bool ht = false, hp = false, hi = false;
	for (const Toks &comp : c) {
		if (!hp && sc.ok(CSS_PROP_LIST_STYLE_POSITION, comp)) {
			pos = comp;
			hp = true;
		} else if (is_ident(comp, "none") && (ht || hi)) {
			// `none` is the image or the type, whichever the value has not named yet.
			if (ht) {
				image = comp;
				hi = true;
			} else {
				type = comp;
				ht = true;
			}
		} else if (!hi && !comp.is_empty() && !is_ident(comp, "none") && sc.ok(CSS_PROP_LIST_STYLE_IMAGE, comp)) {
			image = comp;
			hi = true;
		} else if (!ht && sc.ok(CSS_PROP_LIST_STYLE_TYPE, comp)) {
			type = comp;
			ht = true;
		} else if (is_ident(comp, "none") && !hi) {
			image = comp;
			hi = true;
		} else {
			return false;
		}
	}
	put(out, CSS_PROP_LIST_STYLE_TYPE, type);
	put(out, CSS_PROP_LIST_STYLE_POSITION, pos);
	put(out, CSS_PROP_LIST_STYLE_IMAGE, image);
	return true;
}

// Whitespace-separated components with `/` as a component of its own (`16/8` and `16 / 8` read alike).
void split_components_slash(const Toks &v, Vector<Toks> &r_out) {
	Vector<Toks> raw;
	split_components(v.ptr(), v.size(), raw);
	for (const Toks &c : raw) {
		Toks cur;
		int depth = 0;
		for (int i = 0; i < c.size(); i++) {
			const CssTokenType k = c[i].type;
			if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
				depth++;
			} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
				depth--;
			}
			if (depth == 0 && k == CSS_TOKEN_DELIM && c[i].value == "/") {
				if (!cur.is_empty()) {
					r_out.push_back(cur);
					cur = Toks();
				}
				Toks slash;
				slash.push_back(c[i]);
				r_out.push_back(slash);
			} else {
				cur.push_back(c[i]);
			}
		}
		if (!cur.is_empty()) {
			r_out.push_back(cur);
		}
	}
}

// A longhand value the shorthand filled in with `initial` is not parsed again: the keyword is not a value of the property.
bool ok_or_initial(Scratch &sc, CssProp p_prop, const Toks &p_value) {
	return (p_value.size() == 1 && p_value[0].type == CSS_TOKEN_IDENT && css_ascii_eq(p_value[0].value, "initial")) || sc.ok(p_prop, p_value);
}

// border-image: <source> || <slice> [/ <width>? [/ <outset>]?]? || <repeat>, each part optional and in any order. The same grammar
// is mask-border's (with a mode keyword) and Chrome's -webkit-mask-box-image (whose slice always has `fill`): p_mask_mode names the mode
// longhand there, and the five properties are the ones the shorthand sets.
_NO_INLINE_ bool expand_borderimage(const Toks &v, Scratch &sc, Vector<LonghandValue> &out, bool p_mask = false) {
	const CssProp p_source = p_mask ? CSS_PROP_MASK_BORDER_SOURCE : CSS_PROP_BORDER_IMAGE_SOURCE;
	const CssProp p_slice = p_mask ? CSS_PROP_MASK_BORDER_SLICE : CSS_PROP_BORDER_IMAGE_SLICE;
	const CssProp p_width = p_mask ? CSS_PROP_MASK_BORDER_WIDTH : CSS_PROP_BORDER_IMAGE_WIDTH;
	const CssProp p_outset = p_mask ? CSS_PROP_MASK_BORDER_OUTSET : CSS_PROP_BORDER_IMAGE_OUTSET;
	const CssProp p_repeat = p_mask ? CSS_PROP_MASK_BORDER_REPEAT : CSS_PROP_BORDER_IMAGE_REPEAT;
	Toks mode;
	Vector<Toks> c;
	split_components_slash(v, c);
	if (c.is_empty()) {
		return false;
	}
	Toks source = initial_value(), repeat, groups[3];
	bool have_source = false;
	int phase = 0;
	int repeat_count = 0;
	for (const Toks &comp : c) {
		if (comp.size() == 1 && comp[0].type == CSS_TOKEN_DELIM && comp[0].value == "/") {
			if (++phase > 2) {
				return false;
			}
			continue;
		}
		const bool is_function = comp[0].type == CSS_TOKEN_FUNCTION || comp[0].type == CSS_TOKEN_URL;
		if (p_mask && (is_ident(comp, "alpha") || is_ident(comp, "luminance"))) {
			if (!mode.is_empty()) {
				return false;
			}
			mode = comp;
		} else if (is_kw(comp, kw_border_image_repeat)) {
			if (++repeat_count > 2) {
				return false;
			}
			if (!repeat.is_empty()) {
				repeat.push_back(ws_token());
			}
			repeat.append_array(comp);
		} else if (is_function || is_ident(comp, "none")) {
			if (have_source || phase != 0) {
				return false;
			}
			source = comp;
			have_source = true;
		} else {
			if (!groups[phase].is_empty()) {
				groups[phase].push_back(ws_token());
			}
			groups[phase].append_array(comp);
		}
	}
	if (!ok_or_initial(sc, p_source, source)) {
		return false;
	}
	if (repeat.is_empty()) {
		repeat = initial_value();
	} else if (!sc.ok(p_repeat, repeat)) {
		return false;
	}
	const CssProp props[3] = { p_slice, p_width, p_outset };
	for (int i = 0; i < 3; i++) {
		if (groups[i].is_empty()) {
			if (i == 0 && phase > 0) {
				return false; // `/ 4` with no slice before it.
			}
			groups[i] = initial_value();
		} else if (!sc.ok(props[i], groups[i])) {
			return false;
		}
	}
	if (p_mask && !mode.is_empty()) {
		put(out, CSS_PROP_MASK_BORDER_MODE, mode);
	} else if (p_mask) {
		put(out, CSS_PROP_MASK_BORDER_MODE, initial_value());
	}
	if (p_mask && !groups[0].is_empty() && groups[0][0].type != CSS_TOKEN_IDENT) {
		// A slice that was written carries `fill`, as Chrome computes -webkit-mask-box-image.
		bool has_fill = false;
		for (const CssToken &t : groups[0]) {
			has_fill = has_fill || (t.type == CSS_TOKEN_IDENT && css_ascii_eq(t.value, "fill"));
		}
		if (!has_fill) {
			groups[0].push_back(ws_token());
			groups[0].append_array(tok("fill"));
		}
	}
	put(out, p_source, source);
	put(out, p_slice, groups[0]);
	put(out, p_width, groups[1]);
	put(out, p_outset, groups[2]);
	put(out, p_repeat, repeat);
	return true;
}

// text-wrap: <'text-wrap-mode'> || <'text-wrap-style'>
_NO_INLINE_ bool expand_textwrap(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	Toks mode = initial_value(), style = initial_value();
	bool have_mode = false, have_style = false;
	for (const Toks &comp : c) {
		if (!have_mode && is_kw(comp, kw_text_wrap_mode)) {
			mode = comp;
			have_mode = true;
		} else if (!have_style && is_kw(comp, kw_text_wrap_style)) {
			style = comp;
			have_style = true;
		} else {
			return false;
		}
	}
	put(out, CSS_PROP_TEXT_WRAP_MODE, mode);
	put(out, CSS_PROP_TEXT_WRAP_STYLE, style);
	return true;
}

// font-variant: normal | none | [ <caps> || <ligatures> || <numeric> || <east-asian> || <position> ]
_NO_INLINE_ bool expand_fontvariant(const Toks &v, Scratch &sc, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty()) {
		return false;
	}
	Toks caps = initial_value(), lig = initial_value(), num = initial_value(), ea = initial_value(), pos = initial_value();
	if (c.size() == 1 && is_ident(c[0], "normal")) {
		// All initial.
	} else if (c.size() == 1 && is_ident(c[0], "none")) {
		lig = c[0];
	} else {
		Toks lig_toks, num_toks, ea_toks;
		bool have_caps = false, have_pos = false;
		for (const Toks &comp : c) {
			if (comp.size() != 1 || comp[0].type != CSS_TOKEN_IDENT) {
				return false;
			}
			if (is_kw(comp, kw_font_variant_caps) && !is_ident(comp, "normal")) {
				if (have_caps) {
					return false;
				}
				caps = comp;
				have_caps = true;
			} else if (is_kw(comp, kw_font_variant_position) && !is_ident(comp, "normal")) {
				if (have_pos) {
					return false;
				}
				pos = comp;
				have_pos = true;
			} else {
				Toks *target = nullptr;
				for (const CssFlagKeyword &f : kw_font_variant_ligatures) {
					if (css_ascii_eq(comp[0].value, f.name)) {
						target = &lig_toks;
					}
				}
				for (const CssFlagKeyword &f : kw_font_variant_numeric) {
					if (css_ascii_eq(comp[0].value, f.name)) {
						target = &num_toks;
					}
				}
				for (const CssFlagKeyword &f : kw_font_variant_east_asian) {
					if (css_ascii_eq(comp[0].value, f.name)) {
						target = &ea_toks;
					}
				}
				if (!target) {
					return false;
				}
				if (!target->is_empty()) {
					target->push_back(ws_token());
				}
				target->append_array(comp);
			}
		}
		if (!lig_toks.is_empty()) {
			lig = lig_toks;
		}
		if (!num_toks.is_empty()) {
			num = num_toks;
		}
		if (!ea_toks.is_empty()) {
			ea = ea_toks;
		}
	}
	if (!ok_or_initial(sc, CSS_PROP_FONT_VARIANT_CAPS, caps) || !ok_or_initial(sc, CSS_PROP_FONT_VARIANT_LIGATURES, lig) || !ok_or_initial(sc, CSS_PROP_FONT_VARIANT_NUMERIC, num) || !ok_or_initial(sc, CSS_PROP_FONT_VARIANT_EAST_ASIAN, ea) || !ok_or_initial(sc, CSS_PROP_FONT_VARIANT_POSITION, pos)) {
		return false;
	}
	put(out, CSS_PROP_FONT_VARIANT_CAPS, caps);
	put(out, CSS_PROP_FONT_VARIANT_LIGATURES, lig);
	put(out, CSS_PROP_FONT_VARIANT_NUMERIC, num);
	put(out, CSS_PROP_FONT_VARIANT_EAST_ASIAN, ea);
	put(out, CSS_PROP_FONT_VARIANT_POSITION, pos);
	return true;
}

_NO_INLINE_ bool expand_whitespace(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.size() == 1 && c[0].size() == 1 && c[0][0].type == CSS_TOKEN_IDENT) {
		String w = c[0][0].value.to_lower();
		const char *collapse = nullptr, *wrap = nullptr;
		if (w == "normal") {
			collapse = "collapse";
			wrap = "wrap";
		} else if (w == "nowrap") {
			collapse = "collapse";
			wrap = "nowrap";
		} else if (w == "pre") {
			collapse = "preserve";
			wrap = "nowrap";
		} else if (w == "pre-wrap") {
			collapse = "preserve";
			wrap = "wrap";
		} else if (w == "pre-line") {
			collapse = "preserve-breaks";
			wrap = "wrap";
		} else if (w == "break-spaces") {
			collapse = "break-spaces";
			wrap = "wrap";
		}
		if (collapse) {
			put(out, CSS_PROP_WHITE_SPACE_COLLAPSE, tok(collapse));
			put(out, CSS_PROP_TEXT_WRAP_MODE, tok(wrap));
			return true;
		}
	}
	Toks col = initial_value(), wrp = initial_value();
	for (const Toks &comp : c) {
		if (is_kw(comp, kw_ws_collapse)) {
			col = comp;
		} else if (is_kw(comp, kw_text_wrap_mode)) {
			wrp = comp;
		} else {
			return false;
		}
	}
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	put(out, CSS_PROP_WHITE_SPACE_COLLAPSE, col);
	put(out, CSS_PROP_TEXT_WRAP_MODE, wrp);
	return true;
}

_NO_INLINE_ bool expand_overflow(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty() || c.size() > 2) {
		return false;
	}
	put(out, CSS_PROP_OVERFLOW_X, c[0]);
	put(out, CSS_PROP_OVERFLOW_Y, c.size() > 1 ? c[1] : c[0]);
	return true;
}

// animation-range: <start> [<end>]. A point is a range name and/or an offset; an omitted end repeats a named start at 100%.
_NO_INLINE_ bool expand_animation_range(const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	if (c.is_empty()) {
		return false;
	}
	Vector<Toks> points[2];
	int cur = -1;
	for (const Toks &part : c) {
		const bool is_name = part.size() == 1 && part[0].type == CSS_TOKEN_IDENT;
		if (is_name || cur < 0) {
			if (cur >= 1) {
				return false;
			}
			cur++;
		} else if (points[cur].size() >= 2 || (points[cur].size() == 1 && !(points[cur][0].size() == 1 && points[cur][0][0].type == CSS_TOKEN_IDENT))) {
			// A second offset starts the end point, only when the first point was a bare offset.
			if (cur >= 1) {
				return false;
			}
			cur++;
		}
		points[cur].push_back(part);
	}
	if (cur < 0) {
		return false;
	}
	put(out, CSS_PROP_ANIMATION_RANGE_START, join(points[0]));
	if (cur >= 1) {
		put(out, CSS_PROP_ANIMATION_RANGE_END, join(points[1]));
	} else if (points[0].size() >= 1 && points[0][0].size() == 1 && points[0][0][0].type == CSS_TOKEN_IDENT) {
		Toks end = points[0][0];
		end.push_back(ws_token());
		end.append_array(tok("100%"));
		put(out, CSS_PROP_ANIMATION_RANGE_END, end);
	} else {
		put(out, CSS_PROP_ANIMATION_RANGE_END, tok("normal"));
	}
	return true;
}

// scroll-timeline: <name> <axis>?   view-timeline: <name> <axis>? <inset>?
_NO_INLINE_ bool expand_timeline_shorthand(const CssPropertyInfo &info, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> c;
	split_components(v.ptr(), v.size(), c);
	const bool is_view = info.longhand_count >= 3;
	if (c.is_empty() || c.size() > (is_view ? 4 : 2)) {
		return false;
	}
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start], c[0]);
	int next = 1;
	Toks axis = tok("block");
	if (c.size() > 1 && c[1].size() == 1 && c[1][0].type == CSS_TOKEN_IDENT && !css_ascii_eq(c[1][0].value, "auto")) {
		axis = c[1];
		next = 2;
	}
	put(out, (CssProp)css_shorthand_longhands[info.longhand_start + 1], axis);
	if (is_view) {
		put(out, (CssProp)css_shorthand_longhands[info.longhand_start + 2], next < c.size() ? join(c, next) : tok("auto"));
	} else if (next < c.size()) {
		return false;
	}
	return true;
}

bool has_string(const Toks &v) {
	for (const CssToken &t : v) {
		if (t.type == CSS_TOKEN_STRING) {
			return true;
		}
	}
	return false;
}

// grid-template: none | <rows> / <columns> | the areas form.
_NO_INLINE_ bool expand_grid_template(const Toks &v, Vector<LonghandValue> &out, bool p_reset_auto, Scratch &sc) {
	if (v.size() == 1 && v[0].type == CSS_TOKEN_IDENT && css_ascii_eq(v[0].value, "none")) {
		put(out, CSS_PROP_GRID_TEMPLATE_ROWS, initial_value());
		put(out, CSS_PROP_GRID_TEMPLATE_COLUMNS, initial_value());
		put(out, CSS_PROP_GRID_TEMPLATE_AREAS, initial_value());
		return true;
	}
	Vector<Toks> halves;
	split_top(v.ptr(), v.size(), false, halves);
	if (halves.size() > 2) {
		return false;
	}
	Toks rows, cols = initial_value(), areas = initial_value();
	if (halves.size() == 2) {
		cols = halves[1];
		trim(cols);
	}
	if (!has_string(halves[0])) {
		if (halves.size() != 2) {
			return false;
		}
		rows = halves[0];
		trim(rows);
	} else {
		Vector<Toks> c;
		split_components(halves[0].ptr(), halves[0].size(), c);
		Toks row_list, area_strings;
		Toks names;
		bool pending_size = false;
		for (const Toks &comp : c) {
			if (comp[0].type == CSS_TOKEN_OPEN_SQUARE) {
				if (!names.is_empty()) {
					names.push_back(ws_token());
				}
				names.append_array(comp);
			} else if (comp.size() == 1 && comp[0].type == CSS_TOKEN_STRING) {
				if (pending_size) {
					row_list.push_back(ws_token());
					row_list.append_array(tok("auto"));
				}
				if (!names.is_empty()) {
					if (!row_list.is_empty()) {
						row_list.push_back(ws_token());
					}
					row_list.append_array(names);
					names.clear();
				}
				if (!area_strings.is_empty()) {
					area_strings.push_back(ws_token());
				}
				area_strings.append_array(comp);
				pending_size = true;
			} else {
				// A track size for the row of the preceding string.
				if (!pending_size) {
					return false;
				}
				if (comp.size() == 1 && comp[0].type == CSS_TOKEN_IDENT && css_ascii_eq(comp[0].value, "subgrid")) {
					return false; // rows named by area strings are not a subgrid's
				}
				if (!row_list.is_empty()) {
					row_list.push_back(ws_token());
				}
				row_list.append_array(comp);
				pending_size = false;
			}
		}
		if (pending_size) {
			if (!row_list.is_empty()) {
				row_list.push_back(ws_token());
			}
			row_list.append_array(tok("auto"));
		}
		if (!names.is_empty()) {
			row_list.push_back(ws_token());
			row_list.append_array(names);
		}
		rows = row_list;
		areas = area_strings;
	}
	if (!sc.ok(CSS_PROP_GRID_TEMPLATE_ROWS, rows) || (!is_ident(cols, "initial") && !sc.ok(CSS_PROP_GRID_TEMPLATE_COLUMNS, cols)) || (!is_ident(areas, "initial") && !sc.ok(CSS_PROP_GRID_TEMPLATE_AREAS, areas))) {
		return false;
	}
	put(out, CSS_PROP_GRID_TEMPLATE_ROWS, rows);
	put(out, CSS_PROP_GRID_TEMPLATE_COLUMNS, cols);
	put(out, CSS_PROP_GRID_TEMPLATE_AREAS, areas);
	(void)p_reset_auto;
	return true;
}

_NO_INLINE_ bool expand_grid(const Toks &v, Vector<LonghandValue> &out, Scratch &sc) {
	bool has_auto_flow = false;
	for (const CssToken &t : v) {
		if (t.type == CSS_TOKEN_IDENT && css_ascii_eq(t.value, "auto-flow")) {
			has_auto_flow = true;
		}
	}
	if (!has_auto_flow) {
		Vector<LonghandValue> tmp;
		if (!expand_grid_template(v, tmp, true, sc)) {
			return false;
		}
		out.append_array(tmp);
		put(out, CSS_PROP_GRID_AUTO_ROWS, initial_value());
		put(out, CSS_PROP_GRID_AUTO_COLUMNS, initial_value());
		put(out, CSS_PROP_GRID_AUTO_FLOW, initial_value());
		return true;
	}
	Vector<Toks> halves;
	split_top(v.ptr(), v.size(), false, halves);
	if (halves.size() != 2) {
		return false;
	}
	auto parse_side = [&](const Toks &side, bool &r_dense, Toks &r_tracks) -> bool {
		Vector<Toks> c;
		split_components(side.ptr(), side.size(), c);
		if (c.is_empty() || !is_ident(c[0], "auto-flow")) {
			return false;
		}
		int i = 1;
		r_dense = false;
		if (i < c.size() && is_ident(c[i], "dense")) {
			r_dense = true;
			i++;
		}
		r_tracks = i < c.size() ? join(c, i) : initial_value();
		return true;
	};
	Toks a = halves[0], b = halves[1];
	trim(a);
	trim(b);
	bool dense = false;
	Toks tracks;
	bool left_is_auto = !a.is_empty() && a[0].type == CSS_TOKEN_IDENT && css_ascii_eq(a[0].value, "auto-flow");
	if (left_is_auto) {
		if (!parse_side(a, dense, tracks)) {
			return false;
		}
		put(out, CSS_PROP_GRID_TEMPLATE_ROWS, initial_value());
		put(out, CSS_PROP_GRID_TEMPLATE_COLUMNS, b);
		put(out, CSS_PROP_GRID_AUTO_ROWS, tracks);
		put(out, CSS_PROP_GRID_AUTO_COLUMNS, initial_value());
		put(out, CSS_PROP_GRID_AUTO_FLOW, tok_str(dense ? "row dense" : "row"));
	} else {
		if (!parse_side(b, dense, tracks)) {
			return false;
		}
		put(out, CSS_PROP_GRID_TEMPLATE_ROWS, a);
		put(out, CSS_PROP_GRID_TEMPLATE_COLUMNS, initial_value());
		put(out, CSS_PROP_GRID_AUTO_ROWS, initial_value());
		put(out, CSS_PROP_GRID_AUTO_COLUMNS, tracks);
		put(out, CSS_PROP_GRID_AUTO_FLOW, tok_str(dense ? "column dense" : "column"));
	}
	put(out, CSS_PROP_GRID_TEMPLATE_AREAS, initial_value());
	return true;
}

bool is_custom_ident_line(const Toks &t) {
	return t.size() == 1 && t[0].type == CSS_TOKEN_IDENT && !css_ascii_eq(t[0].value, "auto") && !css_ascii_eq(t[0].value, "span");
}

_NO_INLINE_ bool expand_gridarea(CssProp sh, const Toks &v, Vector<LonghandValue> &out) {
	Vector<Toks> p;
	split_top(v.ptr(), v.size(), false, p);
	for (Toks &t : p) {
		trim(t);
		if (t.is_empty()) {
			return false;
		}
	}
	if (sh == CSS_PROP_GRID_AREA) {
		if (p.size() > 4) {
			return false;
		}
		Toks rs = p[0];
		Toks cs = p.size() > 1 ? p[1] : (is_custom_ident_line(rs) ? rs : tok("auto"));
		Toks re = p.size() > 2 ? p[2] : (is_custom_ident_line(rs) ? rs : tok("auto"));
		Toks ce = p.size() > 3 ? p[3] : (is_custom_ident_line(cs) ? cs : tok("auto"));
		put(out, CSS_PROP_GRID_ROW_START, rs);
		put(out, CSS_PROP_GRID_COLUMN_START, cs);
		put(out, CSS_PROP_GRID_ROW_END, re);
		put(out, CSS_PROP_GRID_COLUMN_END, ce);
		return true;
	}
	if (p.size() > 2) {
		return false;
	}
	Toks start = p[0];
	Toks end = p.size() > 1 ? p[1] : (is_custom_ident_line(start) ? start : tok("auto"));
	put(out, sh == CSS_PROP_GRID_ROW ? CSS_PROP_GRID_ROW_START : CSS_PROP_GRID_COLUMN_START, start);
	put(out, sh == CSS_PROP_GRID_ROW ? CSS_PROP_GRID_ROW_END : CSS_PROP_GRID_COLUMN_END, end);
	return true;
}

} // namespace

namespace {
bool expand_shorthand_impl(CssProp sh, const CssTokenList &p_value, const StyleContext &p_ctx, Vector<LonghandValue> &r_out);
}

bool css_expand_shorthand(CssProp sh, const CssTokenList &p_value, const StyleContext &p_ctx, Vector<LonghandValue> &r_out) {
	if (p_ctx.quirks && sh == CSS_PROP_BACKGROUND_POSITION) {
		// The shorthand (not background-position-x or -y) takes unitless lengths in quirks mode.
		CssTokenList px_value = p_value;
		int depth = 0;
		for (int i = 0; i < px_value.size(); i++) {
			CssToken &t = px_value.write[i];
			if (t.type == CSS_TOKEN_FUNCTION || t.type == CSS_TOKEN_OPEN_PAREN) {
				depth++;
			} else if (t.type == CSS_TOKEN_CLOSE_PAREN) {
				depth--;
			} else if (t.type == CSS_TOKEN_NUMBER && depth == 0 && t.number != 0.0) {
				t.type = CSS_TOKEN_DIMENSION;
				t.value = "px";
			}
		}
		return expand_shorthand_impl(sh, px_value, p_ctx, r_out);
	}
	if (!expand_shorthand_impl(sh, p_value, p_ctx, r_out)) {
		return false;
	}
	// In quirks mode only margin, padding, border-width and border-color take their longhands' unitless lengths and hashless colours; the other shorthands (border,
	// inset, font, outline ...) are invalid with one, so their parts must hold up without the quirk.
	if (p_ctx.quirks && sh != CSS_PROP_MARGIN && sh != CSS_PROP_PADDING && sh != CSS_PROP_BORDER_WIDTH && sh != CSS_PROP_BORDER_COLOR) {
		StyleContext plain = p_ctx;
		plain.quirks = false;
		ComputedStyle s2; // (one for all the parts: what a part is checked against does not depend on what another left in it)
		plain.style = &s2;
		for (const LonghandValue &lv : r_out) {
			// A part left at `initial` (what the shorthand resets) needs no check.
			const bool wide = lv.value.size() == 1 && lv.value[0].type == CSS_TOKEN_IDENT && css_ascii_eq(lv.value[0].value, "initial");
			if (!wide && !css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), plain)) {
				r_out.clear();
				return false;
			}
		}
	}
	return true;
}

namespace {
bool expand_shorthand_impl(CssProp sh, const CssTokenList &p_value, const StyleContext &p_ctx, Vector<LonghandValue> &r_out) {
	r_out.clear();
	const CssPropertyInfo &info = css_property_table[sh];
	Toks v = p_value;
	trim(v);
	if (v.is_empty()) {
		return false;
	}
	// The shorthands that never ask what a value is (a scratch ComputedStyle is some 6 KB to set up and tear down: it was the same cost as
	// expanding `margin: 8px` itself, and a quarter of the user-agent sheet's shorthands are these).
	switch ((CssShorthandKind)info.shorthand_kind) {
		case CSS_SHORTHAND_BOX4:
			return expand_box4(info, sh, v, r_out);
		case CSS_SHORTHAND_BOX2:
			return expand_box2(info, v, r_out);
		case CSS_SHORTHAND_RADIUS:
			return expand_radius(info, v, r_out);
		case CSS_SHORTHAND_FLEX:
			return expand_flex(v, r_out);
		case CSS_SHORTHAND_GAP:
		case CSS_SHORTHAND_PLACE:
			return expand_gap(info, v, r_out);
		case CSS_SHORTHAND_OVERFLOW:
			return expand_overflow(v, r_out);
		case CSS_SHORTHAND_WHITESPACE:
			return expand_whitespace(v, r_out);
		default:
			break;
	}
	Scratch sc(p_ctx);
	switch ((CssShorthandKind)info.shorthand_kind) {
		case CSS_SHORTHAND_BORDER: {
			// Longhands come in (width, style, color) triples per side, or grouped by kind for the logical forms.
			String name = info.name;
			if (name == "border") {
				// One value for all four sides.
				Vector<LonghandValue> tmp;
				const CssPropertyInfo &top = css_property_table[CSS_PROP_BORDER_TOP];
				if (!expand_border_like(top, v, sc, tmp, CSS_PROP_BORDER_TOP_WIDTH, CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_TOP_COLOR)) {
					return false;
				}
				for (int side = 0; side < 4; side++) {
					put(r_out, side_prop(CSS_PROP_BORDER_TOP_WIDTH, side), tmp[0].value);
					put(r_out, side_prop(CSS_PROP_BORDER_TOP_STYLE, side), tmp[1].value);
					put(r_out, side_prop(CSS_PROP_BORDER_TOP_COLOR, side), tmp[2].value);
				}
				// `border` resets border-image too (CSS Backgrounds 3: the border shorthand includes the border-image longhands).
				put(r_out, CSS_PROP_BORDER_IMAGE_SOURCE, initial_value());
				put(r_out, CSS_PROP_BORDER_IMAGE_SLICE, initial_value());
				put(r_out, CSS_PROP_BORDER_IMAGE_WIDTH, initial_value());
				put(r_out, CSS_PROP_BORDER_IMAGE_OUTSET, initial_value());
				put(r_out, CSS_PROP_BORDER_IMAGE_REPEAT, initial_value());
				return true;
			}
			return expand_border_like(info, v, sc, r_out, CSS_PROP_BORDER_TOP_WIDTH, CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_TOP_COLOR);
		}
		case CSS_SHORTHAND_OUTLINE:
			return expand_border_like(info, v, sc, r_out, CSS_PROP_OUTLINE_WIDTH, CSS_PROP_OUTLINE_STYLE, CSS_PROP_OUTLINE_COLOR);
		case CSS_SHORTHAND_COLUMNS:
			return expand_two_any_order(v, sc, CSS_PROP_COLUMN_WIDTH, CSS_PROP_COLUMN_COUNT, r_out);
		case CSS_SHORTHAND_COLUMNRULE:
			return expand_border_like(info, v, sc, r_out, CSS_PROP_COLUMN_RULE_WIDTH, CSS_PROP_COLUMN_RULE_STYLE, CSS_PROP_COLUMN_RULE_COLOR);
		case CSS_SHORTHAND_BACKGROUND:
			return expand_background(info, v, sc, r_out);
		case CSS_SHORTHAND_MASK:
			return expand_mask(info, v, sc, r_out);
		case CSS_SHORTHAND_TEXTSTROKE:
			return expand_textstroke(v, sc, r_out);
		case CSS_SHORTHAND_GODOTEFFECT:
			return expand_godoteffect(v, sc, r_out);
		case CSS_SHORTHAND_OFFSET:
			return expand_offset(v, sc, r_out);
		case CSS_SHORTHAND_BGPOS:
			return expand_bgpos(v, sc, r_out);
		case CSS_SHORTHAND_FONT:
			return expand_font(v, sc, r_out);
		case CSS_SHORTHAND_FLEXFLOW:
			return expand_two_any_order(v, sc, CSS_PROP_FLEX_DIRECTION, CSS_PROP_FLEX_WRAP, r_out);
		case CSS_SHORTHAND_TEXTEMPHASIS:
			return expand_textemphasis(v, sc, r_out);
		case CSS_SHORTHAND_CONTAINER:
			return expand_container(v, r_out);
		case CSS_SHORTHAND_CONTAININTRINSIC:
			return expand_contain_intrinsic(v, r_out);
		case CSS_SHORTHAND_POSITIONTRY:
			return expand_positiontry(v, r_out);
		case CSS_SHORTHAND_TEXTDECORATION:
			return expand_textdecoration(v, sc, r_out);
		case CSS_SHORTHAND_TRANSITION:
			return expand_transition(info, v, r_out);
		case CSS_SHORTHAND_ANIMATION:
			return expand_animation(info, v, r_out);
		case CSS_SHORTHAND_LISTSTYLE:
			return expand_liststyle(v, sc, r_out);
		case CSS_SHORTHAND_BORDERIMAGE:
			return expand_borderimage(v, sc, r_out);
		case CSS_SHORTHAND_MASKBORDER:
			return expand_borderimage(v, sc, r_out, true);
		case CSS_SHORTHAND_TEXTWRAP:
			return expand_textwrap(v, r_out);
		case CSS_SHORTHAND_FONTVARIANT:
			return expand_fontvariant(v, sc, r_out);
		case CSS_SHORTHAND_ANIMRANGE:
			return expand_animation_range(v, r_out);
		case CSS_SHORTHAND_TIMELINE:
			return expand_timeline_shorthand(info, v, r_out);
		case CSS_SHORTHAND_GRIDTEMPLATE: {
			if (!expand_grid_template(v, r_out, false, sc)) {
				return false;
			}
			return true;
		}
		case CSS_SHORTHAND_GRID:
			return expand_grid(v, r_out, sc);
		case CSS_SHORTHAND_GRIDLINE:
		case CSS_SHORTHAND_GRIDAREA:
			return expand_gridarea(sh, v, r_out);
		default:
			return false;
	}
}

} // namespace

} // namespace HtmlUI
