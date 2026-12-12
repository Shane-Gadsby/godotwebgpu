/**************************************************************************/
/*  css_anchor_values.cpp                                                 */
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

// Anchor positioning values (CSS Anchor Positioning 1): position-area, position-try-fallbacks and their text forms.

namespace HtmlUI {

namespace {

struct AreaKeyword {
	const char *name;
	int axis; // 0 x, 1 y, 2 either
	uint8_t lo, hi;
	bool logical; // start and end follow the direction on the x axis
};

const AreaKeyword area_keywords[] = {
	{ "left", 0, 0, 0, false },
	{ "right", 0, 2, 2, false },
	{ "span-left", 0, 0, 1, false },
	{ "span-right", 0, 1, 2, false },
	{ "x-start", 0, 0, 0, true },
	{ "x-end", 0, 2, 2, true },
	{ "span-x-start", 0, 0, 1, true },
	{ "span-x-end", 0, 1, 2, true },
	{ "inline-start", 0, 0, 0, true },
	{ "inline-end", 0, 2, 2, true },
	{ "span-inline-start", 0, 0, 1, true },
	{ "span-inline-end", 0, 1, 2, true },
	{ "top", 1, 0, 0, false },
	{ "bottom", 1, 2, 2, false },
	{ "span-top", 1, 0, 1, false },
	{ "span-bottom", 1, 1, 2, false },
	{ "y-start", 1, 0, 0, false },
	{ "y-end", 1, 2, 2, false },
	{ "span-y-start", 1, 0, 1, false },
	{ "span-y-end", 1, 1, 2, false },
	{ "block-start", 1, 0, 0, false },
	{ "block-end", 1, 2, 2, false },
	{ "span-block-start", 1, 0, 1, false },
	{ "span-block-end", 1, 1, 2, false },
	{ "center", 2, 1, 1, false },
	{ "span-all", 2, 0, 2, false },
	{ "start", 2, 0, 0, true },
	{ "end", 2, 2, 2, true },
	{ "span-start", 2, 0, 1, true },
	{ "span-end", 2, 1, 2, true },
	{ "self-start", 2, 0, 0, true },
	{ "self-end", 2, 2, 2, true },
	{ "span-self-start", 2, 0, 1, true },
	{ "span-self-end", 2, 1, 2, true },
	{ "x-self-start", 0, 0, 0, true },
	{ "x-self-end", 0, 2, 2, true },
	{ "y-self-start", 1, 0, 0, false },
	{ "y-self-end", 1, 2, 2, false },
};

const AreaKeyword *find_area_keyword(const String &p_name) {
	for (const AreaKeyword &k : area_keywords) {
		if (css_ascii_eq(p_name, k.name)) {
			return &k;
		}
	}
	return nullptr;
}

bool is_tactic(const String &p_name, uint8_t &r_tactic) {
	if (css_ascii_eq(p_name, "flip-block")) {
		r_tactic = PositionTryOption::FLIP_BLOCK;
	} else if (css_ascii_eq(p_name, "flip-inline")) {
		r_tactic = PositionTryOption::FLIP_INLINE;
	} else if (css_ascii_eq(p_name, "flip-start")) {
		r_tactic = PositionTryOption::FLIP_START;
	} else {
		return false;
	}
	return true;
}

} // namespace

// <position-area> = [ <area keyword> | <area keyword> <area keyword> ]; the rest of the reader's tokens.
bool css_parse_position_area(TokenReader &r_reader, PositionArea &r_out) {
	const AreaKeyword *kw[2] = { nullptr, nullptr };
	String text;
	int count = 0;
	while (!r_reader.at_end() && count < 2) {
		const CssToken *k = r_reader.peek();
		if (k->type != CSS_TOKEN_IDENT) {
			break;
		}
		const AreaKeyword *a = find_area_keyword(k->value);
		if (!a) {
			return false;
		}
		kw[count++] = a;
		text += (text.is_empty() ? "" : " ") + k->value.to_lower();
		r_reader.next();
	}
	if (count == 0) {
		return false;
	}
	PositionArea area;
	area.is_set = true;
	area.text = text;
	const AreaKeyword *x = nullptr, *y = nullptr;
	if (count == 1) {
		if (kw[0]->axis == 0) {
			x = kw[0];
		} else if (kw[0]->axis == 1) {
			y = kw[0];
		} else {
			x = y = kw[0];
		}
	} else {
		const AreaKeyword *a = kw[0], *b = kw[1];
		if (a->axis == 2 && b->axis == 2) {
			y = a; // the first is the block axis, the second the inline axis
			x = b;
		} else if (a->axis == 2) {
			if (b->axis == 0) {
				x = b;
				y = a;
			} else {
				y = b;
				x = a;
			}
		} else if (b->axis == 2) {
			if (a->axis == 0) {
				x = a;
				y = b;
			} else {
				y = a;
				x = b;
			}
		} else if (a->axis != b->axis) {
			x = a->axis == 0 ? a : b;
			y = a->axis == 1 ? a : b;
		} else {
			return false; // two keywords of one axis
		}
	}
	if (x) {
		area.x_lo = x->lo;
		area.x_hi = x->hi;
		area.x_logical = x->logical;
	}
	if (y) {
		area.y_lo = y->lo;
		area.y_hi = y->hi;
	}
	r_out = area;
	return true;
}

String css_serialize_position_area(const PositionArea &p_area) {
	return p_area.is_set ? (p_area.text.is_empty() ? String("span-all") : p_area.text) : String("none");
}

bool css_parse_position_try_fallbacks(TokenReader &r_reader, Vector<PositionTryOption> &r_out) {
	r_out.clear();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	TokenReader part;
	while (r_reader.split_comma(part)) {
		PositionTryOption opt;
		bool area_part = false;
		TokenReader probe = part;
		while (!probe.at_end()) {
			const CssToken *k = probe.next();
			uint8_t tactic;
			if (k->type == CSS_TOKEN_IDENT && !k->value.begins_with("--") && !is_tactic(k->value, tactic)) {
				area_part = true;
			}
		}
		if (area_part) {
			if (!css_parse_position_area(part, opt.area) || !part.at_end()) {
				return false;
			}
		} else {
			while (!part.at_end()) {
				const CssToken *k = part.next();
				uint8_t tactic;
				if (k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				if (k->value.begins_with("--")) {
					if (!opt.name.is_empty()) {
						return false;
					}
					opt.name = StringName(k->value);
				} else if (is_tactic(k->value, tactic) && opt.tactic_count < 3) {
					opt.tactics[opt.tactic_count++] = tactic;
				} else {
					return false;
				}
			}
			if (opt.name.is_empty() && opt.tactic_count == 0) {
				return false;
			}
		}
		r_out.push_back(opt);
	}
	return !r_out.is_empty();
}

String css_serialize_position_try_fallbacks(const Vector<PositionTryOption> &p_list) {
	if (p_list.is_empty()) {
		return "none";
	}
	String r;
	for (int i = 0; i < p_list.size(); i++) {
		const PositionTryOption &o = p_list[i];
		if (i) {
			r += ", ";
		}
		if (o.area.is_set) {
			r += css_serialize_position_area(o.area);
			continue;
		}
		static const char *const names[] = { "", "flip-block", "flip-inline", "flip-start" };
		String t = String(o.name);
		for (int k = 0; k < o.tactic_count; k++) {
			t += (t.is_empty() ? "" : " ") + String(names[o.tactics[k]]);
		}
		r += t;
	}
	return r;
}

} // namespace HtmlUI
