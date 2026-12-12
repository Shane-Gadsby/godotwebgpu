/**************************************************************************/
/*  anchor_layout.cpp                                                     */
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

#include "anchor_layout.h"

#include "../style/css_values.h"

// Anchor positioning (CSS Anchor Positioning Level 1), layout half.
//
// - An absolutely positioned box that names an anchor (anchor() or anchor-size() in a length, position-area, an anchor-center
//   alignment, position-try-fallbacks) is not laid out where the flow meets it: FlowCtx::layout_positioned() parks it
//   (defer_anchored()) and layout_anchored() lays it out once everything else, the anchors included, has its final place.
//   One that is itself an anchor, or inside one, of a box waiting before it, goes first (anchored_ready()).
// - AnchorSession is the resolver anchor() and anchor-size() ask while the box's lengths are evaluated, and builds the
//   position-area cell (the inset-modified containing block) and the alignment inside it.
// - A box that overflows its inset-modified containing block tries its position-try-fallbacks in order (a @position-try rule, the
//   flip tactics, or a position-area) and keeps the first that fits; position-try-order may reorder them by the room they leave.
//   position-visibility can hide the box when its anchor is clipped away, it overflows, or an anchor is missing.
// - Each anchored box records where it ended up (LayoutTree::anchor_placement: the fallback in use and the side of its anchor it is on)
//   for `@container anchored()`, which HtmlView reports to the style engine after layout. A ::before or ::after that names no anchor of
//   its own is positioned against its originating box's (an engine extension: Chrome cannot), so a tooltip's tail can aim at the item.
// Not done: anchors that move with a scroll container's offset (boxes sit where layout puts them; the scroll is applied when
// painting), anchor-scope, and vertical writing modes.

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// AnchorSession

AnchorSession::AnchorSession(FlowCtx &p_ctx, BoxId p_box, const Rect2 &p_cb, bool p_active) :
		ctx(p_ctx), box(p_box), style(p_ctx.b(p_box).style), cb(p_cb), imcb(p_cb), active(p_active) {
	if (!active) {
		return;
	}
	rtl = style->direction == DIRECTION_RTL;
	anchor_box = default_anchor_box();
	anchor_valid = anchor_box != INVALID_BOX && ctx.anchored_ready(anchor_box);
	fn_anchor_valid = anchor_valid && (style->position_anchor_auto || !style->position_anchor.is_empty() || ctx.b(box).pseudo != PSEUDO_ELEMENT_NONE);
	if (style->position_area.is_set && anchor_valid) {
		const Rect2 ar = visual_rect(anchor_box);
		const PositionArea &pa = style->position_area;
		// The 3x3 grid the containing block and the anchor make: the anchor's edges, kept inside the containing block.
		const float x0 = cb.position.x, x3 = cb.position.x + cb.size.x;
		const float x1 = CLAMP(ar.position.x, x0, x3), x2 = CLAMP(ar.position.x + ar.size.x, x1, x3);
		const float y0 = cb.position.y, y3 = cb.position.y + cb.size.y;
		const float y1 = CLAMP(ar.position.y, y0, y3), y2 = CLAMP(ar.position.y + ar.size.y, y1, y3);
		const float xs[4] = { x0, x1, x2, x3 };
		const float ys[4] = { y0, y1, y2, y3 };
		int xlo = pa.x_lo, xhi = pa.x_hi;
		if (pa.x_logical && rtl) {
			xlo = 2 - pa.x_hi;
			xhi = 2 - pa.x_lo;
		}
		imcb = Rect2(xs[xlo], ys[pa.y_lo], xs[xhi + 1] - xs[xlo], ys[pa.y_hi + 1] - ys[pa.y_lo]);
		area_active = true;
	}
	saved_resolver = CalcNode::anchor_resolver;
	CalcNode::anchor_resolver = this;
	installed = true;
}

AnchorSession::~AnchorSession() {
	if (installed) {
		CalcNode::anchor_resolver = saved_resolver;
	}
}

BoxId AnchorSession::find_anchor(const StringName &p_name) const {
	const LocalVector<BoxId> *list = ctx.tree.anchor_index.getptr(p_name);
	if (!list) {
		return INVALID_BOX;
	}
	BoxId best_before = INVALID_BOX, best_any = INVALID_BOX;
	for (BoxId c : *list) {
		if (c == box) {
			continue;
		}
		bool inside = false; // an anchor cannot be inside the box that is positioned against it
		for (BoxId a = ctx.b(c).parent; a != INVALID_BOX; a = ctx.b(a).parent) {
			if (a == box) {
				inside = true;
				break;
			}
		}
		if (inside) {
			continue;
		}
		best_any = c;
		if (c < box) {
			best_before = c;
		}
	}
	return best_before != INVALID_BOX ? best_before : best_any;
}

BoxId AnchorSession::default_anchor_box() const {
	if (style->position_anchor_none) {
		return INVALID_BOX;
	}
	if (!style->position_anchor.is_empty()) {
		return find_anchor(style->position_anchor);
	}
	const Box &bx = ctx.b(box);
	if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE) {
		const NodeId implicit = ctx.dom.get_implicit_anchor(bx.node);
		if (implicit != INVALID_NODE) {
			const HashMap<NodeId, BoxId>::Iterator it = ctx.tree.node_to_box.find(implicit);
			if (it) {
				return it->value;
			}
		}
	}
	// An engine extension (Chrome cannot do it): a ::before or ::after that names no anchor of its own is positioned against its
	// originating box's, so a tooltip's tail can aim at the item with anchor(center), whichever fallback placed the tooltip.
	if (bx.pseudo != PSEUDO_ELEMENT_NONE && bx.parent != INVALID_BOX) {
		const Box &origin = ctx.b(bx.parent);
		if (origin.style && !origin.style->position_anchor_none) {
			if (!origin.style->position_anchor.is_empty()) {
				return find_anchor(origin.style->position_anchor);
			}
			if (origin.node != INVALID_NODE && origin.pseudo == PSEUDO_ELEMENT_NONE) {
				const NodeId implicit = ctx.dom.get_implicit_anchor(origin.node);
				if (implicit != INVALID_NODE) {
					const HashMap<NodeId, BoxId>::Iterator it = ctx.tree.node_to_box.find(implicit);
					if (it) {
						return it->value;
					}
				}
			}
		}
	}
	return INVALID_BOX;
}

// The anchor as it is drawn. Boxes sit where layout put them and a scroll container's offset moves what is painted inside it, so the
// containers around the anchor that do not also hold the positioned box shift it; so does the document when the box is fixed.
Rect2 AnchorSession::visual_rect(BoxId p_anchor) const {
	Rect2 r = ctx.b(p_anchor).border_rect;
	Vector2 shift;
	for (BoxId a = ctx.b(p_anchor).parent; a != INVALID_BOX && a != 0; a = ctx.b(a).parent) {
		bool holds_box = false;
		for (BoxId q = box; q != INVALID_BOX; q = ctx.b(q).parent) {
			if (q == a) {
				holds_box = true;
				break;
			}
		}
		if (holds_box) {
			break; // the box scrolls with the anchor from here up
		}
		const Box &ab = ctx.b(a);
		if (ab.style && ab.style->is_scroll_container()) {
			shift += ab.scroll_position();
		}
	}
	const bool fixed = style->position == POSITION_FIXED || ctx.b(box).top_layer;
	if (fixed) {
		shift += ctx.b(0).scroll_position();
	}
	r.position -= shift;
	return r;
}

uint8_t AnchorSession::side_of(const Rect2 &p_box) const {
	if (!anchor_valid) {
		return ANCHOR_SIDE_NONE;
	}
	const Rect2 a = visual_rect(anchor_box);
	const float eps = 0.05f;
	if (p_box.position.y + p_box.size.y <= a.position.y + eps) {
		return ANCHOR_SIDE_TOP;
	}
	if (p_box.position.y >= a.position.y + a.size.y - eps) {
		return ANCHOR_SIDE_BOTTOM;
	}
	if (p_box.position.x + p_box.size.x <= a.position.x + eps) {
		return ANCHOR_SIDE_LEFT;
	}
	if (p_box.position.x >= a.position.x + a.size.x - eps) {
		return ANCHOR_SIDE_RIGHT;
	}
	return ANCHOR_SIDE_OVERLAP;
}

bool AnchorSession::anchor_rect(const StringName &p_name, bool p_has_name, Rect2 &r_rect) {
	BoxId a = anchor_box;
	bool ok = fn_anchor_valid;
	if (p_has_name) {
		a = find_anchor(p_name);
		ok = a != INVALID_BOX && ctx.anchored_ready(a);
	}
	if (!ok || a == INVALID_BOX) {
		return false;
	}
	r_rect = visual_rect(a);
	return true;
}

float AnchorSession::inset(int p_index, const Length &p_length, float p_basis) {
	if (p_length.kind == Length::AUTO) {
		return NAN;
	}
	cur_inset = p_index;
	const bool prior = failed;
	failed = false;
	const float v = resolve_len(p_length, p_basis);
	const bool f = failed;
	failed = prior;
	cur_inset = -1;
	if (f) {
		any_failed = true;
		return NAN; // an invalid anchor() makes the inset auto
	}
	return v;
}

bool AnchorSession::anchor(const StringName &p_name, bool p_has_name, uint8_t p_side, float p_percent, float &r_value) {
	if (cur_inset < 0) {
		return false; // anchor() is for the inset properties
	}
	Rect2 ar;
	if (!anchor_rect(p_name, p_has_name, ar)) {
		return false;
	}
	const bool horizontal = cur_inset == 1 || cur_inset == 3;
	const float lo = horizontal ? ar.position.x : ar.position.y;
	const float hi = lo + (horizontal ? ar.size.x : ar.size.y);
	float c;
	switch (p_side) {
		case CalcNode::ANCHOR_TOP:
			if (horizontal) {
				return false;
			}
			c = lo;
			break;
		case CalcNode::ANCHOR_BOTTOM:
			if (horizontal) {
				return false;
			}
			c = hi;
			break;
		case CalcNode::ANCHOR_LEFT:
			if (!horizontal) {
				return false;
			}
			c = lo;
			break;
		case CalcNode::ANCHOR_RIGHT:
			if (!horizontal) {
				return false;
			}
			c = hi;
			break;
		case CalcNode::ANCHOR_START:
		case CalcNode::ANCHOR_SELF_START:
			c = horizontal && rtl ? hi : lo;
			break;
		case CalcNode::ANCHOR_END:
		case CalcNode::ANCHOR_SELF_END:
			c = horizontal && rtl ? lo : hi;
			break;
		case CalcNode::ANCHOR_CENTER:
			c = (lo + hi) * 0.5f;
			break;
		case CalcNode::ANCHOR_PERCENT:
			c = lo + (hi - lo) * p_percent / 100.0f;
			break;
		case CalcNode::ANCHOR_INSIDE:
			c = (cur_inset == 0 || cur_inset == 3) ? lo : hi;
			break;
		case CalcNode::ANCHOR_OUTSIDE:
			c = (cur_inset == 0 || cur_inset == 3) ? hi : lo;
			break;
		default:
			return false;
	}
	// The inset is the distance from the edge of the (inset modified) containing block the property is measured from.
	switch (cur_inset) {
		case 0:
			r_value = c - imcb.position.y;
			break;
		case 1:
			r_value = imcb.position.x + imcb.size.x - c;
			break;
		case 2:
			r_value = imcb.position.y + imcb.size.y - c;
			break;
		default:
			r_value = c - imcb.position.x;
			break;
	}
	return true;
}

bool AnchorSession::anchor_size(const StringName &p_name, bool p_has_name, uint8_t p_size, float &r_value) {
	Rect2 ar;
	if (!anchor_rect(p_name, p_has_name, ar)) {
		return false;
	}
	switch (p_size) {
		case CalcNode::ANCHOR_SIZE_WIDTH:
		case CalcNode::ANCHOR_SIZE_INLINE:
		case CalcNode::ANCHOR_SIZE_SELF_INLINE:
			r_value = ar.size.x;
			return true;
		case CalcNode::ANCHOR_SIZE_HEIGHT:
		case CalcNode::ANCHOR_SIZE_BLOCK:
		case CalcNode::ANCHOR_SIZE_SELF_BLOCK:
			r_value = ar.size.y;
			return true;
		default:
			return false;
	}
}

AnchorSession::Align AnchorSession::alignment(bool p_x) const {
	const AlignValue &v = p_x ? style->justify_self : style->align_self;
	switch (v.value) {
		case ALIGN_STRETCH:
			return ALIGN_MODE_STRETCH;
		case ALIGN_START:
		case ALIGN_FLEX_START:
		case ALIGN_SELF_START:
		case ALIGN_BASELINE:
		case ALIGN_LAST_BASELINE:
			return p_x && rtl ? ALIGN_MODE_END : ALIGN_MODE_START;
		case ALIGN_END:
		case ALIGN_FLEX_END:
		case ALIGN_SELF_END:
			return p_x && rtl ? ALIGN_MODE_START : ALIGN_MODE_END;
		case ALIGN_LEFT:
			return p_x ? ALIGN_MODE_START : ALIGN_MODE_NORMAL;
		case ALIGN_RIGHT:
			return p_x ? ALIGN_MODE_END : ALIGN_MODE_NORMAL;
		case ALIGN_CENTER:
			return ALIGN_MODE_CENTER;
		case ALIGN_ANCHOR_CENTER:
			return fn_anchor_valid ? ALIGN_MODE_ANCHOR_CENTER : ALIGN_MODE_CENTER;
		default:
			break;
	}
	if (!area_active) {
		return ALIGN_MODE_NORMAL;
	}
	// `normal` in a position-area: against the anchor's side of the cell, centred on the anchor when the area spans it.
	const PositionArea &pa = style->position_area;
	int lo = p_x ? pa.x_lo : pa.y_lo, hi = p_x ? pa.x_hi : pa.y_hi;
	if (p_x && pa.x_logical && rtl) {
		const int l = 2 - hi;
		hi = 2 - lo;
		lo = l;
	}
	if (hi <= 1 && lo == 0) {
		return ALIGN_MODE_END;
	}
	if (lo >= 1 && hi == 2 && !(lo == 1 && hi == 2 && false)) {
		return ALIGN_MODE_START;
	}
	return ALIGN_MODE_ANCHOR_CENTER;
}

float AnchorSession::place(bool p_x, Align p_align, float p_size, float p_margin_lo, float p_margin_hi, float p_inset_lo, float p_inset_hi, bool p_lo_auto, bool p_hi_auto) const {
	const float cb_size = p_x ? imcb.size.x : imcb.size.y;
	const float range_lo = p_lo_auto ? 0.0f : p_inset_lo;
	const float range_hi = cb_size - (p_hi_auto ? 0.0f : p_inset_hi);
	const float outer = p_size + p_margin_lo + p_margin_hi;
	// Safe alignment (the default for an abspos box): what does not fit in the space starts at its start.
	const AlignValue &av = p_x ? style->justify_self : style->align_self;
	if (!av.unsafe && outer > range_hi - range_lo && p_align != ALIGN_MODE_START && p_align != ALIGN_MODE_ANCHOR_CENTER) {
		return snap_lu(range_lo + p_margin_lo);
	}
	float pos;
	switch (p_align) {
		case ALIGN_MODE_END:
			pos = range_hi - p_margin_hi - p_size;
			break;
		case ALIGN_MODE_CENTER:
			pos = range_lo + (range_hi - range_lo - outer) * 0.5f + p_margin_lo;
			break;
		case ALIGN_MODE_ANCHOR_CENTER: {
			if (!anchor_valid) {
				pos = range_lo + (range_hi - range_lo - outer) * 0.5f + p_margin_lo;
				break;
			}
			const Rect2 ar = visual_rect(anchor_box);
			const float center = p_x ? ar.position.x + ar.size.x * 0.5f - imcb.position.x : ar.position.y + ar.size.y * 0.5f - imcb.position.y;
			pos = center - outer * 0.5f + p_margin_lo;
			// A box that fits stays inside the cell, however far off the anchor's middle that puts it.
			if (!av.unsafe && outer <= range_hi - range_lo) {
				pos = CLAMP(pos, range_lo + p_margin_lo, range_hi - p_margin_hi - p_size);
			}
			break;
		}
		default:
			pos = range_lo + p_margin_lo;
			break;
	}
	return snap_lu(pos);
}

// ---------------------------------------------------------------------------------------------------------------------
// The pass

void FlowCtx::defer_anchored(BoxId p_box) {
	if (tree.anchor_trial) {
		tree.anchor_trial_deferred.push_back(p_box);
		return;
	}
	uint8_t &state = tree.anchored_state[p_box];
	if (state == 1 || state == 2) {
		return;
	}
	state = 1;
	tree.anchored.push_back(p_box);
	tree.has_anchored = true;
}

namespace {

// The side and size keywords of an anchor() or anchor-size() after a flip tactic (CSS Anchor Positioning 1, 5.2.1).
uint8_t flipped_side(uint8_t p_side, int p_tactic, bool p_vertical_property) {
	using N = CalcNode;
	if (p_tactic == PositionTryOption::FLIP_BLOCK && p_vertical_property) {
		switch (p_side) {
			case N::ANCHOR_TOP:
				return N::ANCHOR_BOTTOM;
			case N::ANCHOR_BOTTOM:
				return N::ANCHOR_TOP;
			case N::ANCHOR_START:
				return N::ANCHOR_END;
			case N::ANCHOR_END:
				return N::ANCHOR_START;
			case N::ANCHOR_SELF_START:
				return N::ANCHOR_SELF_END;
			case N::ANCHOR_SELF_END:
				return N::ANCHOR_SELF_START;
			default:
				return p_side;
		}
	}
	if (p_tactic == PositionTryOption::FLIP_INLINE && !p_vertical_property) {
		switch (p_side) {
			case N::ANCHOR_LEFT:
				return N::ANCHOR_RIGHT;
			case N::ANCHOR_RIGHT:
				return N::ANCHOR_LEFT;
			case N::ANCHOR_START:
				return N::ANCHOR_END;
			case N::ANCHOR_END:
				return N::ANCHOR_START;
			case N::ANCHOR_SELF_START:
				return N::ANCHOR_SELF_END;
			case N::ANCHOR_SELF_END:
				return N::ANCHOR_SELF_START;
			default:
				return p_side;
		}
	}
	if (p_tactic == PositionTryOption::FLIP_START) {
		switch (p_side) {
			case N::ANCHOR_TOP:
				return N::ANCHOR_LEFT;
			case N::ANCHOR_LEFT:
				return N::ANCHOR_TOP;
			case N::ANCHOR_BOTTOM:
				return N::ANCHOR_RIGHT;
			case N::ANCHOR_RIGHT:
				return N::ANCHOR_BOTTOM;
			case N::ANCHOR_SIZE_WIDTH:
				return N::ANCHOR_SIZE_HEIGHT;
			case N::ANCHOR_SIZE_HEIGHT:
				return N::ANCHOR_SIZE_WIDTH;
			case N::ANCHOR_SIZE_BLOCK:
				return N::ANCHOR_SIZE_INLINE;
			case N::ANCHOR_SIZE_INLINE:
				return N::ANCHOR_SIZE_BLOCK;
			case N::ANCHOR_SIZE_SELF_BLOCK:
				return N::ANCHOR_SIZE_SELF_INLINE;
			case N::ANCHOR_SIZE_SELF_INLINE:
				return N::ANCHOR_SIZE_SELF_BLOCK;
			default:
				return p_side;
		}
	}
	return p_side;
}

Ref<CalcNode> flip_calc(const CalcNode *p_node, int p_tactic, bool p_vertical_property) {
	Ref<CalcNode> n;
	n.instantiate();
	n->op = p_node->op;
	n->px = p_node->px;
	n->pct = p_node->pct;
	n->scale = p_node->scale;
	n->anchor_name = p_node->anchor_name;
	n->anchor_has_name = p_node->anchor_has_name;
	n->anchor_side = p_node->anchor_side;
	n->anchor_percent = p_node->anchor_percent;
	if (p_node->op == CalcNode::OP_ANCHOR) {
		n->anchor_side = flipped_side(p_node->anchor_side, p_tactic, p_vertical_property);
		if (p_node->anchor_side == CalcNode::ANCHOR_PERCENT && ((p_tactic == PositionTryOption::FLIP_BLOCK && p_vertical_property) || (p_tactic == PositionTryOption::FLIP_INLINE && !p_vertical_property))) {
			n->anchor_percent = 100.0f - p_node->anchor_percent;
		}
	} else if (p_node->op == CalcNode::OP_ANCHOR_SIZE) {
		n->anchor_side = flipped_side(p_node->anchor_side, p_tactic, p_vertical_property);
	}
	for (const Ref<CalcNode> &a : p_node->args) {
		n->args.push_back(flip_calc(a.ptr(), p_tactic, p_vertical_property));
	}
	return n;
}

Length flip_length(const Length &p_length, int p_tactic, bool p_vertical_property) {
	if (p_length.calc.is_null()) {
		return p_length;
	}
	const CalcNode *node = Object::cast_to<CalcNode>(p_length.calc.ptr());
	if (!node || !node->uses_anchor()) {
		return p_length;
	}
	Length l = p_length;
	l.calc = flip_calc(node, p_tactic, p_vertical_property);
	return l;
}

AlignValue mirror_align(AlignValue p_value) {
	switch (p_value.value) {
		case ALIGN_START:
			p_value.value = ALIGN_END;
			break;
		case ALIGN_END:
			p_value.value = ALIGN_START;
			break;
		case ALIGN_FLEX_START:
			p_value.value = ALIGN_FLEX_END;
			break;
		case ALIGN_FLEX_END:
			p_value.value = ALIGN_FLEX_START;
			break;
		case ALIGN_SELF_START:
			p_value.value = ALIGN_SELF_END;
			break;
		case ALIGN_SELF_END:
			p_value.value = ALIGN_SELF_START;
			break;
		case ALIGN_LEFT:
			p_value.value = ALIGN_RIGHT;
			break;
		case ALIGN_RIGHT:
			p_value.value = ALIGN_LEFT;
			break;
		default:
			break;
	}
	return p_value;
}

void flip_style(ComputedStyle &s, int p_tactic) {
	const ComputedStyle old = s;
	if (p_tactic == PositionTryOption::FLIP_BLOCK) {
		s.inset[0] = flip_length(old.inset[2], p_tactic, true);
		s.inset[2] = flip_length(old.inset[0], p_tactic, true);
		s.margin[0] = old.margin[2];
		s.margin[2] = old.margin[0];
		if (old.position_area.is_set) {
			s.position_area.y_lo = 2 - old.position_area.y_hi;
			s.position_area.y_hi = 2 - old.position_area.y_lo;
		}
		s.align_self = mirror_align(old.align_self);
		s.inset[1] = flip_length(old.inset[1], p_tactic, false);
		s.inset[3] = flip_length(old.inset[3], p_tactic, false);
	} else if (p_tactic == PositionTryOption::FLIP_INLINE) {
		s.inset[1] = flip_length(old.inset[3], p_tactic, false);
		s.inset[3] = flip_length(old.inset[1], p_tactic, false);
		s.margin[1] = old.margin[3];
		s.margin[3] = old.margin[1];
		if (old.position_area.is_set) {
			s.position_area.x_lo = 2 - old.position_area.x_hi;
			s.position_area.x_hi = 2 - old.position_area.x_lo;
		}
		s.justify_self = mirror_align(old.justify_self);
		s.inset[0] = flip_length(old.inset[0], p_tactic, true);
		s.inset[2] = flip_length(old.inset[2], p_tactic, true);
	} else if (p_tactic == PositionTryOption::FLIP_START) {
		// Across the diagonal: top and left trade places, so do bottom and right, and the sizes and alignments follow.
		s.inset[0] = flip_length(old.inset[3], p_tactic, false);
		s.inset[3] = flip_length(old.inset[0], p_tactic, true);
		s.inset[2] = flip_length(old.inset[1], p_tactic, false);
		s.inset[1] = flip_length(old.inset[2], p_tactic, true);
		s.margin[0] = old.margin[3];
		s.margin[3] = old.margin[0];
		s.margin[2] = old.margin[1];
		s.margin[1] = old.margin[2];
		s.width = flip_length(old.height, p_tactic, true);
		s.height = flip_length(old.width, p_tactic, false);
		s.min_width = flip_length(old.min_height, p_tactic, true);
		s.min_height = flip_length(old.min_width, p_tactic, false);
		s.max_width = flip_length(old.max_height, p_tactic, true);
		s.max_height = flip_length(old.max_width, p_tactic, false);
		if (old.position_area.is_set) {
			s.position_area.x_lo = old.position_area.y_lo;
			s.position_area.x_hi = old.position_area.y_hi;
			s.position_area.y_lo = old.position_area.x_lo;
			s.position_area.y_hi = old.position_area.x_hi;
		}
		s.align_self = old.justify_self;
		s.justify_self = old.align_self;
	}
}

bool allowed_in_position_try(CssProp p_prop) {
	return (p_prop >= CSS_PROP_TOP && p_prop <= CSS_PROP_LEFT) || p_prop == CSS_PROP_WIDTH || p_prop == CSS_PROP_HEIGHT || p_prop == CSS_PROP_MIN_WIDTH || p_prop == CSS_PROP_MIN_HEIGHT || p_prop == CSS_PROP_MAX_WIDTH || p_prop == CSS_PROP_MAX_HEIGHT || (p_prop >= CSS_PROP_MARGIN_TOP && p_prop <= CSS_PROP_MARGIN_LEFT) || p_prop == CSS_PROP_ALIGN_SELF || p_prop == CSS_PROP_JUSTIFY_SELF || p_prop == CSS_PROP_POSITION_ANCHOR || p_prop == CSS_PROP_POSITION_AREA;
}

// The style of a box with one position-try option applied to its own: a @position-try rule's declarations, then the tactics, or
// the option's position-area.
bool make_option_style(const StyleResult &p_styles, const ComputedStyle &p_base, const PositionTryOption &p_option, const Vector2 &p_viewport, ComputedStyle &r_out) {
	r_out = p_base;
	if (p_option.area.is_set) {
		r_out.position_area = p_option.area;
		return true;
	}
	if (!p_option.name.is_empty()) {
		const CssRule *rule = nullptr;
		if (p_styles.position_try_rules) {
			const HashMap<StringName, const CssRule *>::ConstIterator it = p_styles.position_try_rules->find(p_option.name);
			if (it) {
				rule = it->value;
			}
		}
		if (!rule) {
			return false; // a name that is no @position-try rule is skipped
		}
		StyleContext ctx;
		ctx.style = &r_out;
		ctx.font_basis = &p_base;
		ctx.viewport_w = p_viewport.x;
		ctx.viewport_h = p_viewport.y;
		ctx.rtl = p_base.direction == DIRECTION_RTL;
		for (const CssDeclaration &d : rule->declarations) {
			const CssProp prop = css_property_from_name(d.name);
			if (prop == CSS_PROP_INVALID) {
				continue;
			}
			if (css_is_shorthand(prop)) {
				Vector<LonghandValue> longhands;
				if (css_expand_shorthand(prop, d.value, ctx, longhands)) {
					for (const LonghandValue &lv : longhands) {
						const CssProp phys = css_logical_to_physical(lv.prop, ctx.rtl);
						if (allowed_in_position_try(phys)) {
							css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), ctx);
						}
					}
				}
			} else if (allowed_in_position_try(css_logical_to_physical(prop, ctx.rtl))) {
				css_apply_longhand(prop, d.value.ptr(), d.value.size(), ctx);
			}
		}
	}
	for (int i = 0; i < p_option.tactic_count; i++) {
		flip_style(r_out, p_option.tactics[i]);
	}
	return true;
}

void refresh_anchor_flag(ComputedStyle &r_style) {
	auto uses = [](const Length &l) { return l.calc.is_valid() && Object::cast_to<CalcNode>(l.calc.ptr())->uses_anchor(); };
	bool any = uses(r_style.width) || uses(r_style.height) || uses(r_style.min_width) || uses(r_style.min_height) || uses(r_style.max_width) || uses(r_style.max_height);
	for (int i = 0; i < 4 && !any; i++) {
		any = uses(r_style.inset[i]) || uses(r_style.margin[i]);
	}
	r_style.uses_anchor_functions = any;
}

} // namespace

bool FlowCtx::anchored_ready(BoxId p_anchor) {
	// The waiting box the anchor is (or is inside) lays out first: an anchor's place depends on it.
	for (BoxId a = p_anchor; a != INVALID_BOX; a = b(a).parent) {
		const HashMap<BoxId, uint8_t>::Iterator it = tree.anchored_state.find(a);
		if (!it) {
			continue;
		}
		if (it->value == 2) {
			return false; // cycle: the anchor needs a box that is waiting for it
		}
		if (it->value == 1) {
			layout_anchored_box(a);
			const HashMap<BoxId, uint8_t>::Iterator done = tree.anchored_state.find(a);
			if (!done || done->value != 3) {
				return false;
			}
		}
	}
	return true;
}

namespace {

struct TrialResult {
	bool fits = true;
	Rect2 margin_box;
	Rect2 avail;
	bool failed = false;
};

} // namespace

void FlowCtx::layout_anchored_box(BoxId p_box) {
	tree.anchored_state[p_box] = 2;
	const bool saved_trial = tree.anchor_trial;
	LocalVector<BoxId> saved_deferred;
	for (BoxId d : tree.anchor_trial_deferred) {
		saved_deferred.push_back(d);
	}
	tree.anchor_trial = true;
	tree.anchor_trial_deferred.clear();

	Box &bx = b(p_box);
	const ComputedStyle *base = bx.style;
	{
		// A re-placement (scroll) starts from the style the box had before a fallback replaced it, not from the fallback's.
		const HashMap<BoxId, const ComputedStyle *>::Iterator bs = tree.anchored_base.find(p_box);
		if (bs) {
			base = bs->value;
		} else {
			tree.anchored_base[p_box] = base;
		}
	}
	// The static position the flow left the box at; a later placement (scroll) starts from the same one.
	Vector2 static_position = bx.border_rect.position;
	{
		const HashMap<BoxId, Vector2>::Iterator sp = tree.anchored_static.find(p_box);
		if (sp) {
			static_position = sp->value;
		} else {
			tree.anchored_static[p_box] = static_position;
		}
	}
	const BoxId cb_id = bx.containing_block != INVALID_BOX ? bx.containing_block : 0;
	const Rect2 cbr = positioned_cb_rect(cb_id);
	const Vector2 viewport(tree.viewport_width, tree.viewport_height);

	auto trial = [&](const ComputedStyle *p_style) {
		b(p_box).style = p_style;
		b(p_box).border_rect.position = static_position; // the static position the flow left it at
		tree.anchor_trial_deferred.clear();
		layout_one_positioned(p_box, cbr);
		apply_relative_offsets(p_box);
		TrialResult r;
		const Box &nb = b(p_box);
		r.margin_box = Rect2(nb.border_rect.position.x - nb.margin.left, nb.border_rect.position.y - nb.margin.top, nb.border_rect.size.x + nb.margin.left + nb.margin.right, nb.border_rect.size.y + nb.margin.top + nb.margin.bottom);
		r.avail = tree.anchor_last_avail;
		r.failed = tree.anchor_last_failed;
		const float eps = 0.02f;
		r.fits = r.margin_box.position.x >= r.avail.position.x - eps && r.margin_box.position.y >= r.avail.position.y - eps && r.margin_box.position.x + r.margin_box.size.x <= r.avail.position.x + r.avail.size.x + eps && r.margin_box.position.y + r.margin_box.size.y <= r.avail.position.y + r.avail.size.y + eps;
		return r;
	};

	TrialResult result = trial(base);
	const ComputedStyle *chosen = base;
	const PositionTryOption *chosen_source = nullptr;
	if (!result.fits && !base->position_try_fallbacks.is_empty()) {
		// The options, as styles; position-try-order may rank them by the room they leave.
		LocalVector<ComputedStyle *> options;
		LocalVector<const PositionTryOption *> sources; // the fallback each option is made from (null: the base)
		LocalVector<TrialResult> results;
		options.push_back(nullptr); // the base
		sources.push_back(nullptr);
		results.push_back(result);
		const bool ranked = base->position_try_order != 0;
		for (const PositionTryOption &opt : base->position_try_fallbacks) {
			ComputedStyle *s = memnew(ComputedStyle);
			if (!make_option_style(styles, *base, opt, viewport, *s)) {
				memdelete(s);
				continue;
			}
			refresh_anchor_flag(*s);
			options.push_back(s);
			sources.push_back(&opt);
			results.push_back(trial(s));
			if (!ranked && results[results.size() - 1].fits) {
				break;
			}
		}
		LocalVector<int> order;
		for (uint32_t i = 0; i < options.size(); i++) {
			order.push_back(i);
		}
		if (ranked) {
			auto room = [&](int p_i) {
				const Rect2 &a = results[p_i].avail;
				switch (base->position_try_order) {
					case 1:
					case 4:
						return a.size.x;
					default:
						return a.size.y;
				}
			};
			for (uint32_t i = 1; i < order.size(); i++) { // a stable insertion sort, the most room first
				const int key = order[i];
				int j = (int)i - 1;
				while (j >= 0 && room(order[j]) < room(key)) {
					order[j + 1] = order[j];
					j--;
				}
				order[j + 1] = key;
			}
		}
		int pick = -1;
		for (uint32_t i = 0; i < order.size(); i++) {
			if (results[order[i]].fits) {
				pick = order[i];
				break;
			}
		}
		if (pick < 0) {
			pick = ranked ? order[0] : 0; // none fits: the first of the order, which is the base when they are not ranked
		}
		if (pick > 0) {
			ComputedStyle *keep = options[pick];
			tree.anonymous_styles.push_back(keep); // owned by the tree from here
			options[pick] = nullptr;
			chosen = keep;
			chosen_source = sources[pick];
		}
		for (ComputedStyle *s : options) {
			if (s) {
				memdelete(s);
			}
		}
		// The last layout may have been another option's: lay the chosen one out last.
		result = trial(chosen);
	}

	// position-visibility.
	Box &fb = b(p_box);
	bool hidden = false;
	const uint8_t vis = chosen->position_visibility;
	if (vis & ComputedStyle::POSITION_VISIBILITY_NO_OVERFLOW) {
		hidden = hidden || !result.fits;
	}
	if (vis & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VALID) {
		hidden = hidden || result.failed;
	}
	if (vis & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VISIBLE) {
		hidden = hidden || anchor_clipped(p_box, chosen);
	}
	fb.position_hidden = hidden;
	{
		// Where the box ended up, for @container anchored(): the fallback in use and the side of the anchor it is on.
		LayoutTree::AnchorPlacement placement;
		placement.fallback_used = chosen_source != nullptr;
		if (chosen_source) {
			placement.fallback = *chosen_source;
		}
		AnchorSession session(*this, p_box, cbr, chosen->uses_anchor_positioning());
		placement.side = session.active ? session.side_of(fb.border_rect) : (uint8_t)ANCHOR_SIDE_NONE;
		tree.anchor_placement[p_box] = placement;
	}

	// The boxes this layout met wait their turn.
	LocalVector<BoxId> met;
	for (BoxId d : tree.anchor_trial_deferred) {
		met.push_back(d);
	}
	tree.anchor_trial = saved_trial;
	tree.anchor_trial_deferred.clear();
	for (BoxId d : saved_deferred) {
		tree.anchor_trial_deferred.push_back(d);
	}
	tree.anchored_state[p_box] = 3;
	for (BoxId m : met) {
		if (saved_trial) {
			tree.anchor_trial_deferred.push_back(m);
			continue;
		}
		uint8_t &state = tree.anchored_state[m];
		if (state == 2 || state == 1) {
			continue; // being laid out, or already waiting
		}
		state = 1;
		tree.anchored.push_back(m);
		tree.has_anchored = true;
	}
}

// position-visibility: anchors-visible hides the box while its anchor is clipped away by an ancestor's overflow (at no scroll;
// layout places boxes where they sit before the scroll offset moves them).
bool FlowCtx::anchor_clipped(BoxId p_box, const ComputedStyle *p_style) {
	if (p_style->position_anchor_none) {
		return false;
	}
	BoxId anchor = INVALID_BOX;
	if (!p_style->position_anchor.is_empty()) {
		const LocalVector<BoxId> *list = tree.anchor_index.getptr(p_style->position_anchor);
		if (list && !list->is_empty()) {
			anchor = (*list)[list->size() - 1];
			for (BoxId c : *list) {
				if (c < p_box) {
					anchor = c;
				}
			}
		}
	} else if (b(p_box).node != INVALID_NODE) {
		const NodeId implicit = dom.get_implicit_anchor(b(p_box).node);
		if (implicit != INVALID_NODE) {
			const HashMap<NodeId, BoxId>::Iterator it = tree.node_to_box.find(implicit);
			if (it) {
				anchor = it->value;
			}
		}
	}
	if (anchor == INVALID_BOX) {
		return false;
	}
	// The anchor as it is drawn inside each clip: shifted by the scroll of the containers from it up to and including that clip.
	const Rect2 drawn = b(anchor).border_rect;
	Vector2 shift;
	for (BoxId a = b(anchor).parent; a != INVALID_BOX; a = b(a).parent) {
		const Box &ab = b(a);
		if (!ab.style || ab.type == BOX_INLINE || ab.type == BOX_TEXT || a == 0) {
			continue;
		}
		// A box the positioned one is inside of clips it too: no reason to hide it for that.
		bool contains_positioned = false;
		for (BoxId q = p_box; q != INVALID_BOX; q = b(q).parent) {
			if (q == a) {
				contains_positioned = true;
				break;
			}
		}
		if (contains_positioned) {
			break;
		}
		if (ab.style->is_scroll_container()) {
			shift += ab.scroll_position();
		}
		if (ab.style->overflow_x != OVERFLOW_VISIBLE || ab.style->overflow_y != OVERFLOW_VISIBLE) {
			const Rect2 seen = Rect2(drawn.position - shift, drawn.size).intersection(ab.padding_rect());
			if (drawn.has_area() ? !seen.has_area() : false) {
				return true;
			}
			if (!drawn.has_area() && !ab.padding_rect().has_point(drawn.position - shift)) {
				return true;
			}
		}
	}
	return false;
}

void FlowCtx::layout_anchored() {
	if (tree.anchored.is_empty()) {
		return;
	}
	tree.anchor_index.clear();
	for (uint32_t i = 1; i < tree.boxes.size(); i++) {
		const Box &bx = tree.boxes[i];
		if (!bx.style || bx.type == BOX_TEXT || bx.style->anchor_names.is_empty()) {
			continue;
		}
		for (const StringName &n : bx.style->anchor_names) {
			tree.anchor_index[n].push_back(i);
		}
	}
	while (tree.anchored_next < tree.anchored.size()) {
		const BoxId id = tree.anchored[tree.anchored_next++];
		const HashMap<BoxId, uint8_t>::Iterator it = tree.anchored_state.find(id);
		if (it && it->value == 1) {
			layout_anchored_box(id);
		}
	}
}

} // namespace HtmlUI

namespace HtmlUI {

void LayoutEngine::reposition_anchored(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree) {
	if (r_tree.anchored.is_empty()) {
		return;
	}
	attach(r_tree, p_dom, p_styles);
	FlowCtx ctx(*this);
	// Every box that waited, once each and in the order they first did, waits again; their layouts add the nested ones back.
	LocalVector<BoxId> order;
	HashSet<BoxId> seen;
	for (BoxId id : r_tree.anchored) {
		if (!seen.has(id)) {
			seen.insert(id);
			order.push_back(id);
		}
	}
	r_tree.anchored.clear();
	r_tree.anchored_next = 0;
	for (BoxId id : order) {
		r_tree.anchored_state[id] = 1;
		r_tree.anchored.push_back(id);
	}
	ctx.layout_anchored();
}

} // namespace HtmlUI
