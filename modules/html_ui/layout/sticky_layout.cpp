/**************************************************************************/
/*  sticky_layout.cpp                                                     */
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

#include "layout_internal.h"

// position: sticky (CSS Positioned Layout 3 section 3.4). The box is laid out in normal flow; once the scroll offsets are
// known it is moved, with its subtree, so that its margin box stays inside the scrollport of its nearest scroll container
// (the document's viewport when there is none) by the offsets `top`/`right`/`bottom`/`left` ask for, and never leaves its
// containing block (the nearest ancestor that is not a table row or row group).

namespace HtmlUI {

namespace {

// The part of an axis a sticky box may move in: the shift that keeps it inside the scrollport by the insets, bounded by
// the containing block. p_start/p_end: the box's margin box edges; the insets are NAN when auto.
float sticky_axis_shift(float p_start, float p_end, float p_port_start, float p_port_end, float p_inset_start, float p_inset_end, float p_cb_start, float p_cb_end) {
	float shift = 0.0f;
	if (!Math::is_nan(p_inset_end)) {
		const float limit = p_port_end - p_inset_end;
		if (p_end > limit) {
			shift = limit - p_end;
		}
	}
	if (!Math::is_nan(p_inset_start)) {
		const float limit = p_port_start + p_inset_start;
		if (p_start + shift < limit) {
			shift = limit - p_start;
		}
	}
	shift = MIN(shift, p_cb_end - p_end);
	shift = MAX(shift, p_cb_start - p_start);
	return shift;
}

bool is_table_row_part(const Box &p_box) {
	return p_box.style && (p_box.style->display == DISPLAY_TABLE_ROW || p_box.style->display == DISPLAY_TABLE_ROW_GROUP || p_box.style->display == DISPLAY_TABLE_HEADER_GROUP || p_box.style->display == DISPLAY_TABLE_FOOTER_GROUP);
}

} // namespace

// Moves every sticky box back to where the layout put it (the tree is attached).
void LayoutEngine::undo_sticky_offsets(LayoutTree &r_tree, bool p_record_damage) {
	FlowCtx ctx(*this);
	for (const BoxId i : r_tree.sticky_boxes) {
		Box &bx = r_tree.boxes[i];
		if (i != 0 && bx.rare().sticky_shift != Vector2()) {
			ctx.shift_subtree(i, -bx.rare().sticky_shift, false);
			r_tree.boxes[i].rare_mut().sticky_shift = Vector2();
			if (p_record_damage) {
				r_tree.damage.mark_subtree(i);
			}
		}
	}
}

void LayoutEngine::apply_sticky_offsets(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree) {
	if (r_tree.has_anchored) {
		reposition_anchored(p_dom, p_styles, r_tree);
	}
	if (!r_tree.has_sticky || r_tree.boxes.size() < 2) {
		return;
	}
	attach(r_tree, p_dom, p_styles);
	FlowCtx ctx(*this);
	LocalVector<Vector2> prev_shifts;
	prev_shifts.resize(r_tree.sticky_boxes.size());
	for (uint32_t k = 0; k < r_tree.sticky_boxes.size(); k++) {
		prev_shifts[k] = r_tree.boxes[r_tree.sticky_boxes[k]].rare().sticky_shift;
	}
	// Undo the last shifts first: a sticky box inside another one is positioned from the final position of its parent.
	undo_sticky_offsets(r_tree, false);
	for (uint32_t k = 0; k < r_tree.sticky_boxes.size(); k++) {
		const BoxId i = r_tree.sticky_boxes[k];
		const Box &bx = r_tree.boxes[i];
		if (i == 0 || !bx.style || bx.type == BOX_TEXT || bx.anonymous || bx.style->position != POSITION_STICKY) {
			if (prev_shifts[k] != Vector2()) {
				r_tree.damage.mark_subtree(i);
			}
			continue;
		}
		// The scrollport: the nearest scroll container's padding box, as laid out (scroll offset added back), or the viewport.
		Rect2 port(r_tree.boxes[0].scroll_position(), Vector2(r_tree.viewport_width, r_tree.viewport_height));
		for (BoxId a = bx.parent; a != INVALID_BOX && a != 0; a = r_tree.boxes[a].parent) {
			const Box &ab = r_tree.boxes[a];
			if (ab.style && ab.type != BOX_TEXT && ab.style->is_scroll_container()) {
				port = ab.padding_rect();
				port.position += ab.scroll_position();
				break;
			}
		}
		BoxId cbi = bx.parent;
		while (cbi != INVALID_BOX && cbi != 0 && is_table_row_part(r_tree.boxes[cbi])) {
			cbi = r_tree.boxes[cbi].parent;
		}
		if (cbi == INVALID_BOX) {
			if (prev_shifts[k] != Vector2()) {
				r_tree.damage.mark_subtree(i);
			}
			continue;
		}
		const Rect2 cb = cbi == 0 ? Rect2(Vector2(), Vector2(r_tree.viewport_width, MAX(r_tree.viewport_height, r_tree.document_scroll_size.y))) : r_tree.boxes[cbi].content_rect();
		const Rect2 mr = bx.margin_rect();
		float inset[4]; // top right bottom left
		for (int m = 0; m < 4; m++) {
			const Length &l = bx.style->inset[m];
			inset[m] = l.kind == Length::FIXED ? l.resolve(m % 2 == 0 ? port.size.y : port.size.x) : NAN;
		}
		const Vector2 shift(
				sticky_axis_shift(mr.position.x, mr.position.x + mr.size.x, port.position.x, port.position.x + port.size.x, inset[3], inset[1], cb.position.x, cb.position.x + cb.size.x),
				sticky_axis_shift(mr.position.y, mr.position.y + mr.size.y, port.position.y, port.position.y + port.size.y, inset[0], inset[2], cb.position.y, cb.position.y + cb.size.y));
		if (shift != Vector2()) {
			ctx.shift_subtree(i, shift, false);
			r_tree.boxes[i].rare_mut().sticky_shift = shift;
		}
		if (r_tree.boxes[i].rare().sticky_shift != prev_shifts[k]) {
			r_tree.damage.mark_subtree(i);
		}
	}
}

} // namespace HtmlUI
