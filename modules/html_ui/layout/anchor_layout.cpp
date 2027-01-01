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

// The style whose writing mode and direction the containing block of a box has: its own, or the root element's for the initial containing
// block. Physical, not the one a frame shows it with.
static const ComputedStyle *containing_block_style(FlowCtx &p_ctx, BoxId p_box, const ComputedStyle *p_fallback) {
	BoxId cb_id = p_ctx.b(p_box).containing_block != INVALID_BOX ? p_ctx.b(p_box).containing_block : 0;
	if (cb_id == 0) {
		const BoxId root = p_ctx.tree.root();
		cb_id = root != INVALID_BOX ? root : 0;
	}
	const Box &cbx = p_ctx.b(cb_id);
	const ComputedStyle *s = cbx.pstyle ? cbx.pstyle : cbx.style;
	return s ? s : p_fallback;
}

WritingDir WritingDir::of(const ComputedStyle *p_style) {
	WritingDir w;
	const bool rtl = p_style->direction == DIRECTION_RTL;
	switch (p_style->writing_mode) {
		case WRITING_MODE_VERTICAL_RL:
		case WRITING_MODE_SIDEWAYS_RL:
			w.vertical = true;
			w.block_start_hi = true;
			w.inline_start_hi = rtl;
			break;
		case WRITING_MODE_VERTICAL_LR:
			w.vertical = true;
			w.inline_start_hi = rtl;
			break;
		case WRITING_MODE_SIDEWAYS_LR:
			w.vertical = true;
			w.inline_start_hi = !rtl; // sideways-lr runs its lines upwards
			break;
		default:
			w.inline_start_hi = rtl;
			break;
	}
	return w;
}

void AnchorSession::resolve_area(const PositionArea &p_area, const WritingDir &p_cb, const WritingDir &p_self, uint8_t r_cells[4]) {
	const WritingDir &w = p_area.kind == PositionArea::SELF_BLOCK_INLINE ? p_self : p_cb;
	auto mirrored = [](uint8_t &r_lo, uint8_t &r_hi) {
		const uint8_t lo = r_lo;
		r_lo = 2 - r_hi;
		r_hi = 2 - lo;
	};
	uint8_t a_lo = p_area.x_lo, a_hi = p_area.x_hi, b_lo = p_area.y_lo, b_hi = p_area.y_hi;
	if (p_area.kind == PositionArea::PHYSICAL) {
		if (p_area.x_start_based && w.start_is_hi(true)) {
			mirrored(a_lo, a_hi);
		}
		if (p_area.y_start_based && w.start_is_hi(false)) {
			mirrored(b_lo, b_hi);
		}
		r_cells[0] = a_lo;
		r_cells[1] = a_hi;
		r_cells[2] = b_lo;
		r_cells[3] = b_hi;
		return;
	}
	// Block first, inline second, both counted from their start.
	if (w.block_start_hi) {
		mirrored(a_lo, a_hi);
	}
	if (w.inline_start_hi) {
		mirrored(b_lo, b_hi);
	}
	if (w.vertical) { // the block axis is the horizontal one
		r_cells[0] = a_lo;
		r_cells[1] = a_hi;
		r_cells[2] = b_lo;
		r_cells[3] = b_hi;
	} else {
		r_cells[0] = b_lo;
		r_cells[1] = b_hi;
		r_cells[2] = a_lo;
		r_cells[3] = a_hi;
	}
}

void AnchorSession::to_logical(const uint8_t p_cells[4], const WritingDir &p_cb, PositionArea &r_area) {
	uint8_t block_lo = p_cb.vertical ? p_cells[0] : p_cells[2], block_hi = p_cb.vertical ? p_cells[1] : p_cells[3];
	uint8_t inline_lo = p_cb.vertical ? p_cells[2] : p_cells[0], inline_hi = p_cb.vertical ? p_cells[3] : p_cells[1];
	auto mirrored = [](uint8_t &r_lo, uint8_t &r_hi) {
		const uint8_t lo = r_lo;
		r_lo = 2 - r_hi;
		r_hi = 2 - lo;
	};
	if (p_cb.block_start_hi) {
		mirrored(block_lo, block_hi);
	}
	if (p_cb.inline_start_hi) {
		mirrored(inline_lo, inline_hi);
	}
	r_area.kind = PositionArea::BLOCK_INLINE;
	r_area.x_start_based = r_area.y_start_based = true;
	r_area.x_lo = block_lo;
	r_area.x_hi = block_hi;
	r_area.y_lo = inline_lo;
	r_area.y_hi = inline_hi;
}

const AlignValue &AnchorSession::align_value(bool p_x) const {
	return p_x == !cbw.vertical ? style->justify_self : style->align_self;
}

AnchorSession::AnchorSession(FlowCtx &p_ctx, BoxId p_box, const Rect2 &p_cb, bool p_active) :
		ctx(p_ctx), box(p_box), style(p_ctx.b(p_box).style), cb(p_cb), imcb(p_cb), active(p_active) {
	if (!active) {
		return;
	}
	{
		cbw = WritingDir::of(containing_block_style(ctx, box, style));
		selfw = WritingDir::of(style);
		BoxId cb_id = ctx.b(box).containing_block != INVALID_BOX ? ctx.b(box).containing_block : 0;
		const Box &cb_box = ctx.b(cb_id);
		cb_scrolls = cb_id == 0 || cb_id == ctx.tree.root() || (cb_box.style && cb_box.style->is_scroll_container());
	}
	anchor_box = default_anchor_box();
	anchor_valid = anchor_box != INVALID_BOX && ctx.anchored_ready(anchor_box);
	fn_anchor_valid = anchor_valid && (style->scroll_anchor().position_anchor_auto || !style->scroll_anchor().position_anchor.is_empty() || ctx.b(box).pseudo != PSEUDO_ELEMENT_NONE);
	if (style->scroll_anchor().position_area.is_set && anchor_valid) {
		const Rect2 ar = visual_rect(anchor_box);
		const PositionArea &pa = style->scroll_anchor().position_area;
		// The 3x3 grid the containing block and the anchor make: the anchor's edges, kept inside the containing block.
		const float x0 = cb.position.x, x3 = cb.position.x + cb.size.x;
		const float x1 = CLAMP(ar.position.x, x0, x3), x2 = CLAMP(ar.position.x + ar.size.x, x1, x3);
		const float y0 = cb.position.y, y3 = cb.position.y + cb.size.y;
		const float y1 = CLAMP(ar.position.y, y0, y3), y2 = CLAMP(ar.position.y + ar.size.y, y1, y3);
		const float xs[4] = { x0, x1, x2, x3 };
		const float ys[4] = { y0, y1, y2, y3 };
		resolve_area(pa, cbw, selfw, cell);
		imcb = Rect2(xs[cell[0]], ys[cell[2]], xs[cell[1] + 1] - xs[cell[0]], ys[cell[3] + 1] - ys[cell[2]]);
		const float xu[4] = { x0, (float)ar.position.x, (float)(ar.position.x + ar.size.x), x3 };
		const float yu[4] = { y0, (float)ar.position.y, (float)(ar.position.y + ar.size.y), y3 };
		area_excess_lo[0] = xu[cell[0]] - xs[cell[0]];
		area_excess_hi[0] = xu[cell[1] + 1] - xs[cell[1] + 1];
		area_excess_lo[1] = yu[cell[2]] - ys[cell[2]];
		area_excess_hi[1] = yu[cell[3] + 1] - ys[cell[3] + 1];
		area_active = true;
		used.push_back(anchor_box);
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
	return ctx.lookup_anchor(box, p_name);
}

BoxId AnchorSession::default_anchor_box() const {
	if (style->scroll_anchor().position_anchor_none) {
		return INVALID_BOX;
	}
	if (!style->scroll_anchor().position_anchor.is_empty()) {
		return find_anchor(style->scroll_anchor().position_anchor);
	}
	const Box &bx = ctx.b(box);
	if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE) {
		const NodeId implicit = ctx.dom.get_implicit_anchor(bx.node);
		if (implicit != INVALID_NODE) {
			const NodeBoxMap::ConstIterator it = ctx.tree.node_to_box.find(implicit);
			if (it) {
				return it->value;
			}
		}
	}
	// An engine extension (Chrome cannot do it): a ::before or ::after that names no anchor of its own is positioned against its
	// originating box's, so a tooltip's tail can aim at the item with anchor(center), whichever fallback placed the tooltip.
	if (bx.pseudo != PSEUDO_ELEMENT_NONE && bx.parent != INVALID_BOX) {
		const Box &origin = ctx.b(bx.parent);
		if (origin.style && !origin.style->scroll_anchor().position_anchor_none) {
			if (!origin.style->scroll_anchor().position_anchor.is_empty()) {
				return ctx.lookup_anchor(bx.parent, origin.style->scroll_anchor().position_anchor); // as the originating box sees it: the tail itself sits inside it
			}
			if (origin.node != INVALID_NODE && origin.pseudo == PSEUDO_ELEMENT_NONE) {
				const NodeId implicit = ctx.dom.get_implicit_anchor(origin.node);
				if (implicit != INVALID_NODE) {
					const NodeBoxMap::ConstIterator it = ctx.tree.node_to_box.find(implicit);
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
	const bool fixed = style->position == POSITION_FIXED || ctx.b(box).top_layer;
	const Rect2 r = ctx.anchor_visual_rect(box, p_anchor, fixed);
	if (ctx.tree.ar().deps) {
		bool seen = false;
		for (const LayoutTree::AnchorMemoDep &d : *ctx.tree.ar().deps) {
			seen = seen || d.anchor == p_anchor;
		}
		if (!seen) {
			LayoutTree::AnchorMemoDep dep;
			dep.anchor = p_anchor;
			dep.rect = r;
			ctx.tree.ar().deps->push_back(dep);
		}
	}
	return r;
}

// The anchor as it is drawn, for the box p_box (see AnchorSession::visual_rect()). The boxes of the positioned box's own chain are marked once, so
// the walk up the anchor's chain meets the first of them in one step each (it used to walk the box's chain for every box of the anchor's).
Rect2 FlowCtx::anchor_visual_rect(BoxId p_box, BoxId p_anchor, bool p_fixed) {
	Rect2 r = b(p_anchor).border_rect;
	Vector2 shift;
	if (tree.ar().marks.size() < tree.boxes.size()) {
		tree.ar().marks.resize(tree.boxes.size());
		for (uint32_t i = 0; i < tree.ar().marks.size(); i++) {
			tree.ar().marks[i] = 0;
		}
	}
	const uint32_t stamp = ++tree.ar().mark_stamp;
	for (BoxId q = p_box; q != INVALID_BOX; q = b(q).parent) {
		tree.ar().marks[q] = stamp;
	}
	for (BoxId a = b(p_anchor).parent; a != INVALID_BOX && a != 0; a = b(a).parent) {
		if (tree.ar().marks[a] == stamp) {
			break; // the box scrolls with the anchor from here up
		}
		const Box &ab = b(a);
		if (ab.style && ab.style->is_scroll_container()) {
			shift += ab.scroll_position();
		}
	}
	if (p_fixed) {
		shift += b(0).scroll_position();
	}
	r.position -= shift;
	return r;
}

void AnchorSession::side_of(const Rect2 &p_box, uint8_t &r_side, uint8_t &r_corner) const {
	r_corner = ANCHOR_CORNER_NONE;
	if (!anchor_valid) {
		r_side = ANCHOR_SIDE_NONE;
		return;
	}
	const Rect2 a = visual_rect(anchor_box);
	const float eps = 0.05f;
	// The gap to the anchor on each axis, when the box is clear of it on that axis (a box in the anchor's row has no vertical gap).
	const bool above = p_box.position.y + p_box.size.y <= a.position.y + eps;
	const bool below = !above && p_box.position.y >= a.position.y + a.size.y - eps;
	const bool left = p_box.position.x + p_box.size.x <= a.position.x + eps;
	const bool right = !left && p_box.position.x >= a.position.x + a.size.x - eps;
	const float gap_y = above ? a.position.y - (p_box.position.y + p_box.size.y) : (below ? p_box.position.y - (a.position.y + a.size.y) : 0.0f);
	const float gap_x = left ? a.position.x - (p_box.position.x + p_box.size.x) : (right ? p_box.position.x - (a.position.x + a.size.x) : 0.0f);
	const bool vertical = above || below;
	const bool horizontal = left || right;
	if (!vertical && !horizontal) {
		r_side = ANCHOR_SIDE_OVERLAP;
		return;
	}
	if (vertical && horizontal) {
		// Diagonal: the corner names the pair, the side is the nearer edge, the vertical one on a tie.
		r_corner = above ? (left ? ANCHOR_CORNER_TOP_LEFT : ANCHOR_CORNER_TOP_RIGHT) : (left ? ANCHOR_CORNER_BOTTOM_LEFT : ANCHOR_CORNER_BOTTOM_RIGHT);
		if (gap_x + eps < gap_y) {
			r_side = left ? ANCHOR_SIDE_LEFT : ANCHOR_SIDE_RIGHT;
		} else {
			r_side = above ? ANCHOR_SIDE_TOP : ANCHOR_SIDE_BOTTOM;
		}
		return;
	}
	if (vertical) {
		r_side = above ? ANCHOR_SIDE_TOP : ANCHOR_SIDE_BOTTOM;
		return;
	}
	r_side = left ? ANCHOR_SIDE_LEFT : ANCHOR_SIDE_RIGHT;
}

uint8_t AnchorSession::pack_writing(const WritingDir &p_w) {
	return (p_w.vertical ? ANCHOR_WRITING_VERTICAL : 0) | (p_w.block_start_hi ? ANCHOR_WRITING_BLOCK_START_HI : 0) | (p_w.inline_start_hi ? ANCHOR_WRITING_INLINE_START_HI : 0);
}

bool AnchorSession::anchor_rect(const StringName &p_name, bool p_has_name, Rect2 &r_rect, BoxId *r_box) {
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
	if (r_box) {
		*r_box = a;
	}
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
	BoxId used_box = INVALID_BOX;
	if (!anchor_rect(p_name, p_has_name, ar, &used_box)) {
		return false;
	}
	if (!used.has(used_box)) {
		used.push_back(used_box); // position-visibility: anchors-visible looks at the anchors the insets name
	}
	const bool horizontal = cur_inset == 1 || cur_inset == 3;
	const float lo = horizontal ? ar.position.x : ar.position.y;
	const float hi = lo + (horizontal ? ar.size.x : ar.size.y);
	float c = 0.0f;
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
			c = cbw.start_is_hi(horizontal) ? hi : lo;
			break;
		case CalcNode::ANCHOR_END:
			c = cbw.start_is_hi(horizontal) ? lo : hi;
			break;
		case CalcNode::ANCHOR_SELF_START:
			c = selfw.start_is_hi(horizontal) ? hi : lo;
			break;
		case CalcNode::ANCHOR_SELF_END:
			c = selfw.start_is_hi(horizontal) ? lo : hi;
			break;
		case CalcNode::ANCHOR_CENTER:
			c = (lo + hi) * 0.5f;
			break;
		case CalcNode::ANCHOR_PERCENT: // from the start of the axis, in the containing block's writing mode
			c = cbw.start_is_hi(horizontal) ? hi - (hi - lo) * p_percent / 100.0f : lo + (hi - lo) * p_percent / 100.0f;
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
			r_value = ar.size.x;
			return true;
		case CalcNode::ANCHOR_SIZE_HEIGHT:
			r_value = ar.size.y;
			return true;
		case CalcNode::ANCHOR_SIZE_INLINE:
			r_value = cbw.vertical ? ar.size.y : ar.size.x;
			return true;
		case CalcNode::ANCHOR_SIZE_BLOCK:
			r_value = cbw.vertical ? ar.size.x : ar.size.y;
			return true;
		case CalcNode::ANCHOR_SIZE_SELF_INLINE:
			r_value = selfw.vertical ? ar.size.y : ar.size.x;
			return true;
		case CalcNode::ANCHOR_SIZE_SELF_BLOCK:
			r_value = selfw.vertical ? ar.size.x : ar.size.y;
			return true;
		default:
			return false;
	}
}

AnchorSession::Align AnchorSession::alignment(bool p_x) const {
	const AlignValue &v = align_value(p_x);
	switch (v.value) {
		case ALIGN_STRETCH:
			return ALIGN_MODE_STRETCH;
		case ALIGN_START:
		case ALIGN_FLEX_START:
		case ALIGN_BASELINE:
		case ALIGN_LAST_BASELINE:
			return cbw.start_is_hi(p_x) ? ALIGN_MODE_END : ALIGN_MODE_START;
		case ALIGN_SELF_START:
			return selfw.start_is_hi(p_x) ? ALIGN_MODE_END : ALIGN_MODE_START;
		case ALIGN_END:
		case ALIGN_FLEX_END:
			return cbw.start_is_hi(p_x) ? ALIGN_MODE_START : ALIGN_MODE_END;
		case ALIGN_SELF_END:
			return selfw.start_is_hi(p_x) ? ALIGN_MODE_START : ALIGN_MODE_END;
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
	const int lo = p_x ? cell[0] : cell[2], hi = p_x ? cell[1] : cell[3];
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
	// A cell whose anchor reaches past the containing block's edge is placed by the anchor's own edge, not the clamped one.
	const float range_lo = p_lo_auto ? (area_active ? area_excess_lo[p_x ? 0 : 1] : 0.0f) : p_inset_lo;
	const float range_hi = cb_size - (p_hi_auto ? -(area_active ? area_excess_hi[p_x ? 0 : 1] : 0.0f) : p_inset_hi);
	const float outer = p_size + p_margin_lo + p_margin_hi;
	const AlignValue &av = align_value(p_x);
	// A `normal` alignment with exactly one inset set is no alignment in Chrome: the box sits at that inset, however far it overflows.
	// Without an area the same holds for every alignment but anchor-center: a box with one auto inset has no area to align in.
	const bool normal_align = av.value == ALIGN_NORMAL || av.value == ALIGN_AUTO;
	if (p_lo_auto != p_hi_auto && (area_active ? normal_align : p_align != ALIGN_MODE_ANCHOR_CENTER)) {
		return snap_lu(p_lo_auto ? range_hi - p_margin_hi - p_size : range_lo + p_margin_lo);
	}
	const bool fits = outer <= range_hi - range_lo;
	float pos = 0.0f;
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
			if (!av.unsafe && fits) {
				pos = CLAMP(pos, range_lo + p_margin_lo, range_hi - p_margin_hi - p_size);
			}
			break;
		}
		default:
			pos = range_lo + p_margin_lo;
			break;
	}
	if (av.unsafe) {
		return snap_lu(pos); // where the alignment says, whatever it overflows
	}
	if (av.safe) {
		// An explicit `safe` is safe against the cell: what does not fit in it starts at its start.
		return snap_lu(!fits ? range_lo + p_margin_lo : pos);
	}
	// The default is unsafe against the cell, but the box is kept inside the containing block (Chrome 159): shifted back by what it
	// overflows, its start winning when it is bigger than the block.
	float cb_lo = p_x ? cb.position.x - imcb.position.x : cb.position.y - imcb.position.y;
	float cb_hi = cb_lo + (p_x ? cb.size.x : cb.size.y);
	if (cb_scrolls) {
		// A scroll container can be scrolled to what overflows it on the side its content grows towards (right and bottom in a
		// left-to-right horizontal mode), so only the other side is kept.
		if (cbw.start_is_hi(p_x)) {
			cb_lo = -Math::INF;
		} else {
			cb_hi = Math::INF;
		}
	}
	// A cell with no room (the anchor reaches or passes the containing block's edge on the side the box goes) leaves the box where the
	// cell is: the block's edge is taken to be at the cell's edge when that is farther out, so the box hangs flush with the anchor.
	if (area_active) {
		cb_hi = MAX(cb_hi, range_lo);
		cb_lo = MIN(cb_lo, range_hi);
	}
	pos = MAX(cb_lo + p_margin_lo, MIN(pos, cb_hi - p_margin_hi - p_size));
	return snap_lu(pos);
}

// ---------------------------------------------------------------------------------------------------------------------
// Finding an anchor

// The nearest box from p_box up (p_box itself first) whose anchor-scope covers the name; INVALID_BOX when none does.
BoxId FlowCtx::anchor_scope_of(BoxId p_box, const StringName &p_name) {
	for (BoxId a = p_box; a != INVALID_BOX; a = b(a).parent) {
		const ComputedStyle *as = b(a).style;
		if (as && (as->scroll_anchor().anchor_scope_all || !as->scroll_anchor().anchor_scope_names.is_empty()) && as->scopes_anchor_name(p_name)) {
			return a;
		}
	}
	return INVALID_BOX;
}

// The anchor a positioned box finds under a name (CSS Anchor Positioning 1, 2.2 "acceptable anchor element"): a box with the name that is
// not the box or inside it, that is inside the box's containing block, that is not absolutely positioned after the box in tree order
// (its own place may depend on this one), and that sits in the same anchor-scope; of those, the last in tree order, which is what Chrome
// picks whether it comes before or after the box.
BoxId FlowCtx::lookup_anchor(BoxId p_box, const StringName &p_name) {
	const LocalVector<BoxId> *list = tree.anchor_index.getptr(p_name);
	if (!list) {
		return INVALID_BOX;
	}
	// What a box finds under a name is the same until the index is made again (the answer reads where the boxes are in the tree, not
	// where they are drawn): kept, so the same lookup of a placement and the next one walks the chains once.
	if (tree.anchor_part(4) && tree.ar().index_epoch == tree.anchor_epoch) {
		HashMap<BoxId, BoxId> &known = tree.ar().lookups[p_name];
		const HashMap<BoxId, BoxId>::Iterator hit = known.find(p_box);
		if (hit) {
			return hit->value;
		}
		const BoxId found = lookup_anchor_uncached(p_box, p_name, *list);
		known[p_box] = found;
		return found;
	}
	return lookup_anchor_uncached(p_box, p_name, *list);
}

BoxId FlowCtx::lookup_anchor_uncached(BoxId p_box, const StringName &p_name, const LocalVector<BoxId> &p_list) {
	const LocalVector<BoxId> *list = &p_list;
	const BoxId scope = anchor_scope_of(p_box, p_name);
	const BoxId cb = b(p_box).containing_block != INVALID_BOX ? b(p_box).containing_block : 0;
	BoxId best = INVALID_BOX;
	for (BoxId c : *list) {
		if (c == p_box) {
			continue;
		}
		const Box &cbx = b(c);
		if (cbx.style && (cbx.style->position == POSITION_ABSOLUTE || cbx.style->position == POSITION_FIXED) && c > p_box) {
			continue;
		}
		bool inside = false; // an anchor cannot be inside the box that is positioned against it
		bool in_cb = cb == 0; // and has to be inside the containing block (the viewport holds everything)
		for (BoxId a = cbx.parent; a != INVALID_BOX; a = b(a).parent) {
			if (a == p_box) {
				inside = true;
				break;
			}
			if (a == cb) {
				in_cb = true;
			}
		}
		if (inside || !in_cb) {
			continue;
		}
		if (anchor_scope_of(c, p_name) != scope) {
			continue;
		}
		best = c;
	}
	return best;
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

// What a try tactic does, in physical terms: flip-block and flip-inline mirror one axis (the vertical one when the block axis is, or the
// inline axis is, vertical), flip-start swaps block-start with inline-start (and the ends). Chrome 159 reads two writing modes for it:
// the box's own one picks the insets and margins that trade places, the containing block's picks the anchor() and anchor-size()
// keywords that are mirrored, the position-area cells (a self-* area uses the box's own again) and the alignment. Where the two modes
// agree, which is nearly always, there is no difference.
struct FlipCtx {
	int tactic = 0;
	bool mirror_vertical = true; // flip-block, flip-inline: the axis that is mirrored is the vertical one (the keywords' and the area's)
	// The axes of the keywords' mirroring over every flip-block and flip-inline of the option (a combination mirrors the keywords of both
	// axes in the containing block's mode, whichever inset the tactic moved).
	bool keywords_vertical = true;
	bool keywords_horizontal = false;
	uint8_t side_map[4] = { 0, 1, 2, 3 }; // flip-start: where each physical side (top, right, bottom, left) goes (the keywords')
	bool prop_mirror_vertical = true; // the same two, for the insets and margins
	uint8_t prop_side_map[4] = { 0, 1, 2, 3 };
	// flip-start together with another tactic (Blink's canonical transform, applied in one go): the keywords' new sides over the whole
	// transform in the containing block's mode, whether the horizontal and the vertical properties' start and end swap, and flip-start.
	bool combined = false;
	uint8_t combined_map[4] = { 0, 1, 2, 3 };
	bool combined_flip_h = false;
	bool combined_flip_v = false;
};

// The sides flip-start trades for a writing mode: block-start with inline-start, and the ends (top, right, bottom, left).
void flip_start_map(const WritingDir &p_w, uint8_t r_map[4]) {
	const int bs = !p_w.vertical ? 0 : (p_w.block_start_hi ? 1 : 3);
	const int is = !p_w.vertical ? (p_w.inline_start_hi ? 1 : 3) : (p_w.inline_start_hi ? 2 : 0);
	for (int k = 0; k < 4; k++) {
		r_map[k] = k;
	}
	r_map[bs] = is;
	r_map[is] = bs;
	r_map[(bs + 2) % 4] = (is + 2) % 4;
	r_map[(is + 2) % 4] = (bs + 2) % 4;
}

// The side and size keywords of an anchor() or anchor-size() after a flip tactic (CSS Anchor Positioning 1, 5.2.1).
uint8_t flipped_side(uint8_t p_side, const FlipCtx &p_flip, bool p_vertical_property) {
	using N = CalcNode;
	if (p_flip.combined) {
		static const uint8_t sides[4] = { N::ANCHOR_TOP, N::ANCHOR_RIGHT, N::ANCHOR_BOTTOM, N::ANCHOR_LEFT };
		const bool swap_ends = p_vertical_property ? p_flip.combined_flip_v : p_flip.combined_flip_h;
		switch (p_side) {
			case N::ANCHOR_TOP:
				return sides[p_flip.combined_map[0]];
			case N::ANCHOR_RIGHT:
				return sides[p_flip.combined_map[1]];
			case N::ANCHOR_BOTTOM:
				return sides[p_flip.combined_map[2]];
			case N::ANCHOR_LEFT:
				return sides[p_flip.combined_map[3]];
			case N::ANCHOR_START:
				return swap_ends ? uint8_t(N::ANCHOR_END) : p_side;
			case N::ANCHOR_END:
				return swap_ends ? uint8_t(N::ANCHOR_START) : p_side;
			case N::ANCHOR_SELF_START:
				return swap_ends ? uint8_t(N::ANCHOR_SELF_END) : p_side;
			case N::ANCHOR_SELF_END:
				return swap_ends ? uint8_t(N::ANCHOR_SELF_START) : p_side;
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
	if (p_flip.tactic == PositionTryOption::FLIP_BLOCK || p_flip.tactic == PositionTryOption::FLIP_INLINE) {
		if (!(p_vertical_property ? p_flip.keywords_vertical : p_flip.keywords_horizontal)) {
			return p_side; // the other axis keeps its sides
		}
		switch (p_side) {
			case N::ANCHOR_TOP:
				return N::ANCHOR_BOTTOM;
			case N::ANCHOR_BOTTOM:
				return N::ANCHOR_TOP;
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
	if (p_flip.tactic == PositionTryOption::FLIP_START) {
		auto physical = [&](int p_index) {
			static const uint8_t sides[4] = { N::ANCHOR_TOP, N::ANCHOR_RIGHT, N::ANCHOR_BOTTOM, N::ANCHOR_LEFT };
			return sides[p_flip.side_map[p_index]];
		};
		switch (p_side) {
			case N::ANCHOR_TOP:
				return physical(0);
			case N::ANCHOR_RIGHT:
				return physical(1);
			case N::ANCHOR_BOTTOM:
				return physical(2);
			case N::ANCHOR_LEFT:
				return physical(3);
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

Ref<CalcNode> flip_calc(const CalcNode *p_node, const FlipCtx &p_flip, bool p_vertical_property) {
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
		n->anchor_side = flipped_side(p_node->anchor_side, p_flip, p_vertical_property);
		if (p_node->anchor_side == CalcNode::ANCHOR_PERCENT && p_flip.combined && (p_vertical_property ? p_flip.combined_flip_v : p_flip.combined_flip_h)) {
			n->anchor_percent = 100.0f - p_node->anchor_percent;
		} else if (p_node->anchor_side == CalcNode::ANCHOR_PERCENT && !p_flip.combined && p_flip.tactic != PositionTryOption::FLIP_START && (p_vertical_property ? p_flip.keywords_vertical : p_flip.keywords_horizontal)) {
			n->anchor_percent = 100.0f - p_node->anchor_percent;
		}
	} else if (p_node->op == CalcNode::OP_ANCHOR_SIZE) {
		n->anchor_side = flipped_side(p_node->anchor_side, p_flip, p_vertical_property);
	}
	for (const Ref<CalcNode> &a : p_node->args) {
		n->args.push_back(flip_calc(a.ptr(), p_flip, p_vertical_property));
	}
	return n;
}

Length flip_length(const Length &p_length, const FlipCtx &p_flip, bool p_vertical_property) {
	if (p_length.calc.is_null()) {
		return p_length;
	}
	const CalcNode *node = Object::cast_to<CalcNode>(p_length.calc.ptr());
	if (!node || !node->uses_anchor()) {
		return p_length;
	}
	Length l = p_length;
	l.calc = flip_calc(node, p_flip, p_vertical_property);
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

// p_keyword_axes: bit 0 the vertical and bit 1 the horizontal axis the option's flip-block and flip-inline mirror in the containing block's mode.
void flip_style(ComputedStyle &s, int p_tactic, const WritingDir &p_cb, const WritingDir &p_self, int p_keyword_axes) {
	const ComputedStyle old = s;
	FlipCtx fc;
	fc.tactic = p_tactic;
	uint8_t cells[4] = {};
	if (old.scroll_anchor().position_area.is_set) {
		AnchorSession::resolve_area(old.scroll_anchor().position_area, p_cb, p_self, cells);
	}
	const bool self_area = old.scroll_anchor().position_area.is_set && old.scroll_anchor().position_area.kind == PositionArea::SELF_BLOCK_INLINE;
	if (p_tactic == PositionTryOption::FLIP_BLOCK || p_tactic == PositionTryOption::FLIP_INLINE) {
		// The block axis is the vertical one in a horizontal writing mode, the horizontal one in a vertical mode.
		const bool block = p_tactic == PositionTryOption::FLIP_BLOCK;
		fc.mirror_vertical = block == !p_cb.vertical;
		fc.prop_mirror_vertical = block == !p_self.vertical;
		fc.keywords_vertical = (p_keyword_axes & 1) != 0;
		fc.keywords_horizontal = (p_keyword_axes & 2) != 0;
		const int lo = fc.prop_mirror_vertical ? 0 : 3, hi = fc.prop_mirror_vertical ? 2 : 1; // top and bottom, or left and right
		s.inset[lo] = flip_length(old.inset[hi], fc, fc.prop_mirror_vertical);
		s.inset[hi] = flip_length(old.inset[lo], fc, fc.prop_mirror_vertical);
		s.margin[lo] = old.margin[hi];
		s.margin[hi] = old.margin[lo];
		// The insets of the other axis stay as they are, their anchor() sides too.
		if (old.scroll_anchor().position_area.is_set) {
			uint8_t *c = (self_area ? fc.prop_mirror_vertical : fc.mirror_vertical) ? cells + 2 : cells;
			const uint8_t c_lo = c[0];
			c[0] = 2 - c[1];
			c[1] = 2 - c_lo;
		}
		// justify-self runs along the inline axis, align-self along the block axis.
		const bool mirrored_is_inline = (p_tactic == PositionTryOption::FLIP_INLINE);
		if (mirrored_is_inline) {
			s.justify_self = mirror_align(old.justify_self);
		} else {
			s.align_self = mirror_align(old.align_self);
		}
	} else if (p_tactic == PositionTryOption::FLIP_START) {
		// Block-start and inline-start trade places, so do the ends: across a diagonal, the sizes and alignments follow.
		flip_start_map(p_cb, fc.side_map);
		flip_start_map(p_self, fc.prop_side_map);
		for (int k = 0; k < 4; k++) {
			s.inset[k] = flip_length(old.inset[fc.prop_side_map[k]], fc, fc.prop_side_map[k] % 2 == 0);
			s.margin[k] = old.margin[fc.prop_side_map[k]];
		}
		s.width = flip_length(old.height, fc, true);
		s.height = flip_length(old.width, fc, false);
		s.min_width = flip_length(old.min_height, fc, true);
		s.min_height = flip_length(old.min_width, fc, false);
		s.max_width = flip_length(old.max_height, fc, true);
		s.max_height = flip_length(old.max_width, fc, false);
		if (old.scroll_anchor().position_area.is_set) {
			PositionArea logical;
			AnchorSession::to_logical(cells, self_area ? p_self : p_cb, logical);
			logical.kind = self_area ? PositionArea::SELF_BLOCK_INLINE : PositionArea::BLOCK_INLINE;
			const uint8_t block_lo = logical.x_lo, block_hi = logical.x_hi;
			logical.x_lo = logical.y_lo; // the block cells become the inline ones and the other way
			logical.x_hi = logical.y_hi;
			logical.y_lo = block_lo;
			logical.y_hi = block_hi;
			AnchorSession::resolve_area(logical, p_cb, p_self, cells);
		}
		s.align_self = old.justify_self;
		s.justify_self = old.align_self;
	}
	if (old.scroll_anchor().position_area.is_set) {
		s.scroll_anchor_mut().position_area.kind = PositionArea::PHYSICAL;
		s.scroll_anchor_mut().position_area.x_start_based = s.scroll_anchor_mut().position_area.y_start_based = false;
		s.scroll_anchor_mut().position_area.x_lo = cells[0];
		s.scroll_anchor_mut().position_area.x_hi = cells[1];
		s.scroll_anchor_mut().position_area.y_lo = cells[2];
		s.scroll_anchor_mut().position_area.y_hi = cells[3];
	}
}

// The physical side (top 0, right 1, bottom 2, left 3) of a logical one (inline-start 0, inline-end 1, block-start 2, block-end 3).
int logical_to_side(const WritingDir &p_w, int p_slot) {
	const int is = !p_w.vertical ? (p_w.inline_start_hi ? 1 : 3) : (p_w.inline_start_hi ? 2 : 0);
	const int bs = !p_w.vertical ? (p_w.block_start_hi ? 2 : 0) : (p_w.block_start_hi ? 1 : 3);
	switch (p_slot) {
		case 0:
			return is;
		case 1:
			return (is + 2) % 4;
		case 2:
			return bs;
		default:
			return (bs + 2) % 4;
	}
}

// Blink's TryTacticTransform::Transform(): flip-start swaps block with inline sides, then flip-block and flip-inline swap the ends.
void transform_slots(bool p_block, bool p_inline, bool p_start, int r_slots[4]) {
	if (p_start) {
		SWAP(r_slots[2], r_slots[0]);
		SWAP(r_slots[3], r_slots[1]);
	}
	if (p_block) {
		SWAP(r_slots[2], r_slots[3]);
	}
	if (p_inline) {
		SWAP(r_slots[0], r_slots[1]);
	}
}

// flip-start with flip-block and/or flip-inline, the way Blink does it (try_value_flips.cc, try_tactic_transform.h): the insets, margins and
// sizes are reverted from the properties the inverse transform names, resolved in the box's own writing mode, and the sides of the anchor()
// and anchor-size() in them are transformed in the containing block's.
void flip_style_combined(ComputedStyle &s, const ComputedStyle &old, bool p_block, bool p_inline, const WritingDir &p_cb, const WritingDir &p_self) {
	FlipCtx fc;
	fc.combined = true;
	{
		int slots[4] = { 0, 1, 2, 3 };
		transform_slots(p_block, p_inline, true, slots);
		for (int slot = 0; slot < 4; slot++) {
			// The keyword at the side of a logical slot becomes the one the transform moved there.
			fc.combined_map[logical_to_side(p_cb, slot)] = logical_to_side(p_cb, slots[slot]);
		}
	}
	fc.combined_flip_h = !p_cb.vertical ? p_inline : p_block;
	fc.combined_flip_v = !p_cb.vertical ? p_block : p_inline;
	// flip-block and flip-inline inverse as flip-start's: block-start is inline-start's, and the other way.
	const bool rev_block = p_inline;
	const bool rev_inline = p_block;
	int revert[4] = { 0, 1, 2, 3 };
	transform_slots(rev_block, rev_inline, true, revert);
	for (int slot = 0; slot < 4; slot++) {
		const int to = logical_to_side(p_self, slot);
		const int from = logical_to_side(p_self, revert[slot]);
		s.inset[to] = flip_length(old.inset[from], fc, from % 2 == 0);
		s.margin[to] = old.margin[from];
	}
	s.width = flip_length(old.height, fc, true);
	s.height = flip_length(old.width, fc, false);
	s.min_width = flip_length(old.min_height, fc, true);
	s.min_height = flip_length(old.min_width, fc, false);
	s.max_width = flip_length(old.max_height, fc, true);
	s.max_height = flip_length(old.max_width, fc, false);
}

bool allowed_in_position_try(CssProp p_prop) {
	return (p_prop >= CSS_PROP_TOP && p_prop <= CSS_PROP_LEFT) || p_prop == CSS_PROP_WIDTH || p_prop == CSS_PROP_HEIGHT || p_prop == CSS_PROP_MIN_WIDTH || p_prop == CSS_PROP_MIN_HEIGHT || p_prop == CSS_PROP_MAX_WIDTH || p_prop == CSS_PROP_MAX_HEIGHT || (p_prop >= CSS_PROP_MARGIN_TOP && p_prop <= CSS_PROP_MARGIN_LEFT) || p_prop == CSS_PROP_ALIGN_SELF || p_prop == CSS_PROP_JUSTIFY_SELF || p_prop == CSS_PROP_POSITION_ANCHOR || p_prop == CSS_PROP_POSITION_AREA;
}

// The style of a box with one position-try option applied to its own: a @position-try rule's declarations, then the tactics, or
// the option's position-area.
bool make_option_style(const StyleResult &p_styles, const ComputedStyle &p_base, const PositionTryOption &p_option, const Vector2 &p_viewport, const WritingDir &p_cb_writing, ComputedStyle &r_out) {
	r_out = p_base;
	if (p_option.area.is_set) {
		r_out.set_rare(&scroll_anchor_record::position_area, p_option.area);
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
	// Blink reduces the tactics to a canonical order, block, inline, then start (try_tactic_transform.h): a flip after a flip-start
	// acts on the other axis, since the sides have traded places, so `start block` is `inline start` and `inline start block` is `start`.
	int tactics[3];
	int tactic_count = 0;
	{
		bool flip_block = false, flip_inline = false, flip_start = false;
		for (int i = 0; i < p_option.tactic_count; i++) {
			switch (p_option.tactics[i]) {
				case PositionTryOption::FLIP_BLOCK:
					(flip_start ? flip_inline : flip_block) = !(flip_start ? flip_inline : flip_block);
					break;
				case PositionTryOption::FLIP_INLINE:
					(flip_start ? flip_block : flip_inline) = !(flip_start ? flip_block : flip_inline);
					break;
				case PositionTryOption::FLIP_START:
					flip_start = !flip_start;
					break;
				default:
					break;
			}
		}
		if (flip_block) {
			tactics[tactic_count++] = PositionTryOption::FLIP_BLOCK;
		}
		if (flip_inline) {
			tactics[tactic_count++] = PositionTryOption::FLIP_INLINE;
		}
		if (flip_start) {
			tactics[tactic_count++] = PositionTryOption::FLIP_START;
		}
	}
	int keyword_axes = 0;
	for (int i = 0; i < tactic_count; i++) {
		if (tactics[i] == PositionTryOption::FLIP_BLOCK || tactics[i] == PositionTryOption::FLIP_INLINE) {
			const bool block = tactics[i] == PositionTryOption::FLIP_BLOCK;
			keyword_axes ^= (block == !p_cb_writing.vertical) ? 1 : 2;
		}
	}
	const ComputedStyle before = r_out;
	for (int i = 0; i < tactic_count; i++) {
		flip_style(r_out, tactics[i], p_cb_writing, WritingDir::of(&r_out), keyword_axes);
	}
	if (tactic_count > 1 && tactics[tactic_count - 1] == PositionTryOption::FLIP_START) {
		bool has_block = false, has_inline = false;
		for (int i = 0; i < tactic_count - 1; i++) {
			has_block = has_block || tactics[i] == PositionTryOption::FLIP_BLOCK;
			has_inline = has_inline || tactics[i] == PositionTryOption::FLIP_INLINE;
		}
		flip_style_combined(r_out, before, has_block, has_inline, p_cb_writing, WritingDir::of(&r_out));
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
	LocalVector<BoxId> refs; // the anchors the box was positioned by
};

} // namespace

// Whether a re-placement of the anchored box would put it where it is: its last placement was made in this layout, and the style it
// started from, its static position, its containing block, the viewport and every anchor it read are what that placement saw. (What it
// read goes through AnchorSession::visual_rect(), which notes it; position-visibility: anchors-visible reads the clips of the anchors'
// ancestors too, and such a box is never kept.)
bool FlowCtx::anchor_memo_holds(BoxId p_box) {
	if (!tree.anchor_part(1) || tree.has_flows || tree.has_sticky) {
		return false;
	}
	const HashMap<BoxId, LayoutTree::AnchorMemo>::Iterator it = tree.ar().memo.find(p_box);
	if (!it || it->value.epoch != tree.anchor_epoch) {
		tree.ar().miss[0]++;
		return false;
	}
	const Box &bx = b(p_box);
	const HashMap<BoxId, const ComputedStyle *>::Iterator bs = tree.anchored_base.find(p_box);
	const ComputedStyle *base = bs ? bs->value : bx.style;
	const HashMap<BoxId, Vector2>::Iterator sp = tree.anchored_static.find(p_box);
	if (!base || !sp || base != it->value.base || sp->value != it->value.static_position) {
		tree.ar().miss[(base && sp && base != it->value.base) ? 1 : 2]++;
		return false;
	}
	const BoxId cb_id = bx.containing_block != INVALID_BOX ? bx.containing_block : 0;
	if (Vector2(tree.viewport_width, tree.viewport_height) != it->value.viewport || positioned_cb_rect_for(p_box, cb_id) != it->value.cbr) {
		tree.ar().miss[Vector2(tree.viewport_width, tree.viewport_height) != it->value.viewport ? 3 : 4]++;
		return false;
	}
	LocalVector<LayoutTree::AnchorMemoDep> deps; // (a copy: an anchor that waits is laid out first, and that writes to the table)
	deps.resize(it->value.deps.size());
	for (uint32_t i = 0; i < deps.size(); i++) {
		deps[i] = it->value.deps[i];
	}
	const bool fixed = base->position == POSITION_FIXED || bx.top_layer;
	for (const LayoutTree::AnchorMemoDep &d : deps) {
		if (d.anchor >= tree.boxes.size() || !anchored_ready(d.anchor)) {
			tree.ar().miss[5]++;
			return false;
		}
		if (anchor_visual_rect(p_box, d.anchor, fixed) != d.rect || anchor_clipped(p_box, d.anchor) != d.clipped) {
			tree.ar().miss[6]++;
			return false;
		}
	}
	const HashMap<BoxId, LayoutTree::AnchorMemo>::Iterator again = tree.ar().memo.find(p_box);
	return again && again->value.epoch == tree.anchor_epoch; // (it is still the placement that was looked at)
}

void FlowCtx::layout_anchored_box(BoxId p_box) {
	if (tree.ar().reposition && anchor_memo_holds(p_box)) {
		// A re-placement (a scroll) of a box whose containing block, anchors and viewport are where its last placement read them: it
		// would come out as it is. Nothing is laid out and nothing is damaged.
		tree.anchored_state[p_box] = 3;
		tree.ar().skips++;
		return;
	}
	tree.ar().placements++;
	if (tree.ar().reposition) {
		tree.ar().replaced.push_back(p_box);
	}
	LocalVector<LayoutTree::AnchorMemoDep> deps; // the anchors this placement reads (the ones of a box it waits for are its own)
	LocalVector<LayoutTree::AnchorMemoDep> *saved_deps = tree.ar().deps;
	tree.ar().deps = &deps;
	const uint8_t was_frame = seat_in_page_frame(p_box);
	if (was_frame != FRAME_H && !tree.anchored_static.has(p_box) && !b(p_box).has_static_area) {
		// The flow met the box in a vertical containing block: its static position is the corner where the flow would start the box
		// (a vertical-rl block starts at the right, sideways-lr lines start at the bottom, right-to-left lines at the end of the column).
		Box &sb = b(p_box);
		const BoxId cbx = sb.containing_block != INVALID_BOX ? sb.containing_block : 0;
		const ComputedStyle *cbs = b(cbx).pstyle ? b(cbx).pstyle : b(cbx).style;
		const bool inline_rtl = cbs && cbs->direction == DIRECTION_RTL;
		sb.rare_mut().static_corner_x = was_frame == FRAME_RL ? 2 : 0;
		sb.rare_mut().static_corner_y = (was_frame == FRAME_SLR) != inline_rtl ? 2 : 0;
	}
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
	const Rect2 cbr = positioned_cb_rect_for(p_box, cb_id);
	const Vector2 viewport(tree.viewport_width, tree.viewport_height);
	const WritingDir cb_writing = WritingDir::of(containing_block_style(*this, p_box, base));

	const ComputedStyle *last_trial_style = nullptr;
	TrialResult last_trial_result; // (what the last layout of an option said: the box stands as that layout left it)
	auto trial = [&](const ComputedStyle *p_style) {
		tree.ar().trials++;
		last_trial_style = p_style;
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
		r.refs = tree.anchor_last_refs;
		const float eps = 0.02f;
		r.fits = r.margin_box.position.x >= r.avail.position.x - eps && r.margin_box.position.y >= r.avail.position.y - eps && r.margin_box.position.x + r.margin_box.size.x <= r.avail.position.x + r.avail.size.x + eps && r.margin_box.position.y + r.margin_box.size.y <= r.avail.position.y + r.avail.size.y + eps;
		last_trial_result = r;
		return r;
	};

	TrialResult result = trial(base);
	const ComputedStyle *chosen = base;
	const PositionTryOption *chosen_source = nullptr;
	if (!result.fits && !base->scroll_anchor().position_try_fallbacks.is_empty()) {
		// The options, as styles; position-try-order may rank them by the room they leave.
		LocalVector<const ComputedStyle *> options;
		LocalVector<const PositionTryOption *> sources; // the fallback each option is made from (null: the base)
		LocalVector<TrialResult> results;
		options.push_back(base);
		sources.push_back(nullptr);
		results.push_back(result);
		const bool ranked = base->scroll_anchor().position_try_order != 0;
		// A box that is placed again keeps its options' styles (made once for a layout, written in place when a layout asks again), so
		// nothing is made or kept for each placement. With the reuse off, every placement makes them and keeps the one it picks.
		LayoutTree::AnchorOptions *cache = nullptr;
		LocalVector<ComputedStyle *> made; // (reuse off) the options this placement made
		if (tree.anchor_part(2)) {
			cache = &tree.ar().options[p_box];
			const uint8_t writing = AnchorSession::pack_writing(cb_writing);
			if (cache->epoch != tree.anchor_epoch || cache->base != base || cache->viewport != viewport || cache->writing != writing) {
				for (ComputedStyle *old : cache->by_fallback) {
					if (old) {
						cache->spare.push_back(old);
					}
				}
				cache->by_fallback.clear();
				cache->epoch = tree.anchor_epoch;
				cache->base = base;
				cache->viewport = viewport;
				cache->writing = writing;
			}
		}
		uint32_t tried = 0;
		for (const PositionTryOption &opt : base->scroll_anchor().position_try_fallbacks) {
			ComputedStyle *s = nullptr;
			if (cache && tried < cache->by_fallback.size()) {
				s = cache->by_fallback[tried]; // made before, for this layout (null: it could not be)
			} else {
				if (cache && !cache->spare.is_empty()) {
					s = cache->spare[cache->spare.size() - 1];
					cache->spare.resize(cache->spare.size() - 1);
				} else {
					s = memnew(ComputedStyle);
					if (cache) {
						tree.anonymous_styles.push_back(s); // owned by the tree from here
					}
				}
				if (make_option_style(styles, *base, opt, viewport, cb_writing, *s)) {
					refresh_anchor_flag(*s);
					if (!cache) {
						made.push_back(s);
					}
				} else {
					if (cache) {
						cache->spare.push_back(s);
					} else {
						memdelete(s);
					}
					s = nullptr;
				}
				if (cache) {
					cache->by_fallback.push_back(s);
				}
			}
			tried++;
			if (!s) {
				continue;
			}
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
				switch (base->scroll_anchor().position_try_order) {
					case 1:
						return a.size.x;
					case 2:
						return a.size.y;
					case 3: // most-block-size: the block axis of the containing block
						return cb_writing.vertical ? a.size.x : a.size.y;
					default: // most-inline-size
						return cb_writing.vertical ? a.size.y : a.size.x;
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
			chosen = options[pick];
			chosen_source = sources[pick];
		}
		for (uint32_t i = 0; i < made.size(); i++) {
			if (made[i] == chosen) {
				tree.anonymous_styles.push_back(made[i]); // owned by the tree from here (one more for every placement)
			} else {
				memdelete(made[i]);
			}
		}
		// The last layout may have been another option's: lay the chosen one out last (when the last one was it, the box stands as it is).
		if (!tree.anchor_part(16) || last_trial_style != chosen) {
			result = trial(chosen);
		} else {
			result = last_trial_result;
		}
	}

	// position-visibility.
	Box &fb = b(p_box);
	bool hidden = false;
	const uint8_t vis = chosen->scroll_anchor().position_visibility;
	if (vis & ComputedStyle::POSITION_VISIBILITY_NO_OVERFLOW) {
		hidden = hidden || !result.fits;
	}
	if (vis & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VALID) {
		hidden = hidden || result.failed;
	}
	if (vis & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VISIBLE) {
		// Chrome hides the box when every anchor it is positioned by is out of sight (one that is in view keeps it, and so does a box that
		// only names a default anchor or reads anchor-size()).
		bool all_clipped = !result.refs.is_empty();
		for (BoxId ref : result.refs) {
			all_clipped = all_clipped && anchor_clipped(p_box, ref);
		}
		hidden = hidden || all_clipped;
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
		if (session.active) {
			session.side_of(fb.border_rect, placement.side, placement.corner);
		} else {
			placement.side = ANCHOR_SIDE_NONE;
		}
		placement.writing = AnchorSession::pack_writing(WritingDir::of(chosen));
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
	tree.ar().deps = saved_deps;
	if (tree.anchor_part(1) && !tree.has_flows && !tree.has_sticky) {
		// What this placement read, for the next one: the box stands again while all of it is as it is now (anchor_memo_holds()). The
		// anchors it is positioned by are in it too, and whether each was clipped away (position-visibility: anchors-visible).
		const bool fixed_box = base->position == POSITION_FIXED || b(p_box).top_layer;
		for (BoxId ref : result.refs) {
			bool known = false;
			for (const LayoutTree::AnchorMemoDep &d : deps) {
				known = known || d.anchor == ref;
			}
			if (!known && ref < tree.boxes.size()) {
				LayoutTree::AnchorMemoDep d;
				d.anchor = ref;
				d.rect = anchor_visual_rect(p_box, ref, fixed_box);
				deps.push_back(d);
			}
		}
		for (uint32_t i = 0; i < deps.size(); i++) {
			deps[i].clipped = deps[i].anchor < tree.boxes.size() && anchor_clipped(p_box, deps[i].anchor);
		}
		LayoutTree::AnchorMemo &memo = tree.ar().memo[p_box];
		memo.epoch = tree.anchor_epoch;
		memo.cbr = cbr;
		memo.viewport = viewport;
		memo.static_position = static_position;
		memo.base = base;
		memo.deps = deps;
	} else {
		tree.ar().memo.erase(p_box);
	}
	for (BoxId m : met) {
		tree.ar().memo.erase(m); // laid out inside this box: its place is its own to make again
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

// position-visibility: anchors-visible: whether an anchor is out of sight, clipped away by an overflow of the boxes it is drawn inside
// (from its containing block chain up to the positioned box's own ancestors), counting the scroll of the containers from the anchor up
// to each clip. An anchor with no area is in sight while its point is in the clip (the edge included).
bool FlowCtx::anchor_clipped(BoxId p_box, BoxId p_anchor) {
	const Rect2 drawn = b(p_anchor).border_rect;
	Vector2 shift;
	BoxId a = p_anchor;
	while (true) {
		const Box &cur = b(a);
		const bool out_of_flow = cur.style && (cur.style->position == POSITION_ABSOLUTE || cur.style->position == POSITION_FIXED) && cur.containing_block != INVALID_BOX;
		a = out_of_flow ? cur.containing_block : cur.parent; // what clips a box is the chain of its containing blocks
		if (a == INVALID_BOX || a == 0) {
			break;
		}
		const Box &ab = b(a);
		if (!ab.style || ab.type == BOX_INLINE || ab.type == BOX_TEXT) {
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
			const Rect2 clip = ab.padding_rect();
			const Vector2 at = drawn.position - shift;
			if (drawn.has_area()) {
				if (!Rect2(at, drawn.size).intersection(clip).has_area()) {
					return true;
				}
			} else if (at.x < clip.position.x || at.y < clip.position.y || at.x > clip.position.x + clip.size.x || at.y > clip.position.y + clip.size.y) {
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
	if (!(tree.ar().reposition && tree.anchor_part(8) && tree.ar().index_epoch == tree.anchor_epoch)) {
		// The index is made once for a layout (what carries a name does not change with a scroll): a re-placement used to walk every box.
		tree.anchor_index.clear();
		tree.ar().lookups.clear();
		for (uint32_t i = 1; i < tree.boxes.size(); i++) {
			const Box &bx = tree.boxes[i];
			if (!bx.style || bx.type == BOX_TEXT || bx.style->scroll_anchor().anchor_names.is_empty()) {
				continue;
			}
			for (const StringName &n : bx.style->scroll_anchor().anchor_names) {
				tree.anchor_index[n].push_back(i);
			}
		}
		tree.ar().index_epoch = tree.anchor_epoch;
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
	// A box of a vertical flow is laid out in the frames it sits in: give the boxes theirs for the length of the pass.
	const bool framed = r_tree.has_flows && ctx.assign_frames();
	r_tree.ar().reposition = true;
	r_tree.ar().replaced.clear();
	ctx.layout_anchored();
	r_tree.ar().reposition = false;
	if (framed) {
		ctx.restore_frames();
	}
	if (r_tree.has_flows) {
		r_tree.damage.mark_full();
		return;
	}
	// Nothing else moved: an anchored box is out of the flow, and what is in it goes with it. A box that stood (its anchors, its
	// containing block and the viewport as its last placement saw them) is not damaged.
	if (!r_tree.ar().reuse_enabled) {
		for (const BoxId id : r_tree.anchored) {
			r_tree.damage.mark_subtree(id);
		}
		for (const BoxId id : order) {
			r_tree.damage.mark_subtree(id);
		}
		r_tree.damage.positioned_changed = true;
		return;
	}
	for (const BoxId id : r_tree.ar().replaced) {
		r_tree.damage.mark_subtree(id);
	}
	if (!r_tree.ar().replaced.is_empty()) {
		r_tree.damage.positioned_changed = true;
	}
}

} // namespace HtmlUI
