/**************************************************************************/
/*  layout_used_values.cpp                                                */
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

#include "layout_used_values.h"

namespace HtmlUI {

namespace {

String px_text(float p_v) {
	return css_format_number(Math::is_zero_approx(p_v) ? 0.0 : (double)p_v) + "px";
}

// Whether the box is laid out as a box of its own (a LayoutBox in Blink): not a non-replaced inline, a text run or a line break.
bool is_box_level(const Box &p_box) {
	return p_box.type != BOX_INLINE && p_box.type != BOX_TEXT && p_box.type != BOX_LINE_BREAK;
}

// The nearest ancestor that is a box of its own, which percentages of an in-flow offset resolve against.
const Box *container_of(const LayoutTree &p_tree, const Box &p_box) {
	BoxId p = p_box.parent;
	while (p != INVALID_BOX && p_tree.boxes[p].type == BOX_INLINE) {
		p = p_tree.boxes[p].parent;
	}
	return p == INVALID_BOX ? nullptr : &p_tree.boxes[p];
}

String shorthand_text(const String v[4]) {
	if (v[0] == v[1] && v[1] == v[2] && v[2] == v[3]) {
		return v[0];
	}
	if (v[0] == v[2] && v[1] == v[3]) {
		return v[0] + " " + v[1];
	}
	if (v[1] == v[3]) {
		return v[0] + " " + v[1] + " " + v[2];
	}
	return v[0] + " " + v[1] + " " + v[2] + " " + v[3];
}

// One offset (top, right, bottom or left, in that order) of a positioned box, as the used value.
bool used_offset(const LayoutTree &p_tree, const ComputedStyle &p_style, const Box &p_box, int p_side, String &r_text) {
	if (p_style.uses_anchor_positioning()) {
		return false;
	}
	const Length &len = p_style.inset[p_side];
	const bool vertical = p_side == 0 || p_side == 2;
	if (p_style.position == POSITION_RELATIVE) {
		const Box *cb = container_of(p_tree, p_box);
		if (!cb) {
			return false;
		}
		const float basis = vertical ? cb->content_rect().size.y : cb->content_rect().size.x;
		// An auto offset is the negative of the opposite one, or zero when both are auto.
		const Length &own = len;
		const Length &opposite = p_style.inset[(p_side + 2) % 4];
		auto resolved = [&](const Length &l) {
			if (l.kind != Length::FIXED) {
				return NAN;
			}
			return l.resolve(l.has_percent() && basis < 0.0f ? 0.0f : basis);
		};
		if (own.kind == Length::AUTO) {
			if (opposite.kind == Length::AUTO) {
				r_text = "0px";
			} else {
				const float o = resolved(opposite);
				if (Math::is_nan(o)) {
					return false;
				}
				r_text = px_text(-o);
			}
			return true;
		}
		const float v = resolved(own);
		if (Math::is_nan(v)) {
			return false;
		}
		r_text = px_text(v);
		return true;
	}
	if (p_style.position == POSITION_ABSOLUTE || p_style.position == POSITION_FIXED) {
		BoxId cbid = p_box.containing_block;
		if (p_style.position == POSITION_FIXED || cbid == INVALID_BOX) {
			cbid = 0;
		}
		const Rect2 cb = p_tree.boxes[cbid].padding_rect();
		const Rect2 m = p_box.margin_rect();
		float v = 0.0f;
		switch (p_side) {
			case 0:
				v = m.position.y - cb.position.y;
				break;
			case 1:
				v = cb.position.x + cb.size.x - (m.position.x + m.size.x);
				break;
			case 2:
				v = cb.position.y + cb.size.y - (m.position.y + m.size.y);
				break;
			default:
				v = m.position.x - cb.position.x;
				break;
		}
		r_text = px_text(v);
		return true;
	}
	return false; // static and sticky: the computed value
}

} // namespace

bool layout_used_value_text(const LayoutTree &p_tree, const ComputedStyle &p_style, NodeId p_node, CssProp p_prop, String &r_text) {
	// The two-sided logical shorthands (margin-inline, padding-block, inset-inline ...): the used values of their longhands.
	CssProp first = CSS_PROP_INVALID;
	switch (p_prop) {
		case CSS_PROP_MARGIN_INLINE:
			first = CSS_PROP_MARGIN_INLINE_START;
			break;
		case CSS_PROP_MARGIN_BLOCK:
			first = CSS_PROP_MARGIN_BLOCK_START;
			break;
		case CSS_PROP_PADDING_INLINE:
			first = CSS_PROP_PADDING_INLINE_START;
			break;
		case CSS_PROP_PADDING_BLOCK:
			first = CSS_PROP_PADDING_BLOCK_START;
			break;
		case CSS_PROP_INSET_INLINE:
			first = CSS_PROP_INSET_INLINE_START;
			break;
		case CSS_PROP_INSET_BLOCK:
			first = CSS_PROP_INSET_BLOCK_START;
			break;
		default:
			break;
	}
	if (first != CSS_PROP_INVALID) {
		String v[2];
		bool any = false;
		for (int i = 0; i < 2; i++) {
			const CssProp longhand = (CssProp)(first + i);
			if (layout_used_value_text(p_tree, p_style, p_node, longhand, v[i])) {
				any = true;
			} else {
				v[i] = css_serialize_property(longhand, p_style);
			}
		}
		if (!any) {
			return false;
		}
		r_text = v[0] == v[1] ? v[0] : v[0] + " " + v[1];
		return true;
	}
	// A logical property is the physical one it names for this element's direction and writing mode.
	p_prop = css_logical_to_physical(p_prop, p_style.direction == DIRECTION_RTL, p_style.writing_mode);
	switch (p_prop) {
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT:
		case CSS_PROP_MARGIN_TOP:
		case CSS_PROP_MARGIN_RIGHT:
		case CSS_PROP_MARGIN_BOTTOM:
		case CSS_PROP_MARGIN_LEFT:
		case CSS_PROP_PADDING_TOP:
		case CSS_PROP_PADDING_RIGHT:
		case CSS_PROP_PADDING_BOTTOM:
		case CSS_PROP_PADDING_LEFT:
		case CSS_PROP_TOP:
		case CSS_PROP_RIGHT:
		case CSS_PROP_BOTTOM:
		case CSS_PROP_LEFT:
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT:
		case CSS_PROP_MARGIN:
		case CSS_PROP_PADDING:
		case CSS_PROP_INSET:
		case CSS_PROP_GRID_TEMPLATE_COLUMNS:
		case CSS_PROP_GRID_TEMPLATE_ROWS:
			break;
		default:
			return false;
	}
	if (p_style.display == DISPLAY_NONE || p_style.display == DISPLAY_CONTENTS) {
		return false;
	}
	const BoxId *id = p_tree.node_to_box.getptr(p_node);
	if (!id || *id >= p_tree.boxes.size()) {
		return false;
	}
	const Box &b = p_tree.boxes[*id];
	if (b.style != &p_style) {
		return false;
	}
	switch (p_prop) {
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT: {
			if (!is_box_level(b)) {
				return false;
			}
			const bool horizontal = p_prop == CSS_PROP_WIDTH;
			float v = horizontal ? b.border_rect.size.x : b.border_rect.size.y;
			if (p_style.box_sizing != BOX_SIZING_BORDER_BOX) {
				v -= horizontal ? b.border.left + b.border.right + b.padding.left + b.padding.right : b.border.top + b.border.bottom + b.padding.top + b.padding.bottom;
			}
			r_text = px_text(MAX(0.0f, v));
			return true;
		}
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT: {
			const Length &l = p_prop == CSS_PROP_MIN_WIDTH ? p_style.min_width : p_style.min_height;
			if (l.kind != Length::AUTO) {
				return false;
			}
			const Box *parent = container_of(p_tree, b);
			r_text = parent && (parent->type == BOX_FLEX || parent->type == BOX_GRID) ? "auto" : "0px";
			return true;
		}
		case CSS_PROP_GRID_TEMPLATE_COLUMNS:
		case CSS_PROP_GRID_TEMPLATE_ROWS: {
			// A grid container lists the tracks it laid out, in px, with the line names the template gave (a subgrid its
			// own line names only).
			if (b.type != BOX_GRID) {
				return false;
			}
			const GridUsedAxis &u = b.rare().grid_used[p_prop == CSS_PROP_GRID_TEMPLATE_ROWS ? 1 : 0];
			if (!u.valid) {
				return false;
			}
			const int n = u.sizes.size();
			String text = u.subgrid ? "subgrid" : "";
			auto add = [&](const String &p_part) { text += (text.is_empty() ? "" : " ") + p_part; };
			for (int i = 0; i <= n; i++) {
				if (i < u.names.size() && (u.subgrid || !u.names[i].is_empty())) {
					add("[" + u.names[i] + "]");
				}
				if (i < n && !u.subgrid) {
					add(px_text(u.sizes[i]));
				}
			}
			r_text = text;
			return true;
		}
		case CSS_PROP_MARGIN_TOP:
		case CSS_PROP_MARGIN_RIGHT:
		case CSS_PROP_MARGIN_BOTTOM:
		case CSS_PROP_MARGIN_LEFT: {
			if (!is_box_level(b) && (p_prop == CSS_PROP_MARGIN_TOP || p_prop == CSS_PROP_MARGIN_BOTTOM)) {
				return false;
			}
			// A fixed margin stays as written even when the box's width or height over-constrains it and layout moved the
			// difference into it (Blink answers the computed value for a fixed length, the used one for auto and percentages).
			const Length &declared = p_style.margin[p_prop - CSS_PROP_MARGIN_TOP];
			if (declared.kind == Length::FIXED && !declared.has_percent()) {
				return false;
			}
			const float v[4] = { b.margin.top, b.margin.right, b.margin.bottom, b.margin.left };
			r_text = px_text(v[p_prop - CSS_PROP_MARGIN_TOP]);
			return true;
		}
		case CSS_PROP_PADDING_TOP:
		case CSS_PROP_PADDING_RIGHT:
		case CSS_PROP_PADDING_BOTTOM:
		case CSS_PROP_PADDING_LEFT: {
			const float v[4] = { b.padding.top, b.padding.right, b.padding.bottom, b.padding.left };
			r_text = px_text(v[p_prop - CSS_PROP_PADDING_TOP]);
			return true;
		}
		case CSS_PROP_TOP:
		case CSS_PROP_RIGHT:
		case CSS_PROP_BOTTOM:
		case CSS_PROP_LEFT:
			return used_offset(p_tree, p_style, b, p_prop - CSS_PROP_TOP, r_text);
		case CSS_PROP_MARGIN:
		case CSS_PROP_PADDING:
		case CSS_PROP_INSET: {
			const CssProp first_side = p_prop == CSS_PROP_MARGIN ? CSS_PROP_MARGIN_TOP : (p_prop == CSS_PROP_PADDING ? CSS_PROP_PADDING_TOP : CSS_PROP_TOP);
			String v[4];
			for (int i = 0; i < 4; i++) {
				if (!layout_used_value_text(p_tree, p_style, p_node, (CssProp)(first_side + i), v[i])) {
					v[i] = css_serialize_property((CssProp)(first_side + i), p_style);
				}
			}
			r_text = shorthand_text(v);
			return true;
		}
		default:
			return false;
	}
}

} // namespace HtmlUI
