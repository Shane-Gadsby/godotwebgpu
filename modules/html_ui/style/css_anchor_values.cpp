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

// The keyword groups of <position-area>: the two keywords of one value come from one group (the neutral `center` and `span-all` go with any).
enum AreaGroup : uint8_t {
	GROUP_ANY, // center, span-all
	GROUP_PHYSICAL, // left, right, x-start, ... top, bottom, y-start ...: each names an axis
	GROUP_BLOCK_INLINE, // block-start ..., inline-start ...: each names an axis of the containing block's writing mode
	GROUP_START_END, // start, end, span-start, span-end: the first is the block axis, the second the inline one (one: both)
	GROUP_SELF_START_END, // the same in the box's own writing mode
	GROUP_SELF_BLOCK_INLINE, // self-block-start ..., self-inline-start ...: each names an axis of the box's own writing mode
};

struct AreaKeyword {
	const char *name;
	uint8_t group;
	int axis; // 0 x, 1 y (block: 0, inline: 1 in the block-inline groups), 2 either
	uint8_t lo, hi;
	bool start_based; // counted from the start of the axis in the writing mode, not from the left or the top
};

const AreaKeyword area_keywords[] = {
	{ "left", GROUP_PHYSICAL, 0, 0, 0, false },
	{ "right", GROUP_PHYSICAL, 0, 2, 2, false },
	{ "span-left", GROUP_PHYSICAL, 0, 0, 1, false },
	{ "span-right", GROUP_PHYSICAL, 0, 1, 2, false },
	{ "x-start", GROUP_PHYSICAL, 0, 0, 0, true },
	{ "x-end", GROUP_PHYSICAL, 0, 2, 2, true },
	{ "span-x-start", GROUP_PHYSICAL, 0, 0, 1, true },
	{ "span-x-end", GROUP_PHYSICAL, 0, 1, 2, true },
	{ "top", GROUP_PHYSICAL, 1, 0, 0, false },
	{ "bottom", GROUP_PHYSICAL, 1, 2, 2, false },
	{ "span-top", GROUP_PHYSICAL, 1, 0, 1, false },
	{ "span-bottom", GROUP_PHYSICAL, 1, 1, 2, false },
	{ "y-start", GROUP_PHYSICAL, 1, 0, 0, true },
	{ "y-end", GROUP_PHYSICAL, 1, 2, 2, true },
	{ "span-y-start", GROUP_PHYSICAL, 1, 0, 1, true },
	{ "span-y-end", GROUP_PHYSICAL, 1, 1, 2, true },
	{ "block-start", GROUP_BLOCK_INLINE, 0, 0, 0, true },
	{ "block-end", GROUP_BLOCK_INLINE, 0, 2, 2, true },
	{ "span-block-start", GROUP_BLOCK_INLINE, 0, 0, 1, true },
	{ "span-block-end", GROUP_BLOCK_INLINE, 0, 1, 2, true },
	{ "inline-start", GROUP_BLOCK_INLINE, 1, 0, 0, true },
	{ "inline-end", GROUP_BLOCK_INLINE, 1, 2, 2, true },
	{ "span-inline-start", GROUP_BLOCK_INLINE, 1, 0, 1, true },
	{ "span-inline-end", GROUP_BLOCK_INLINE, 1, 1, 2, true },
	{ "self-block-start", GROUP_SELF_BLOCK_INLINE, 0, 0, 0, true },
	{ "self-block-end", GROUP_SELF_BLOCK_INLINE, 0, 2, 2, true },
	{ "span-self-block-start", GROUP_SELF_BLOCK_INLINE, 0, 0, 1, true },
	{ "span-self-block-end", GROUP_SELF_BLOCK_INLINE, 0, 1, 2, true },
	{ "self-inline-start", GROUP_SELF_BLOCK_INLINE, 1, 0, 0, true },
	{ "self-inline-end", GROUP_SELF_BLOCK_INLINE, 1, 2, 2, true },
	{ "span-self-inline-start", GROUP_SELF_BLOCK_INLINE, 1, 0, 1, true },
	{ "span-self-inline-end", GROUP_SELF_BLOCK_INLINE, 1, 1, 2, true },
	{ "center", GROUP_ANY, 2, 1, 1, false },
	{ "span-all", GROUP_ANY, 2, 0, 2, false },
	{ "start", GROUP_START_END, 2, 0, 0, true },
	{ "end", GROUP_START_END, 2, 2, 2, true },
	{ "span-start", GROUP_START_END, 2, 0, 1, true },
	{ "span-end", GROUP_START_END, 2, 1, 2, true },
	{ "self-start", GROUP_SELF_START_END, 2, 0, 0, true },
	{ "self-end", GROUP_SELF_START_END, 2, 2, 2, true },
	{ "span-self-start", GROUP_SELF_START_END, 2, 0, 1, true },
	{ "span-self-end", GROUP_SELF_START_END, 2, 1, 2, true },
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
	// All the keywords that are not neutral come from one group.
	uint8_t group = GROUP_ANY;
	for (int i = 0; i < count; i++) {
		if (kw[i]->group == GROUP_ANY) {
			continue;
		}
		if (group != GROUP_ANY && group != kw[i]->group) {
			return false; // `top inline-start`, `start left`: physical and logical do not mix
		}
		group = kw[i]->group;
	}
	const AreaKeyword *first_axis = nullptr, *second_axis = nullptr; // for the first axis (x, or block), and the second (y, or inline)
	if (group == GROUP_PHYSICAL || group == GROUP_BLOCK_INLINE || group == GROUP_SELF_BLOCK_INLINE) {
		// Each keyword names an axis; a neutral one takes the one left.
		const AreaKeyword *slot[2] = { nullptr, nullptr };
		for (int i = 0; i < count; i++) {
			if (kw[i]->group == GROUP_ANY) {
				continue;
			}
			if (slot[kw[i]->axis]) {
				return false; // two keywords of one axis
			}
			slot[kw[i]->axis] = kw[i];
		}
		for (int i = 0; i < count; i++) {
			if (kw[i]->group != GROUP_ANY) {
				continue;
			}
			if (!slot[0]) {
				slot[0] = kw[i];
			} else if (!slot[1]) {
				slot[1] = kw[i];
			} else {
				return false;
			}
		}
		first_axis = slot[0];
		second_axis = slot[1];
	} else {
		// start, end, center ...: the first keyword is the block axis, the second the inline one; one keyword serves both.
		first_axis = kw[0];
		second_axis = count == 2 ? kw[1] : kw[0];
	}
	area.kind = group == GROUP_PHYSICAL ? PositionArea::PHYSICAL : ((group == GROUP_SELF_START_END || group == GROUP_SELF_BLOCK_INLINE) ? PositionArea::SELF_BLOCK_INLINE : PositionArea::BLOCK_INLINE);
	if (first_axis) {
		area.x_lo = first_axis->lo;
		area.x_hi = first_axis->hi;
		area.x_start_based = first_axis->start_based;
	}
	if (second_axis) {
		area.y_lo = second_axis->lo;
		area.y_hi = second_axis->hi;
		area.y_start_based = second_axis->start_based;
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
			uint8_t tactic = 0;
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
				uint8_t tactic = 0;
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
