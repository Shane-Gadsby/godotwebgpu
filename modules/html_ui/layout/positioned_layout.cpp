/**************************************************************************/
/*  positioned_layout.cpp                                                 */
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
#include "layout_internal.h"

// Positioned layout: relative offsets (CSS 2 section 9.4.3) and absolute / fixed boxes (sections 10.3.7 and 10.6.4).
//
// - Absolutely positioned boxes are laid out when their containing block box has finished layout (layout_box() calls
//   layout_positioned_descendants()), and the ones whose containing block is the initial containing block (and every
//   fixed box not inside a transformed box) at the very end, in the final frame.
// - A box's static position is its border_rect.position as left by the formatting context that met it (the margin edge).
// - Relative offsets are applied in one pass after everything is laid out (apply_relative_offsets()), so they shift a box
//   together with its descendants without any formatting context needing to know. position: sticky is laid out as
//   static here; LayoutEngine::apply_sticky_offsets() (sticky_layout.cpp) moves it once the scroll offsets are known.

namespace HtmlUI {

namespace {

constexpr float AUTO_INSET = NAN;

float inset_value(const Length &p_len, float p_basis) {
	if (p_len.kind == Length::AUTO) {
		return AUTO_INSET;
	}
	return resolve_len(p_len, p_basis);
}

} // namespace

bool FlowCtx::in_skipped_contents(BoxId p_box) {
	for (BoxId a = b(p_box).parent; a != INVALID_BOX; a = b(a).parent) {
		if (b(a).contents_skipped && !b(a).contents_forced) {
			return true;
		}
	}
	return false;
}

void FlowCtx::layout_positioned(BoxId p_cb) {
	if (tree.has_flows && b(p_cb).rel_done) {
		return; // a box of another flow laid its positioned boxes out in its own frame when it was done (LayoutEngine::layout_cross())
	}
	LocalVector<BoxId> *list = tree.positioned_children.getptr(p_cb);
	if (!list || list->is_empty()) {
		return;
	}
	LocalVector<BoxId> ids;
	for (BoxId i : *list) {
		ids.push_back(i);
	}
	Rect2 cbr = positioned_cb_rect(p_cb);
	for (BoxId id : ids) {
		if (tree.has_skipped && in_skipped_contents(id)) {
			continue; // content-visibility: a box inside skipped contents is not laid out, whichever box contains it
		}
		if (st(id).uses_anchor_positioning()) {
			defer_anchored(id); // placed against its anchors when everything else is (anchor_layout.cpp)
			continue;
		}
		layout_one_positioned(id, p_cb == 0 && tree.layer_available && tree.in_viewport_layer(dom, id) ? tree.layer_rect : cbr);
	}
}

Rect2 FlowCtx::positioned_cb_rect_for(BoxId p_box, BoxId p_cb) {
	if (p_cb == 0 && tree.layer_available && tree.in_viewport_layer(dom, p_box)) {
		return tree.layer_rect; // a popup in the viewport layer: the viewport as the view sees it, not the view
	}
	return positioned_cb_rect(p_cb);
}

Rect2 FlowCtx::positioned_cb_rect(BoxId p_cb) {
	Rect2 cbr;
	Box &cb = b(p_cb);
	if (p_cb == 0) {
		const EdgeSizes &bars = cb.scrollbar; // the initial containing block is the viewport less the scrollbars that take room
		cbr = Rect2(bars.left, bars.top, MAX(0.0f, tree.viewport_width - bars.left - bars.right), MAX(0.0f, tree.viewport_height - bars.top - bars.bottom));
	} else if (cb.type == BOX_INLINE) {
		// The padding box of the inline box's fragments (CSS 2 section 10.1, simplified to their union).
		bool any = false;
		for (int i = 0; i < cb.inline_fragments.size(); i++) {
			Rect2 r = cb.inline_fragments[i].border_rect;
			r.position.x += cb.border.left;
			r.position.y += cb.border.top;
			r.size.x = MAX(0.0f, r.size.x - cb.border.left - cb.border.right);
			r.size.y = MAX(0.0f, r.size.y - cb.border.top - cb.border.bottom);
			cbr = any ? cbr.merge(r) : r;
			any = true;
		}
		if (!any) {
			cbr = cb.scrollport_rect();
		}
	} else if (cb.field_parts && cb.rare().field_line > 0.0f) {
		// A text field's parts sit in its text-field container: the content box, one line tall, centred in it.
		cbr = cb.content_rect();
		if (cb.rare().field_line < cbr.size.y) {
			cbr.position.y += (cbr.size.y - cb.rare().field_line) / 2.0f;
			cbr.size.y = cb.rare().field_line;
		}
	} else {
		cbr = cb.scrollport_rect();
	}
	return cbr;
}

void LayoutEngine::layout_positioned_descendants(BoxId p_containing_block) {
	FlowCtx ctx(*this);
	ctx.layout_positioned(p_containing_block);
}

void FlowCtx::layout_one_positioned(BoxId p_box, const Rect2 &p_cbr_in, bool p_from_recorded_static) {
	const ComputedStyle &s = st(p_box);
	Box &bx0 = b(p_box);
	Rect2 p_cbr = bx0.has_abspos_cb ? bx0.rare().abspos_cb : p_cbr_in; // a grid area replaces the padding box
	// Anchor positioning: while the session lives, anchor() and anchor-size() in this box's lengths resolve against its anchors.
	AnchorSession anchor_session(*this, p_box, p_cbr, s.uses_anchor_positioning());
	AnchorSession *as = anchor_session.active ? &anchor_session : nullptr;
	if (as) {
		p_cbr = as->inset_modified_cb(); // the position-area cell, or the containing block
	}
	Vector2 static_pos = p_from_recorded_static && bx0.has_abspos_static ? bx0.rare().abspos_static + (p_cbr.position - bx0.rare().abspos_static_cb) : bx0.border_rect.position;
	if (bx0.has_static_area) {
		static_pos = bx0.rare().static_area.position; // aligned within the area once the size is known, below
	} else if (bx0.parent != INVALID_BOX && (b(bx0.parent).type == BOX_FLEX || b(bx0.parent).type == BOX_GRID)) {
		const Box &par = b(bx0.parent);
		static_pos = Vector2(par.border_rect.position.x + par.border.left + par.padding.left, par.border_rect.position.y + par.border.top + par.padding.top);
	}
	bx0.has_abspos_static = true;
	bx0.rare_mut().abspos_static = static_pos;
	bx0.rare_mut().abspos_static_cb = p_cbr.position;
	const float cb_w = p_cbr.size.x;
	const float cb_h = p_cbr.size.y;
	const bool rtl = bx0.containing_block != INVALID_BOX && b(bx0.containing_block).style && b(bx0.containing_block).style->direction == DIRECTION_RTL;

	resolve_edges(p_box, cb_w);
	Box &bx = b(p_box);
	const bool replaced = bx.type == BOX_REPLACED;
	const bool border_box_sizing = s.box_sizing == BOX_SIZING_BORDER_BOX;
	const float bp_w = bx.border.left + bx.border.right + bx.padding.left + bx.padding.right;
	const float bp_h = bx.border.top + bx.border.bottom + bx.padding.top + bx.padding.bottom;
	// A specified content-box size includes the room the scrollbars take (see layout_block).
	const float bar_w = bx.scrollbar.left + bx.scrollbar.right;
	const float bar_h = bx.scrollbar.top + bx.scrollbar.bottom;

	auto inset_of = [&](int p_index, float p_basis) {
		return as ? as->inset(p_index, s.inset[p_index], p_basis) : inset_value(s.inset[p_index], p_basis);
	};
	float left = inset_of(3, cb_w);
	float right = inset_of(1, cb_w);
	float top = inset_of(0, cb_h);
	float bottom = inset_of(2, cb_h);
	// With a position-area an auto inset is the edge of the cell: the box is aligned inside it, not at its static position.
	const bool l_auto_raw = Math::is_nan(left), r_auto_raw = Math::is_nan(right), t_auto_raw = Math::is_nan(top), b_auto_raw = Math::is_nan(bottom);
	if (as && as->area_set()) {
		left = Math::is_nan(left) ? 0.0f : left;
		right = Math::is_nan(right) ? 0.0f : right;
		top = Math::is_nan(top) ? 0.0f : top;
		bottom = Math::is_nan(bottom) ? 0.0f : bottom;
	}
	const AnchorSession::Align align_x = as ? as->alignment(true) : AnchorSession::ALIGN_MODE_NORMAL;
	const AnchorSession::Align align_y = as ? as->alignment(false) : AnchorSession::ALIGN_MODE_NORMAL;
	// A box that is aligned (not stretched) in an axis is as big as its content (fit-content) when its size is auto.
	const bool shrink_x = as && as->area_set() && align_x != AnchorSession::ALIGN_MODE_STRETCH;
	const bool shrink_y = as && as->area_set() && align_y != AnchorSession::ALIGN_MODE_STRETCH;
	const bool l_auto = Math::is_nan(left), r_auto = Math::is_nan(right), t_auto = Math::is_nan(top), b_auto = Math::is_nan(bottom);
	const bool ml_auto = s.margin[3].kind == Length::AUTO, mr_auto = s.margin[1].kind == Length::AUTO;
	const bool mt_auto = s.margin[0].kind == Length::AUTO, mb_auto = s.margin[2].kind == Length::AUTO;
	float ml = ml_auto ? 0.0f : bx.margin.left;
	float mr = mr_auto ? 0.0f : bx.margin.right;
	float mt = mt_auto ? 0.0f : bx.margin.top;
	float mb = mb_auto ? 0.0f : bx.margin.bottom;

	const float static_x = static_pos.x - p_cbr.position.x;
	const float static_y = static_pos.y - p_cbr.position.y;

	// A replaced box takes its natural (or specified) size first.
	AvailableSpace sp;
	sp.width = cb_w;
	sp.height = cb_h;
	if (replaced) {
		eng.layout_box(p_box, sp, cb_w, cb_h);
		resolve_edges(p_box, cb_w);
	}
	Box &bxr = b(p_box);

	// ---- Width (CSS 2 section 10.3.7).
	float border_w = 0.0f;
	bool w_specified = false;
	if (replaced) {
		border_w = bxr.border_rect.size.x;
		w_specified = true;
	} else if (s.width.kind == Length::FIXED && !(s.width.has_percent() && cb_w < 0.0f)) {
		float v = floor_lu(s.width.resolve(cb_w)); // truncated to 1/64 px, as Blink's LayoutUnit is
		border_w = border_box_sizing ? MAX(v, bp_w) : MAX(v, bar_w) + bp_w - bar_w;
		w_specified = true;
	} else if (s.width.kind == Length::MIN_CONTENT) {
		border_w = intrinsic_border_width(p_box, INTRINSIC_MIN);
		w_specified = true;
	} else if (s.width.kind == Length::MAX_CONTENT) {
		border_w = intrinsic_border_width(p_box, INTRINSIC_MAX);
		w_specified = true;
	} else if (!l_auto && !r_auto && s.width.kind != Length::FIT_CONTENT && !shrink_x) {
		border_w = MAX(bp_w, cb_w - left - right - ml - mr);
	} else {
		float left_used = l_auto ? static_x : left;
		float right_used = r_auto ? 0.0f : right;
		if (l_auto && r_auto && bx0.rare().static_corner_x == 2) {
			left_used = 0.0f;
			right_used = cb_w - static_x;
		}
		float avail = MAX(0.0f, cb_w - left_used - right_used - ml - mr);
		const float max_content = intrinsic_border_width(p_box, INTRINSIC_MAX); // (one after the other: a measurement can lay the box out)
		const float min_content = intrinsic_border_width(p_box, INTRINSIC_MIN);
		border_w = MIN(max_content, MAX(min_content, avail));
	}
	if (!replaced) {
		border_w = eng.clamp_width(p_box, border_w, cb_w);
	}
	border_w = snap_lu(border_w);
	(void)w_specified;

	float x_border; // border box left edge relative to the containing block's padding box
	if (!l_auto && !r_auto) {
		float free_space = cb_w - left - right - border_w - ml - mr;
		if (ml_auto && mr_auto) {
			if (free_space >= 0.0f) {
				ml = floor_lu(free_space / 2.0f);
				mr = free_space - ml;
			} else if (rtl) {
				ml = free_space;
			} else {
				mr = free_space;
			}
			x_border = left + ml;
		} else if (ml_auto) {
			ml = free_space;
			x_border = left + ml;
		} else if (mr_auto) {
			mr = free_space;
			x_border = left + ml;
		} else if (rtl) {
			x_border = cb_w - right - mr - border_w;
		} else {
			x_border = left + ml;
		}
	} else if (l_auto && !r_auto) {
		x_border = cb_w - right - mr - border_w;
	} else if (!l_auto && r_auto) {
		x_border = left + ml;
	} else if (bx0.has_static_area) {
		float outer = border_w + ml + mr;
		float off = bx0.rare().static_align_x == 1 ? (bx0.rare().static_area.size.x - outer) / 2.0f : (bx0.rare().static_align_x == 2 ? bx0.rare().static_area.size.x - outer : 0.0f);
		x_border = static_x + off + ml;
	} else if (bx0.rare().static_corner_x == 2) {
		x_border = static_x - mr - border_w;
	} else {
		x_border = static_x + ml;
	}

	// ---- Height (CSS 2 section 10.6.4): lay out at the used width, then place.
	float forced_h = -1.0f;
	if (!replaced) {
		if (s.height.kind == Length::FIXED && !(s.height.has_percent() && cb_h < 0.0f)) {
			float v = floor_lu(s.height.resolve(cb_h));
			forced_h = border_box_sizing ? MAX(v, bp_h) : MAX(v, bar_h) + bp_h - bar_h;
			forced_h = eng.clamp_height(p_box, forced_h, cb_h);
		} else if (!t_auto && !b_auto && !shrink_y && s.height.kind != Length::FIT_CONTENT && s.height.kind != Length::MIN_CONTENT && s.height.kind != Length::MAX_CONTENT) {
			forced_h = eng.clamp_height(p_box, MAX(bp_h, cb_h - top - bottom - mt - mb), cb_h);
		}
		AvailableSpace lsp;
		lsp.width = cb_w;
		lsp.height = cb_h;
		lsp.forced_width = border_w;
		lsp.forced_height = forced_h;
		eng.layout_box(p_box, lsp, cb_w, cb_h);
	}
	Box &bxl = b(p_box);
	float border_h = bxl.border_rect.size.y;
	// The box's own layout may have reset its margins: restore the horizontal ones we solved, and the vertical ones.
	resolve_edges(p_box, cb_w);
	Box &bxf = b(p_box);

	float y_border = 0.0f;
	if (!t_auto && !b_auto) {
		float free_space = cb_h - top - bottom - border_h - mt - mb;
		if (mt_auto && mb_auto) {
			if (free_space >= 0.0f) {
				mt = floor_lu(free_space / 2.0f);
				mb = free_space - mt;
			} else {
				mt = 0.0f;
				mb = free_space;
			}
			y_border = top + mt;
		} else if (mt_auto) {
			mt = free_space;
			y_border = top + mt;
		} else if (mb_auto) {
			mb = free_space;
			y_border = top + mt;
		} else {
			y_border = top + mt;
		}
	} else if (t_auto && !b_auto) {
		y_border = cb_h - bottom - mb - border_h;
	} else if (!t_auto && b_auto) {
		y_border = top + mt;
	} else if (bx0.has_static_area) {
		float outer = border_h + mt + mb;
		float off = bx0.rare().static_align_y == 1 ? (bx0.rare().static_area.size.y - outer) / 2.0f : (bx0.rare().static_align_y == 2 ? bx0.rare().static_area.size.y - outer : 0.0f);
		y_border = static_y + off + mt;
	} else if (bx0.rare().static_corner_y == 2) {
		y_border = static_y - mb - border_h;
	} else {
		y_border = static_y + mt;
	}
	if (as) {
		tree.anchor_last_avail = Rect2(p_cbr.position.x + (l_auto ? 0.0f : left), p_cbr.position.y + (t_auto ? 0.0f : top), cb_w - (l_auto ? 0.0f : left) - (r_auto ? 0.0f : right), cb_h - (t_auto ? 0.0f : top) - (b_auto ? 0.0f : bottom));
		tree.anchor_last_failed = as->failed_any();
		tree.anchor_last_refs = as->used;
	}
	// Alignment of a box smaller than the space it has (position-area, anchor-center, justify-self / align-self): the auto margins
	// are 0 there, the box goes where its alignment says.
	if (as && align_x != AnchorSession::ALIGN_MODE_NORMAL && align_x != AnchorSession::ALIGN_MODE_STRETCH) {
		x_border = as->place(true, align_x, border_w, ml, mr, left, right, l_auto_raw, r_auto_raw);
	}
	if (as && align_y != AnchorSession::ALIGN_MODE_NORMAL && align_y != AnchorSession::ALIGN_MODE_STRETCH) {
		y_border = as->place(false, align_y, border_h, mt, mb, top, bottom, t_auto_raw, b_auto_raw);
	}
	bxf.margin.left = ml;
	bxf.margin.right = mr;
	bxf.margin.top = mt;
	bxf.margin.bottom = mb;
	Vector2 target(p_cbr.position.x + x_border, p_cbr.position.y + y_border);
	eng.move_box(p_box, target - bxf.border_rect.position);
}

// ---------------------------------------------------------------------------------------------------------------------

void FlowCtx::apply_relative_offsets(BoxId p_root) {
	LocalVector<BoxId> stack;
	stack.push_back(p_root);
	while (!stack.is_empty()) {
		BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		if (bx.style && bx.type != BOX_TEXT && bx.style->position == POSITION_RELATIVE && id != 0 && id != p_root) {
			// Percentages refer to the containing block: the nearest block container ancestor's content box.
			BoxId a = bx.parent;
			while (a != INVALID_BOX && b(a).type == BOX_INLINE) {
				a = b(a).parent;
			}
			Rect2 cbc = a != INVALID_BOX ? b(a).content_rect() : Rect2(0, 0, tree.viewport_width, tree.viewport_height);
			const ComputedStyle &s = *bx.style;
			float left = inset_value(s.inset[3], cbc.size.x);
			float right = inset_value(s.inset[1], cbc.size.x);
			// A percentage of an indefinite height (the containing block's height is auto) behaves as auto (CSS 2 9.3.2).
			bool cb_h_definite = a == INVALID_BOX || a == 0 || b(a).forced_height >= 0.0f;
			for (BoxId q = a; !cb_h_definite && q != INVALID_BOX && q != 0 && b(q).style;) {
				const Length &h = b(q).style->height;
				if (h.kind == Length::FIXED && h.percent == 0.0f) {
					cb_h_definite = true;
					break;
				}
				if (h.kind != Length::FIXED) {
					break;
				}
				q = b(q).parent;
				cb_h_definite = q == 0;
			}
			float top = inset_value(s.inset[0], cbc.size.y);
			float bottom = inset_value(s.inset[2], cbc.size.y);
			if (!cb_h_definite) {
				if (s.inset[0].kind == Length::FIXED && s.inset[0].percent != 0.0f) {
					top = AUTO_INSET;
				}
				if (s.inset[2].kind == Length::FIXED && s.inset[2].percent != 0.0f) {
					bottom = AUTO_INSET;
				}
			}
			bool rtl = a != INVALID_BOX && b(a).style && b(a).style->direction == DIRECTION_RTL;
			float dx = 0.0f;
			if (!Math::is_nan(left) && !(rtl && !Math::is_nan(right))) {
				dx = left;
			} else if (!Math::is_nan(right)) {
				dx = -right;
			}
			float dy = 0.0f;
			if (!Math::is_nan(top)) {
				dy = top;
			} else if (!Math::is_nan(bottom)) {
				dy = -bottom;
			}
			bx.rare_mut().rel_shift = Vector2(dx, dy);
			if (dx != 0.0f || dy != 0.0f) {
				shift_subtree(id, Vector2(dx, dy), true);
				// The blocks a split inline holds between its pieces move with it (the later pieces are visited themselves).
				const LocalVector<BoxId> *group = tree.split_groups.getptr(id);
				if (group) {
					for (BoxId m : *group) {
						if (b(m).split_primary == INVALID_BOX) {
							shift_subtree(m, Vector2(dx, dy), true);
						}
					}
				}
			}
		}
		// A subtree the incremental layout kept (Box::hit_pass) still has the offsets of its relative boxes applied: only the
		// box's own offset was lost when it was moved to its place in the flow.
		if (eng.cache_enabled && b(id).hit_pass == eng.cache_pass) {
			continue;
		}
		// A box of another flow had the offsets below it applied in its own frame when it was laid out (LayoutEngine::layout_cross()).
		if (id != p_root && bx.rel_done) {
			continue;
		}
		// Children after the parent (pre-order); push in reverse to keep tree order.
		LocalVector<BoxId> kids;
		for (BoxId c = b(id).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
}

} // namespace HtmlUI
