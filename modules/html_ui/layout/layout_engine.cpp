/**************************************************************************/
/*  layout_engine.cpp                                                     */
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

#include "../dom/html_limits.h"
#include "../style/css_values.h"
#include "layout_internal.h"
#include "layout_work_stats.h"
#include "paragraph_cache.h"
#include "transform_context.h"

// LayoutEngine: the entry point, the layout_box dispatch, intrinsic sizes and the box-model helpers shared by every
// formatting context.

namespace HtmlUI {

LayoutEngine::~LayoutEngine() {
	inline_scratch_free(inline_scratch);
}

// ---------------------------------------------------------------------------------------------------------------------
// Box helpers (the Box struct's own methods live here rather than in layout_tree.cpp so they inline into hot paths).

Rect2 Box::content_rect() const {
	return Rect2(border_rect.position.x + border.left + padding.left, border_rect.position.y + border.top + padding.top,
			MAX(0.0f, border_rect.size.x - border.left - border.right - padding.left - padding.right),
			MAX(0.0f, border_rect.size.y - border.top - border.bottom - padding.top - padding.bottom));
}

Rect2 Box::padding_rect() const {
	return Rect2(border_rect.position.x + border.left, border_rect.position.y + border.top,
			MAX(0.0f, border_rect.size.x - border.left - border.right), MAX(0.0f, border_rect.size.y - border.top - border.bottom));
}

Rect2 Box::scrollport_rect() const {
	const Rect2 pr = padding_rect();
	return Rect2(pr.position.x + scrollbar.left, pr.position.y + scrollbar.top, MAX(0.0f, pr.size.x - scrollbar.left - scrollbar.right), MAX(0.0f, pr.size.y - scrollbar.top - scrollbar.bottom));
}

Rect2 Box::margin_rect() const {
	return Rect2(border_rect.position.x - margin.left, border_rect.position.y - margin.top,
			border_rect.size.x + margin.left + margin.right, border_rect.size.y + margin.top + margin.bottom);
}

// ---------------------------------------------------------------------------------------------------------------------
// FlowCtx helpers

FontMetricsPx FlowCtx::font_metrics(const ComputedStyle &p_style) {
	return measure_font_metrics(p_style);
}

float FlowCtx::used_aspect_ratio(BoxId p_box) {
	const Box &bx = b(p_box);
	if (bx.type == BOX_REPLACED) {
		const ComputedStyle &s = *bx.style;
		if (s.aspect_ratio > 0.0f && (!s.aspect_ratio_auto || bx.intrinsic_ratio <= 0.0f)) {
			return s.aspect_ratio;
		}
		return bx.intrinsic_ratio;
	}
	return bx.style->aspect_ratio > 0.0f ? bx.style->aspect_ratio : 0.0f;
}

void FlowCtx::resolve_edges(BoxId p_box, float p_cb_width) {
	Box &bx = b(p_box);
	const ComputedStyle &s = *bx.style;
	float *m[4] = { &bx.margin.top, &bx.margin.right, &bx.margin.bottom, &bx.margin.left };
	float *p[4] = { &bx.padding.top, &bx.padding.right, &bx.padding.bottom, &bx.padding.left };
	float *bw[4] = { &bx.border.top, &bx.border.right, &bx.border.bottom, &bx.border.left };
	for (int i = 0; i < 4; i++) {
		*m[i] = s.margin[i].kind == Length::FIXED ? snap_lu(s.margin[i].resolve(p_cb_width)) : 0.0f;
		*p[i] = MAX(0.0f, snap_lu(resolve_len(s.padding[i], p_cb_width)));
		float w = s.border_width[i];
		// Chrome floors border widths to whole pixels (a visible border is at least 1px).
		*bw[i] = w > 0.0f ? (w < 1.0f ? 1.0f : Math::floor(w)) : 0.0f;
	}
	if (bx.has_border_override) {
		bx.border = bx.rare().border_override;
	}
	if (bx.mc_cut != 0) {
		// One part of a box that a column-span: all descendant splits (multicol_layout.cpp): the edges the other part has are not here.
		const uint8_t cut = bx.mc_cut;
		if (cut & 1) {
			bx.margin.top = bx.padding.top = bx.border.top = 0.0f;
		}
		if (cut & 2) {
			bx.margin.bottom = bx.padding.bottom = bx.border.bottom = 0.0f;
		}
	}
	if (s.border_collapse && (s.display == DISPLAY_TABLE || s.display == DISPLAY_INLINE_TABLE)) {
		bx.padding = EdgeSizes(); // CSS 2.1 17.6.2: the padding of a table with collapsed borders does not apply
	}
	// A scrollbar that takes room sits inside the border, outside the padding: the content box is what is left. It is added to the
	// padding here, so everything that lays out inside a box already leaves it alone.
	bx.scrollbar = EdgeSizes();
	if (eng.scrollbars) {
		const EdgeSizes sb = eng.scrollbar_edges(bx);
		if (sb.top != 0.0f || sb.right != 0.0f || sb.bottom != 0.0f || sb.left != 0.0f) {
			bx.scrollbar = sb;
			bx.padding.top += sb.top;
			bx.padding.right += sb.right;
			bx.padding.bottom += sb.bottom;
			bx.padding.left += sb.left;
		}
	}
}

// The room the scrollbars of p_box take: the vertical one where the direction puts it (left in right-to-left), the horizontal one at
// the bottom. scrollbar-gutter: stable keeps the room even when the content fits; both-edges mirrors it on the other side.
EdgeSizes LayoutEngine::scrollbar_edges(const Box &p_box) {
	EdgeSizes e;
	if (!p_box.style || p_box.anonymous || p_box.node == INVALID_NODE || p_box.pseudo != PSEUDO_ELEMENT_NONE || p_box.type == BOX_TEXT || p_box.type == BOX_INLINE || p_box.type == BOX_REPLACED || p_box.type == BOX_LINE_BREAK) {
		return e;
	}
	const ComputedStyle &s = p_box.pstyle ? *p_box.pstyle : *p_box.style; // the bars are the page's: overflow and the edges they take are physical
	if (p_box.node == dom->get_document_element()) {
		return e; // the root's overflow is the viewport's, see document_scrollbar_edges()
	}
	const bool ys = s.overflow_y == OVERFLOW_SCROLL, ya = s.overflow_y == OVERFLOW_AUTO, yh = s.overflow_y == OVERFLOW_HIDDEN;
	const bool xs = s.overflow_x == OVERFLOW_SCROLL, xa = s.overflow_x == OVERFLOW_AUTO;
	if (!ys && !ya && !yh && !xs && !xa) {
		return e;
	}
	// Whether there is a bar or a gutter at all comes first: how thick it is takes a project setting and the page's ::-webkit-scrollbar rules.
	const uint8_t *state = (ya || xa) ? auto_bars.getptr(p_box.node) : nullptr;
	const bool stable = (s.scroll_anchor().scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_STABLE) != 0;
	const bool vertical = ys || ((ya || yh) && stable) || (ya && state && (*state & 1));
	const bool horizontal = xs || (xa && state && (*state & 2));
	if (!vertical && !horizontal) {
		return e;
	}
	float tv = 0.0f, th = 0.0f;
	scrollbars->thickness(p_box.node, s, tv, th);
	const bool both = stable && (s.scroll_anchor().scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_BOTH_EDGES) != 0;
	const bool rtl = s.direction == DIRECTION_RTL;
	if (tv > 0.0f && vertical) {
		(rtl ? e.left : e.right) = tv;
		if (both) {
			(rtl ? e.right : e.left) = tv;
		}
	}
	if (th > 0.0f && horizontal) {
		e.bottom = th;
	}
	return relabel_edges(e, FRAME_H, p_box.view_frame); // in the frame the box is being laid out in
}

EdgeSizes LayoutEngine::document_scrollbar_edges(const Dom &p_dom) {
	EdgeSizes e;
	const NodeId root = p_dom.get_document_element();
	if (!scrollbars || root == INVALID_NODE) {
		return e;
	}
	const ComputedStyle *s = styles->get(p_dom, root);
	if (!s) {
		return e;
	}
	// The root's overflow is the viewport's; when the root does not scroll the body's stands in for it.
	const ComputedStyle *vs = styles->viewport_style(p_dom);
	float tv = 0.0f, th = 0.0f;
	scrollbars->thickness(INVALID_NODE, *vs, tv, th);
	const uint8_t *state = auto_bars.getptr(INVALID_NODE);
	const bool ys = vs->specified_overflow_y() == OVERFLOW_SCROLL, ya = vs->specified_overflow_y() == OVERFLOW_AUTO;
	const bool xs = vs->specified_overflow_x() == OVERFLOW_SCROLL, xa = vs->specified_overflow_x() == OVERFLOW_AUTO;
	const bool stable = (vs->scroll_anchor().scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_STABLE) != 0;
	const bool rtl = s->direction == DIRECTION_RTL;
	if (tv > 0.0f && (ys || ((ya || vs->specified_overflow_y() == OVERFLOW_HIDDEN) && stable) || (ya && state && (*state & 1)))) {
		(rtl ? e.left : e.right) = tv;
		if (stable && (vs->scroll_anchor().scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_BOTH_EDGES)) {
			(rtl ? e.right : e.left) = tv;
		}
	}
	if (th > 0.0f && (xs || (xa && state && (*state & 2)))) {
		e.bottom = th;
	}
	return e;
}

// After a layout: whether an overflow: auto container's bars (or the document's) are the ones its content needs. If not the answer is
// stored for the next layout, which then makes room for the bar (or gives it back).
bool LayoutEngine::settle_scrollbars(LayoutTree &r_tree) {
	if (!scrollbars || !dom) {
		return false;
	}
	bool changed = false;
	auto settle = [&](NodeId p_key, const Box &p_box, const ComputedStyle &p_style, const Vector2 &p_port, const Vector2 &p_scroll_size, Overflow p_overflow_x, Overflow p_overflow_y) {
		const bool ya = p_overflow_y == OVERFLOW_AUTO, xa = p_overflow_x == OVERFLOW_AUTO;
		if (!ya && !xa) {
			return;
		}
		float tv = 0.0f, th = 0.0f;
		scrollbars->thickness(p_key, p_style, tv, th);
		if (tv <= 0.0f && th <= 0.0f) {
			return;
		}
		const uint8_t *cur_ptr = auto_bars.getptr(p_key);
		const uint8_t cur = cur_ptr ? *cur_ptr : 0;
		uint8_t want = cur;
		if (ya && tv > 0.0f) {
			want = p_scroll_size.y > p_port.y + 0.5f ? (want | 1) : (want & ~1);
		}
		if (xa && th > 0.0f) {
			want = p_scroll_size.x > p_port.x + 0.5f ? (want | 2) : (want & ~2);
		}
		if (want != cur) {
			auto_bars[p_key] = want;
			changed = true;
		}
	};
	for (BoxId id : r_tree.scroll_containers) {
		const Box &bx = r_tree.boxes[id];
		if (bx.style && bx.node != INVALID_NODE && !bx.anonymous && bx.node != dom->get_document_element()) {
			settle(bx.node, bx, *bx.style, bx.scrollport_rect().size, bx.scroll_size, bx.style->overflow_x, bx.style->overflow_y);
		}
	}
	const NodeId root = dom->get_document_element();
	if (root != INVALID_NODE && r_tree.boxes.size() > 0) {
		const ComputedStyle *s = styles->get(*dom, root);
		if (s) {
			const ComputedStyle *vs = styles->viewport_style(*dom);
			settle(INVALID_NODE, r_tree.boxes[0], *vs, r_tree.boxes[0].scrollport_rect().size, r_tree.document_scroll_size, vs->specified_overflow_x(), vs->specified_overflow_y());
		}
	}
	return changed;
}

namespace {

float horizontal_bp(const ComputedStyle &p_s, float p_cb_width) {
	float bw_l = p_s.border_width[3] > 0 ? MAX(1.0f, Math::floor(p_s.border_width[3])) : 0.0f;
	float bw_r = p_s.border_width[1] > 0 ? MAX(1.0f, Math::floor(p_s.border_width[1])) : 0.0f;
	return MAX(0.0f, resolve_len(p_s.padding[3], p_cb_width)) + MAX(0.0f, resolve_len(p_s.padding[1], p_cb_width)) + bw_l + bw_r;
}

float vertical_bp(const ComputedStyle &p_s, float p_cb_width) { // padding percentages resolve against the width
	float bw_t = p_s.border_width[0] > 0 ? MAX(1.0f, Math::floor(p_s.border_width[0])) : 0.0f;
	float bw_b = p_s.border_width[2] > 0 ? MAX(1.0f, Math::floor(p_s.border_width[2])) : 0.0f;
	return MAX(0.0f, resolve_len(p_s.padding[0], p_cb_width)) + MAX(0.0f, resolve_len(p_s.padding[2], p_cb_width)) + bw_t + bw_b;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Intrinsic sizes

float FlowCtx::intrinsic_border_width(BoxId p_box, IntrinsicMode p_mode) {
	if (tree.has_flows && b(p_box).frame != b(p_box).view_frame) {
		return intrinsic_cross(p_box, p_mode);
	}
	{
		Box &bx = b(p_box);
		float cached = p_mode == INTRINSIC_MIN ? bx.cached_min_content : bx.cached_max_content;
		if (cached >= 0.0f) {
			// What a parent has read of the box (the incremental layout compares it): a width that came with the other one's work counts
			// from the first time it is asked.
			(p_mode == INTRINSIC_MIN ? bx.seen_min_content : bx.seen_max_content) = cached;
			return cached;
		}
	}
	if (UpdateBudget::exceeded()) {
		return 0.0f; // The update is over time (dom/html_limits.h): the view throws this layout away.
	}
	layout_work().intrinsic_computes++;
	const ComputedStyle &s = st(p_box);
	float bp = horizontal_bp(s, -1.0f) + b(p_box).scrollbar.left + b(p_box).scrollbar.right;
	float result = 0.0f;
	float other = -1.0f; // the width of the other mode, when the work that gave result gave it too: kept in the box's cache for the next question
	BoxType type = b(p_box).type;
	float contained = 0.0f;
	if (type != BOX_REPLACED && (size_axes(p_box) & CONTAINER_AXIS_INLINE)) {
		type = BOX_TEXT; // Inline-size containment: the content contributes nothing, only the padding and border do.
		contained = contain_intrinsic(p_box, true); // ... and contain-intrinsic-size, in place of the content
	}
	switch (type) {
		case BOX_FLEX:
			result = eng.flex_intrinsic_width(p_box, p_mode == INTRINSIC_MAX);
			break;
		case BOX_GRID: {
			float grid_other = -1.0f;
			result = eng.grid_intrinsic_width(p_box, p_mode == INTRINSIC_MAX, tree.has_flows ? nullptr : &grid_other); // (both widths from one set-up: task 704; not with vertical flows, where the box's widths are another frame's)
			other = grid_other;
		} break;
		case BOX_REPLACED: {
			const Box &bx = b(p_box);
			float content = 0.0f;
			float ratio = used_aspect_ratio(p_box);
			if (bx.intrinsic_size.x >= 0.0f) {
				content = bx.intrinsic_size.x;
			} else if (ratio > 0.0f && s.height.kind == Length::FIXED && !s.height.has_percent()) {
				content = s.height.resolve(-1.0f) * ratio;
			} else if (ratio > 0.0f && s.width.kind == Length::FIXED && !s.width.has_percent() && !s.width.calc.is_valid()) {
				// No intrinsic width but a definite one given: that is its contribution (an SVG with a view box only, `width: 50px`),
				// so a flex item of it does not shrink below it.
				content = s.box_sizing == BOX_SIZING_BORDER_BOX ? MAX(0.0f, s.width.resolve(-1.0f) - bp) : s.width.resolve(-1.0f);
			} else {
				content = ratio > 0.0f ? 0.0f : 300.0f;
			}
			if (s.width.kind == Length::FIXED && s.width.has_percent() && p_mode == INTRINSIC_MIN && !s.width.calc.is_valid() && s.width.px == 0.0f) {
				content = 0.0f; // A compressible replaced element's min-content contribution (CSS Sizing 3 section 5.2.2).
			}
			result = content + bp;
		} break;
		case BOX_BLOCK_CONTAINER: {
			float content = 0.0f;
			float content_other = -1.0f;
			if (is_table_box(p_box)) {
				result = table_intrinsic_width(p_box, p_mode, other);
				break;
			}
			if (b(p_box).first_child == INVALID_BOX && b(p_box).intrinsic_size.x >= 0.0f) {
				content = b(p_box).intrinsic_size.x; // a leaf with a content size of its own
			} else if (b(p_box).has_inline_children) {
				float mn, mx;
				inline_intrinsic(p_box, mn, mx);
				content = p_mode == INTRINSIC_MIN ? mn : mx;
				content_other = p_mode == INTRINSIC_MIN ? mx : mn; // one paragraph gives both (task 700)
			} else {
				for (BoxId c = b(p_box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
					if (is_out_of_flow(c)) {
						continue;
					}
					content = MAX(content, intrinsic_contribution(c, p_mode, -1.0f));
				}
			}
			if (s.is_multicol()) {
				// The columns' widths side by side with the gaps between them (Blink: a column width that is set is a floor).
				if (s.grid().column_width.kind != Length::AUTO) {
					content = MAX(content, s.grid().column_width.px);
				}
				const int count = MAX(1, s.grid().column_count);
				const float gap = s.column_gap.kind == Length::FIXED ? MAX(0.0f, s.column_gap.resolve(0.0f)) : s.font_size;
				content = content * (float)count + gap * (float)(count - 1);
				if (content_other >= 0.0f) {
					if (s.grid().column_width.kind != Length::AUTO) {
						content_other = MAX(content_other, s.grid().column_width.px);
					}
					content_other = content_other * (float)count + gap * (float)(count - 1);
				}
			}
			result = content + bp;
			if (content_other >= 0.0f) {
				other = content_other + bp;
			}
			// A box with a definite specified width contributes it, content notwithstanding (handled by the caller);
			// the intrinsic size itself stays content-based.
		} break;
		default:
			result = bp + contained;
			break;
	}
	result = snap_lu(result);
	Box &bx = b(p_box);
	if (p_mode == INTRINSIC_MIN) {
		bx.cached_min_content = result;
		bx.seen_min_content = result;
		if (other >= 0.0f) {
			bx.cached_max_content = snap_lu(other);
		}
	} else {
		bx.cached_max_content = result;
		bx.seen_max_content = result;
		if (other >= 0.0f) {
			bx.cached_min_content = snap_lu(other);
		}
	}
	return result;
}

float FlowCtx::intrinsic_contribution(BoxId p_box, IntrinsicMode p_mode, float p_cb_width) {
	const ComputedStyle &s = st(p_box);
	float ml = s.margin[3].kind == Length::FIXED ? resolve_len(s.margin[3], p_cb_width) : 0.0f;
	float mr = s.margin[1].kind == Length::FIXED ? resolve_len(s.margin[1], p_cb_width) : 0.0f;
	float bw = 0.0f;
	if (s.width.kind == Length::FIXED && !s.width.has_percent()) {
		float bp = horizontal_bp(s, p_cb_width);
		float w = s.width.resolve(0.0f);
		bw = s.box_sizing == BOX_SIZING_BORDER_BOX ? MAX(w, bp) : w + bp;
	} else {
		bw = intrinsic_border_width(p_box, p_mode);
	}
	bw = eng.clamp_width(p_box, bw, p_cb_width);
	return bw + ml + mr;
}

float LayoutEngine::min_content_width(BoxId p_box) {
	FlowCtx ctx(*this);
	return ctx.intrinsic_border_width(p_box, INTRINSIC_MIN);
}

float LayoutEngine::max_content_width(BoxId p_box) {
	FlowCtx ctx(*this);
	return ctx.intrinsic_border_width(p_box, INTRINSIC_MAX);
}

float LayoutEngine::height_for_width(BoxId p_box, float p_border_box_width) {
	uint32_t width_bits = 0;
	memcpy(&width_bits, &p_border_box_width, sizeof(width_bits));
	const uint64_t memo_key = ((uint64_t)p_box << 32) | width_bits;
	if (const float *memo = height_memo.getptr(memo_key)) {
		return *memo;
	}
	{
		// An incremental layout over a box that did not change: the height it had at this width.
		const Box &hb = tree->boxes[p_box];
		if (cache_enabled && hb.hfw_valid) {
			uint32_t cached_bits = 0;
			memcpy(&cached_bits, &hb.hfw_width, sizeof(cached_bits));
			if (cached_bits == width_bits) {
				height_memo[memo_key] = hb.hfw_height;
				return hb.hfw_height;
			}
		}
	}
	// The height of the content at that width: the box's own height, min-height and max-height do not count.
	Box &bx = tree->boxes[p_box];
	const ComputedStyle *original = bx.style;
	ComputedStyle content_only = *original;
	content_only.height = Length::make(Length::AUTO);
	content_only.min_height = Length::make(Length::AUTO);
	content_only.max_height = Length::make(Length::NONE);
	content_only.aspect_ratio = 0.0f;
	bx.style = &content_only;
	const float saved_fw = bx.forced_width;
	const float saved_fh = bx.forced_height;
	// A measurement is not a layout of the box: keep the inputs of the real one.
	const AvailableSpace saved_space = bx.last_space;
	const float saved_cbw = bx.last_cb_width, saved_cbh = bx.last_cb_height;
	const float saved_lfw = bx.last_forced_width, saved_lfh = bx.last_forced_height;
	const bool saved_has = bx.has_last_input;
	bx.forced_width = p_border_box_width;
	bx.forced_height = -1.0f;
	AvailableSpace space;
	space.width = p_border_box_width;
	layout_box(p_box, space, p_border_box_width, -1.0f);
	tree->boxes[p_box].style = original;
	tree->boxes[p_box].forced_width = saved_fw;
	tree->boxes[p_box].forced_height = saved_fh;
	{
		Box &after = tree->boxes[p_box];
		after.last_space = saved_space;
		after.last_cb_width = saved_cbw;
		after.last_cb_height = saved_cbh;
		after.last_forced_width = saved_lfw;
		after.last_forced_height = saved_lfh;
		after.has_last_input = saved_has;
	}
	const float height = tree->boxes[p_box].border_rect.size.y;
	height_memo[memo_key] = height;
	{
		// The measurement left the box laid out at this width and without its height: not what a layout of it gives.
		Box &mb = tree->boxes[p_box];
		mb.cache_cur.valid = false;
		mb.summary_state = false;
		mb.hfw_valid = true;
		mb.hfw_width = p_border_box_width;
		mb.hfw_height = height;
	}
	return height;
}

void LayoutEngine::resolve_box_edges(BoxId p_box, float p_cb_width) {
	FlowCtx ctx(*this);
	ctx.resolve_edges(p_box, p_cb_width);
}

float LayoutEngine::apply_calc_size(const Length &p_length, float p_border_size, float p_bp, bool p_border_box, float p_cb) {
	const float size = p_border_box ? p_border_size : MAX(0.0f, p_border_size - p_bp);
	float v = Object::cast_to<CalcNode>(p_length.calc.ptr())->eval(p_cb, size);
	if (v != v) {
		v = 0.0f;
	}
	v = CLAMP(v, 0.0f, CSS_MAX_LENGTH);
	return p_border_box ? MAX(v, p_bp) : v + p_bp;
}

float LayoutEngine::clamp_width(BoxId p_box, float p_border_box_width, float p_cb_width) {
	const ComputedStyle &s = *tree->boxes[p_box].style;
	float bp = horizontal_bp(s, p_cb_width);
	bool border_box = s.box_sizing == BOX_SIZING_BORDER_BOX;
	float min_b = 0.0f;
	float max_b = INFINITY;
	if (s.min_width.kind == Length::FIXED && !(s.min_width.has_percent() && p_cb_width < 0)) {
		float v = s.min_width.resolve(p_cb_width);
		min_b = border_box ? v : v + bp;
	} else if (s.min_width.kind == Length::MIN_CONTENT) {
		min_b = min_content_width(p_box);
	} else if (s.min_width.kind == Length::MAX_CONTENT || s.min_width.kind == Length::FIT_CONTENT) {
		min_b = max_content_width(p_box);
	} else if (s.min_width.kind == Length::AUTO && s.min_width.calc.is_valid()) {
		min_b = apply_calc_size(s.min_width, bp, bp, border_box, p_cb_width); // (the automatic minimum of a block is 0)
	}
	if (s.min_width.calc.is_valid() && s.min_width.kind != Length::FIXED && s.min_width.kind != Length::AUTO) {
		min_b = apply_calc_size(s.min_width, s.min_width.kind == Length::MIN_CONTENT ? min_content_width(p_box) : max_content_width(p_box), bp, border_box, p_cb_width);
	}
	if (s.max_width.kind == Length::FIXED && !(s.max_width.has_percent() && p_cb_width < 0)) {
		float v = s.max_width.resolve(p_cb_width);
		max_b = border_box ? v : v + bp;
	} else if (s.max_width.kind == Length::MIN_CONTENT) {
		max_b = min_content_width(p_box);
	} else if (s.max_width.kind == Length::MAX_CONTENT || s.max_width.kind == Length::FIT_CONTENT) {
		max_b = max_content_width(p_box);
	}
	if (s.max_width.calc.is_valid() && s.max_width.kind != Length::FIXED && s.max_width.kind != Length::AUTO) {
		max_b = apply_calc_size(s.max_width, s.max_width.kind == Length::MIN_CONTENT ? min_content_width(p_box) : max_content_width(p_box), bp, border_box, p_cb_width);
	}
	float w = MAX(min_b, MIN(max_b, p_border_box_width));
	return MAX(w, bp);
}

float LayoutEngine::clamp_height(BoxId p_box, float p_border_box_height, float p_cb_height, float p_content_border_height) {
	const ComputedStyle &s = *tree->boxes[p_box].style;
	// Padding percentages resolve against the containing block width, which this function is not given: use the box's
	// already resolved edges when the caller has laid the box out, else the fixed part only.
	const Box &bx = tree->boxes[p_box];
	float bp = bx.padding.top + bx.padding.bottom + bx.border.top + bx.border.bottom;
	if (bp == 0.0f && bx.mc_cut != 3) { // (a part of a split box with neither edge has none)
		bp = vertical_bp(s, -1.0f);
	}
	bool border_box = s.box_sizing == BOX_SIZING_BORDER_BOX;
	float min_b = 0.0f;
	float max_b = INFINITY;
	if (s.min_height.kind == Length::FIXED && !(s.min_height.has_percent() && p_cb_height < 0)) {
		float v = s.min_height.resolve(p_cb_height);
		min_b = border_box ? v : v + bp;
	}
	if (s.max_height.kind == Length::FIXED && !(s.max_height.has_percent() && p_cb_height < 0)) {
		float v = s.max_height.resolve(p_cb_height);
		max_b = border_box ? v : v + bp;
	}
	if (p_content_border_height >= 0.0f) {
		// calc-size() on a keyword: the size is the height the content gives.
		if (s.min_height.calc.is_valid() && s.min_height.kind != Length::FIXED) {
			min_b = apply_calc_size(s.min_height, s.min_height.kind == Length::AUTO ? bp : p_content_border_height, bp, border_box, p_cb_height);
		}
		if (s.max_height.calc.is_valid() && s.max_height.kind != Length::FIXED && s.max_height.kind != Length::AUTO) {
			max_b = apply_calc_size(s.max_height, p_content_border_height, bp, border_box, p_cb_height);
		}
	}
	float h = MAX(min_b, MIN(max_b, p_border_box_height));
	return MAX(h, bp);
}

float LayoutEngine::content_to_border_width(BoxId p_box, float p_content_width) {
	const Box &bx = tree->boxes[p_box];
	return p_content_width + bx.padding.left + bx.padding.right + bx.border.left + bx.border.right;
}

float LayoutEngine::content_to_border_height(BoxId p_box, float p_content_height) {
	const Box &bx = tree->boxes[p_box];
	return p_content_height + bx.padding.top + bx.padding.bottom + bx.border.top + bx.border.bottom;
}

// ---------------------------------------------------------------------------------------------------------------------
// content-visibility and contain-intrinsic-size

bool LayoutEngine::cv_is_skipped(BoxId p_box) {
	const Box &bx = tree->boxes[p_box];
	if (!bx.style || (bx.type != BOX_BLOCK_CONTAINER && bx.type != BOX_FLEX && bx.type != BOX_GRID)) {
		return false;
	}
	const ComputedStyle &s = *bx.style;
	if (s.content_visibility == CONTENT_VISIBILITY_VISIBLE || !s.can_skip_contents()) {
		return false;
	}
	if (s.content_visibility == CONTENT_VISIBILITY_HIDDEN) {
		return true;
	}
	// auto: skipped until the user can reach it. A box with no element of its own (a pseudo-element's, an anonymous one) is never skipped.
	return bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && !tree->cv_relevant.has(bx.node);
}

uint8_t LayoutEngine::size_axes(BoxId p_box) {
	const Box &bx = tree->boxes[p_box];
	if (!bx.style) {
		return 0;
	}
	uint8_t axes = bx.style->size_contained_axes();
	if (axes != (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK) && bx.style->used_content_visibility() == CONTENT_VISIBILITY_AUTO && cv_is_skipped(p_box)) {
		axes = CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK;
	}
	return axes;
}

float LayoutEngine::contain_intrinsic(BoxId p_box, bool p_inline_axis) {
	const Box &bx = tree->boxes[p_box];
	if (!bx.style) {
		return 0.0f;
	}
	const ComputedStyle &s = bx.pstyle ? *bx.pstyle : *bx.style; // the physical axes, as the properties name them
	if (s.display == DISPLAY_TABLE_CELL) {
		return 0.0f; // a cell with skipped contents has none of the contents' size and, in Chrome, ignores contain-intrinsic-size
	}
	const bool vertical = bx.frame != FRAME_H;
	const int axis = (p_inline_axis != vertical) ? 0 : 1;
	const ContainIntrinsicSize &c = s.misc().contain_intrinsic[axis];
	if (c.is_auto && bx.node != INVALID_NODE) {
		const HashMap<NodeId, Vector2>::ConstIterator it = tree->cv_remembered.find(bx.node);
		if (it) {
			return snap_lu(axis == 0 ? it->value.x : it->value.y);
		}
	}
	return c.none ? 0.0f : snap_lu(c.px);
}

bool LayoutEngine::layout_skipped_contents(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree, BoxId p_box) {
	attach(r_tree, p_dom, p_styles);
	if (p_box >= r_tree.boxes.size()) {
		return false;
	}
	Box &bx = r_tree.boxes[p_box];
	if (!bx.contents_skipped || bx.contents_forced || bx.first_child == INVALID_BOX) {
		return false;
	}
	// The inputs of the layout that skipped: a block box is laid out by its parent without layout_box(), so the layout cache has them.
	LayoutCacheKey key;
	if (bx.cache_cur.valid) {
		key = bx.cache_cur.key;
	} else if (bx.has_last_input) {
		key.space = bx.last_space;
		key.cb_width = bx.last_cb_width;
		key.cb_height = bx.last_cb_height;
		key.forced_width = bx.last_forced_width;
		key.forced_height = bx.last_forced_height;
	} else {
		return false;
	}
	height_memo.clear();
	FlowCtx ctx(*this);
	bx.contents_forced = true;
	ctx.cache_invalidate(p_box);
	const float saved_fw = bx.forced_width, saved_fh = bx.forced_height;
	bx.forced_width = key.forced_width;
	bx.forced_height = key.forced_height;
	const Vector2 size_before = bx.border_rect.size;
	const EdgeSizes margin_before = bx.margin; // the parent's resolution of auto margins
	cache_pass++; // a layout of its own: what the boxes below keep from an earlier one is not this one's
	r_tree.anchor_epoch++; // (boxes inside it moved or changed size)
	layout_box(p_box, key.space, key.cb_width, key.cb_height);
	Box &after = r_tree.boxes[p_box];
	after.forced_width = saved_fw;
	after.forced_height = saved_fh;
	after.border_rect.size = size_before; // size containment: the box does not change, whatever the contents asked
	after.margin = margin_before;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// layout_box / move_box

void LayoutEngine::layout_box(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, bool p_origin_frame) {
	if (UpdateBudget::exceeded()) {
		return; // The update is over time (dom/html_limits.h): the view throws this layout away.
	}
	if (tree->has_flows && tree->boxes[p_box].frame != tree->boxes[p_box].view_frame) {
		layout_cross(p_box, p_space, p_cb_width, p_cb_height, p_origin_frame); // a box of another flow: laid out in its own frame
		return;
	}
	Box &bx = tree->boxes[p_box];
	bx.last_space = p_space;
	bx.last_cb_width = p_cb_width;
	bx.last_cb_height = p_cb_height;
	bx.last_forced_width = bx.forced_width;
	bx.last_forced_height = bx.forced_height;
	bx.has_last_input = true;
	// Block and replaced layout works in the box's own frame (border box at the origin); the box is then moved back to where
	// it was. Flex and grid containers lay out in place.
	const Vector2 pos = bx.border_rect.position;
	FlowCtx ctx(*this);
	bool kept = false; // the cached subtree was kept: nothing below was laid out
	switch (bx.type) {
		case BOX_BLOCK_CONTAINER:
			bx.border_rect.position = Vector2();
			layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
			kept = block_hit;
			move_box(p_box, pos);
			break;
		case BOX_FLEX:
		case BOX_GRID: {
			const FlowCtx::CacheResult cached = ctx.cache_lookup(p_box, p_space, p_cb_width, p_cb_height);
			if (cached != FlowCtx::CACHE_MISS) {
				kept = true;
				ctx.cache_apply(p_box, cached, nullptr);
				if (!p_origin_frame) {
					move_box(p_box, pos);
				}
				break;
			}
			tree->blocks_laid_out++;
			// A container cut over the columns of a multicol container (block_fragments, its rectangle the union of them) that is laid out
			// again begins as a new box does: the pieces of the placement before are not the pieces of this one (a block container clears
			// them in layout_block(); task 737).
			bx.block_fragments.clear();
			if (bx.laid_pass != cache_pass) {
				// The first time in this layout the container is laid out: its out-of-flow children have the rectangle a new box has
				// (the algorithms leave it as it is when they have no static position to give, and a later call sees the earlier one's).
				for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree->boxes[c].next_sibling) {
					if (ctx.is_out_of_flow(c)) {
						tree->boxes[c].border_rect = Rect2();
					}
				}
			}
			{
				const bool was_skipped = bx.contents_skipped;
				ContentSkipScope skip(ctx, p_box); // content-visibility: the container lays out no children
				if (cache_enabled) {
					if (tree->boxes[p_box].contents_skipped != was_skipped) {
						tree->damage.mark_subtree(p_box);
					} else {
						tree->damage.mark_self(p_box);
					}
				}
				if (bx.type == BOX_FLEX) {
					layout_flex_container(p_box, p_space, p_cb_width, p_cb_height);
				} else {
					layout_grid_container(p_box, p_space, p_cb_width, p_cb_height);
				}
			}
			if (bx.style->contains_layout()) {
				bx.first_baseline = NAN; // synthesised from the edge (see layout_block)
				bx.last_baseline = NAN;
			}
			ctx.cache_store(p_box, p_space, p_cb_width, p_cb_height, nullptr);
		} break;
		case BOX_REPLACED:
			tree->blocks_laid_out++;
			if (cache_enabled) {
				tree->damage.mark_subtree(p_box);
			}
			bx.border_rect.position = Vector2();
			layout_replaced(p_box, p_space, p_cb_width, p_cb_height);
			move_box(p_box, pos);
			break;
		default:
			if (cache_enabled) {
				tree->damage.mark_subtree(p_box);
			}
			bx.border_rect = Rect2(pos.x, pos.y, 0, 0);
			break;
	}
	if (!kept && bx.type != BOX_INLINE && bx.type != BOX_TEXT && ctx.establishes_positioned_cb(p_box)) {
		layout_positioned_descendants(p_box);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// retarget_item_height (task 621)

namespace {

// Whether anything laid out from p_style on can read the height of the block it is in: a percentage (or calc() with one) in height,
// min-height or max-height resolves against it, and so do the insets of a positioned box. Everything else here (flex and grid containers,
// tables and multicol in the way) is decided by its own height and its width, so a container given another height leaves it as it is.
bool style_reads_block_size(const ComputedStyle &p_style) {
	if (p_style.position != POSITION_STATIC || p_style.is_multicol() || p_style.aspect_ratio > 0.0f) {
		return true;
	}
	switch (p_style.display) {
		case DISPLAY_TABLE:
		case DISPLAY_INLINE_TABLE:
		case DISPLAY_TABLE_ROW_GROUP:
		case DISPLAY_TABLE_HEADER_GROUP:
		case DISPLAY_TABLE_FOOTER_GROUP:
		case DISPLAY_TABLE_ROW:
		case DISPLAY_TABLE_CELL:
			return true;
		default:
			break;
	}
	const Length *heights[3] = { &p_style.height, &p_style.min_height, &p_style.max_height };
	for (const Length *l : heights) {
		if (l->kind != Length::AUTO && l->kind != Length::NONE && (l->kind != Length::FIXED || l->has_percent())) {
			return true;
		}
	}
	return false;
}

} // namespace

bool LayoutEngine::retarget_item_height(BoxId p_box, float p_width, float p_height, float p_cb_width, float p_cb_height) {
	if (p_width < 0.0f || p_height < 0.0f || tree->has_flows || dom->is_quirks_mode() || UpdateBudget::exceeded()) {
		return false;
	}
	Box &bx = tree->boxes[p_box];
	// The box is as the measuring layout left it: a block that was laid out for exactly this width and an auto height.
	if (bx.type != BOX_BLOCK_CONTAINER || !bx.establishes_bfc || !bx.style || bx.summary_state || bx.ruby != 0 || bx.contents_skipped || bx.orthogonal || !bx.has_last_input) {
		return false;
	}
	if (bx.last_forced_width != p_width || bx.last_forced_height >= 0.0f || bx.last_cb_width != p_cb_width || bx.last_cb_height != p_cb_height) {
		return false;
	}
	const ComputedStyle &s = *bx.style;
	if (style_reads_block_size(s) || s.contains_layout() || size_axes(p_box) != 0 || (s.overflow_x == OVERFLOW_AUTO || s.overflow_x == OVERFLOW_SCROLL || s.overflow_y == OVERFLOW_AUTO || s.overflow_y == OVERFLOW_SCROLL)) {
		return false;
	}
	if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && dom->is_alive(bx.node) && dom->get(bx.node).type == NODE_ELEMENT) {
		const StringName tag = dom->get(bx.node).tag;
		if (tag == SNAME("button") || tag == SNAME("input") || tag == SNAME("select") || tag == SNAME("textarea") || tag == SNAME("fieldset")) {
			return false; // controls centre or place their contents by their own height
		}
	}
	for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree->boxes[c].next_sibling) {
		if (tree->boxes[c].ruby != 0) {
			return false;
		}
	}
	// Everything below: the same test, over the subtree.
	LocalVector<BoxId> stack;
	for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree->boxes[c].next_sibling) {
		stack.push_back(c);
	}
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &d = tree->boxes[id];
		if (d.ruby != 0 || d.contents_skipped || d.orthogonal || d.frame != d.view_frame) {
			return false;
		}
		if (d.style && d.type != BOX_TEXT && d.type != BOX_LINE_BREAK && style_reads_block_size(*d.style)) {
			return false;
		}
		for (BoxId c = d.first_child; c != INVALID_BOX; c = tree->boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}

	AvailableSpace space; // what layout_forced() gives
	space.width_kind = AvailableSpace::DEFINITE;
	space.width = p_width;
	space.height_kind = AvailableSpace::DEFINITE;
	space.height = p_height;
	const float new_height = snap_lu(p_height);
	if (bx.cache_cur.valid && bx.cache_cur.key.forced_width == p_width && bx.cache_cur.key.forced_height < 0.0f && bx.cache_cur.key.style == bx.style && bx.cache_cur.key.cb_width == p_cb_width && bx.cache_cur.key.cb_height == p_cb_height) {
		// What a layout at this height stores: the measuring layout's entry becomes the other call's (cache_prev), as cache_store() does.
		CacheEntry e = bx.cache_cur;
		e.key.space = space;
		e.key.forced_height = p_height;
		e.size.y = new_height;
		bx.cache_prev_mut() = bx.cache_cur;
		bx.cache_cur = e;
	} else {
		bx.cache_cur.valid = false;
		if (bx.has_cache_prev()) {
			bx.cache_prev_mut().valid = false;
		}
	}
	bx.border_rect.size.y = new_height;
	bx.last_space = space;
	bx.last_forced_height = p_height;
	if (cache_enabled) {
		tree->damage.mark_self(p_box);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The layout cache
//
// An incremental layout that cannot be confined to a region with a size of its own lays the page out again from the initial
// containing block, with the boxes that did not change answered from the previous layout. A box that is not dirty (not on the
// chain from a changed element to the root, not rebuilt) holds the geometry of its subtree and the inputs that geometry was
// computed from (Box::cache_cur). Layout of a subtree is a function of those inputs alone, apart from where it sits, so when
// a parent asks for the same result the subtree is only translated. The parents' own algorithms (block flow, flex, grid) run
// again over their children, which is cheap next to laying the children out, and are therefore exactly what a full layout runs.
// What cannot be answered this way: a subtree holding a positioned box whose containing block is outside it (its place is
// decided by a box above), and anything measured with a different style (height_for_width()).

namespace {

bool same_available_space(const AvailableSpace &p_a, const AvailableSpace &p_b) {
	return p_a.width_kind == p_b.width_kind && p_a.width == p_b.width && p_a.height_kind == p_b.height_kind && p_a.height == p_b.height && p_a.forced_width == p_b.forced_width && p_a.forced_height == p_b.forced_height;
}

} // namespace

namespace {

// Whether what a box lays out from its inputs reads the height of its containing block (and the available height, which the block flow
// sets to the same number): a percentage in its own height, min-height or max-height does, as do the insets of a positioned box, a
// table and multicol and aspect-ratio. Below it the boxes see its own height (a definite one it was given, or none), never the one above
// it, except in quirks mode (a percentage under an auto-height block resolves against the nearest ancestor that has a height) and with
// vertical flows (layout_frame.cpp). A box that does not read it is asked the same thing whether its parent has a height yet or not
// (task 672: a stretched item laid out first with an auto height and then with the height it is stretched to).
bool reads_cb_height(LayoutEngine &p_eng, const Box &p_box) {
	if (!p_box.style || p_eng.get_tree().has_flows || p_eng.get_dom().is_quirks_mode() || p_box.mc_cut != 0 || p_box.orthogonal) {
		return true;
	}
	return style_reads_block_size(*p_box.style) || p_box.style->contains_layout();
}

// The width counterpart (task 687): whether what a box lays out from its inputs reads the width of its containing block, or the width it is
// offered. A block-level box, flex container or grid container in the flow with a width of its own (a length, no percentage, no keyword)
// and no percentage in its minimum or maximum width, padding or margin (and no auto margin, which the box's own place depends on) is as wide
// as it says whatever its parent is, so a resize that moves its parent's width leaves what is in it as it is. Everything else reads it:
// positioned, floating and inline-level boxes, replaced elements, tables, multicol, and every page with vertical flows or orthogonal boxes.
bool reads_cb_width(LayoutEngine &p_eng, const Box &p_box) {
	if (!p_box.style || !p_eng.get_tree().cb_width_free || p_eng.get_tree().has_flows || p_box.mc_cut != 0 || p_box.orthogonal || p_box.anonymous || p_box.inline_level || p_box.ruby != 0) {
		return true;
	}
	if (p_box.type != BOX_BLOCK_CONTAINER && p_box.type != BOX_FLEX && p_box.type != BOX_GRID) {
		return true;
	}
	const ComputedStyle &s = *p_box.style;
	if (s.position != POSITION_STATIC || s.float_side != 0 || s.is_multicol() || s.is_scroll_container() || s.aspect_ratio > 0.0f) {
		return true;
	}
	if (s.display != DISPLAY_BLOCK && s.display != DISPLAY_FLEX && s.display != DISPLAY_GRID) {
		return true;
	}
	auto definite = [](const Length &p_l) { return p_l.kind == Length::FIXED && !p_l.has_percent(); };
	if (!definite(s.width) || (s.min_width.kind != Length::AUTO && !definite(s.min_width)) || (s.max_width.kind != Length::NONE && !definite(s.max_width))) {
		return true;
	}
	for (int i = 0; i < 4; i++) {
		if (!definite(s.margin[i]) || !definite(s.padding[i])) {
			return true;
		}
	}
	return false;
}

bool keys_match(LayoutEngine &p_eng, const LayoutCacheKey &p_key, const Box &p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, uint32_t p_plan) {
	if (p_key.plan != p_plan || p_key.style != p_box.style || p_key.forced_width != p_box.forced_width || p_key.forced_height != p_box.forced_height) {
		return false;
	}
	if (p_key.cb_width == p_cb_width && p_key.cb_height == p_cb_height && same_available_space(p_key.space, p_space)) {
		return true;
	}
	AvailableSpace a = p_key.space;
	AvailableSpace b = p_space;
	if (p_key.cb_height != p_cb_height || a.height != b.height) {
		if (reads_cb_height(p_eng, p_box)) {
			return false;
		}
		// The same but for the height of the containing block, which this box does not read.
		a.height = b.height = 0.0f;
	}
	if (p_key.cb_width != p_cb_width || a.width != b.width) {
		if (a.width_kind != b.width_kind || reads_cb_width(p_eng, p_box)) {
			return false;
		}
		// ... and the width of the containing block, which this box does not read either.
		a.width = b.width = 0.0f;
	}
	return same_available_space(a, b);
}

} // namespace

bool LayoutEngine::layout_ignores_viewport_height(LayoutTree &r_tree) {
	if (!r_tree.dom || !r_tree.styles || r_tree.has_flows || r_tree.boxes.size() < 2) {
		return false;
	}
	attach(r_tree, *r_tree.dom, *r_tree.styles); // (reads_cb_height() asks the engine for the tree and the document)
	for (uint32_t i = 1; i < r_tree.boxes.size(); i++) {
		const Box &bx = r_tree.boxes[i];
		if (bx.type == BOX_TEXT || bx.type == BOX_LINE_BREAK) {
			continue; // no style of their own that reads a height: the lines they are in are laid out by the block
		}
		if (reads_cb_height(*this, bx)) {
			return false;
		}
	}
	return true;
}

FlowCtx::CacheResult FlowCtx::cache_lookup(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	if (!eng.cache_enabled && !eng.pass_memo) {
		return CACHE_MISS;
	}
	const Box &bx = b(p_box);
	if (!bx.cache_cur.valid || bx.leak_pass == eng.cache_pass || bx.cache_cur.float_dependent) {
		return CACHE_MISS;
	}
	if (!eng.cache_enabled && bx.laid_pass != eng.cache_pass) {
		return CACHE_MISS; // (the memo of a layout from scratch: only what this pass laid out)
	}
	const uint32_t plan = mc_plan_key(p_box);
	// (An out-of-flow box answers too, task 398: the flow overwrites its rectangle with the static position before it is placed, but
	// cache_apply() puts the geometry back at its anchor with the size it had, and layout_one_positioned() reads the static position and
	// moves the box from there as after a layout. Its key holds what its size depends on, as a box in flow's does.)
	const bool is_cell = bx.style && bx.style->display == DISPLAY_TABLE_CELL;
	if (is_cell && !eng.table_cell_cache) {
		return CACHE_MISS; // Only the table asks, for it moves a cell's content for its vertical alignment after the cell is laid out (Box::cell_dy)
	}
	if (!bx.establishes_bfc) {
		// A box that does not make a block formatting context of its own is laid out among the floats of the one it is in: it adds the
		// ones inside it to them (which its place in the flow and the guess its parent makes of it depend on), and the lines inside it
		// shorten beside the ones before it. Neither is in the key.
		if (bx.contains_float || (eng.float_ctx && !eng.float_ctx->floats.is_empty())) {
			return CACHE_MISS;
		}
	}
	if (keys_match(eng, bx.cache_cur.key, bx, p_space, p_cb_width, p_cb_height, plan)) {
		return CACHE_HIT;
	}
	if (!is_cell && eng.cache_enabled && bx.cache_prev().valid && !bx.cache_prev().float_dependent && keys_match(eng, bx.cache_prev().key, bx, p_space, p_cb_width, p_cb_height, plan)) {
		return CACHE_SUMMARY;
	}
	return CACHE_MISS;
}

void FlowCtx::cache_store(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, const BlockMargins *p_margins, bool p_float_dependent) {
	Box &bx = b(p_box);
	CacheEntry e;
	e.key.space = p_space;
	e.key.cb_width = p_cb_width;
	e.key.cb_height = p_cb_height;
	e.key.forced_width = bx.forced_width;
	e.key.forced_height = bx.forced_height;
	e.key.style = bx.style;
	e.key.plan = mc_plan_key(p_box);
	e.valid = true;
	e.float_dependent = p_float_dependent;
	e.size = bx.border_rect.size;
	const float top = bx.border_rect.position.y;
	e.first_baseline = Math::is_nan(bx.first_baseline) ? NAN : bx.first_baseline - top;
	e.last_baseline = Math::is_nan(bx.last_baseline) ? NAN : bx.last_baseline - top;
	e.margin = bx.margin;
	e.padding = bx.padding;
	e.border = bx.border;
	e.content_height = bx.content_height;
	if (p_margins) {
		e.margins[0] = p_margins->top.pos;
		e.margins[1] = p_margins->top.neg;
		e.margins[2] = p_margins->bottom.pos;
		e.margins[3] = p_margins->bottom.neg;
		e.through = p_margins->through;
	}
	if (bx.cache_cur.valid && !keys_match(eng, bx.cache_cur.key, bx, p_space, p_cb_width, p_cb_height, e.key.plan)) {
		bx.cache_prev_mut() = bx.cache_cur; // what the call before this one gave: a parent that asks twice asks the same twice next time
	}
	bx.cache_cur = e;
	bx.summary_state = false;
	bx.anchor = bx.border_rect.position;
	bx.lazy_origin = false;
	bx.hit_pass = 0;
	bx.laid_pass = eng.cache_pass;
}

void FlowCtx::cache_apply(BoxId p_box, CacheResult p_result, BlockMargins *r_margins) {
	Box &bx = b(p_box);
	if (eng.cache_enabled && bx.hit_pass != eng.cache_pass && bx.laid_pass != eng.cache_pass) {
		eng.step5_hits.push_back({ p_box, bx.anchor });
	}
	const CacheEntry &e = p_result == CACHE_SUMMARY ? bx.cache_prev() : bx.cache_cur;
	// The geometry sits at the anchor, whatever the caller did to the rectangle; the size and the rest are what this call's
	// layout gave.
	bx.border_rect = Rect2(bx.anchor, e.size);
	bx.first_baseline = Math::is_nan(e.first_baseline) ? NAN : bx.anchor.y + e.first_baseline;
	bx.last_baseline = Math::is_nan(e.last_baseline) ? NAN : bx.anchor.y + e.last_baseline;
	bx.margin = e.margin;
	bx.padding = e.padding;
	bx.border = e.border;
	bx.content_height = e.content_height;
	bx.lazy_origin = true;
	// Relative offsets inside a subtree kept from an earlier layout are applied; inside one laid out in this pass they are not yet.
	bx.hit_pass = bx.laid_pass == eng.cache_pass ? 0 : eng.cache_pass;
	if (p_result == CACHE_SUMMARY) {
		bx.summary_state = true;
		eng.summary_boxes.push_back(p_box);
	} else {
		bx.summary_state = false;
	}
	if (r_margins) {
		r_margins->top.pos = e.margins[0];
		r_margins->top.neg = e.margins[1];
		r_margins->bottom.pos = e.margins[2];
		r_margins->bottom.neg = e.margins[3];
		r_margins->through = e.through;
	}
}

void FlowCtx::cache_invalidate(BoxId p_box) {
	Box &bx = b(p_box);
	bx.cache_cur.valid = false;
	if (bx.has_cache_prev()) {
		bx.cache_prev_mut().valid = false;
	}
	bx.summary_state = false;
	bx.hfw_valid = false;
}

// A box that answered from its summary (cache_prev) and was not asked again for the result its geometry has: the parent got the
// size and baselines it would have got, so the geometry is laid out again with those inputs, in place.
void FlowCtx::settle_summaries(uint32_t p_from) {
	for (uint32_t i = p_from; i < eng.summary_boxes.size(); i++) {
		const BoxId id = eng.summary_boxes[i];
		if (!b(id).summary_state) {
			continue;
		}
		Box &bx = b(id);
		const LayoutCacheKey key = bx.cache_prev().key;
		const EdgeSizes margin = bx.margin;
		const float saved_fw = bx.forced_width, saved_fh = bx.forced_height;
		bx.summary_state = false;
		bx.cache_cur.valid = false; // a lookup would find the summary again
		bx.forced_width = key.forced_width;
		bx.forced_height = key.forced_height;
		eng.layout_box(id, key.space, key.cb_width, key.cb_height);
		Box &after = b(id);
		after.forced_width = saved_fw;
		after.forced_height = saved_fh;
		after.margin.left = margin.left; // the parent's resolution of auto margins
		after.margin.right = margin.right;
		apply_relative_offsets(id);
	}
}

void FlowCtx::shift_subtree(BoxId p_box, const Vector2 &p_delta, bool p_skip_foreign_positioned) {
	if (p_delta == Vector2()) {
		return;
	}
	tree.shift_calls++;
	LocalVector<BoxId> &stack = eng.shift_stack; // not re-entered: nothing below calls shift_subtree()
	stack.clear();
	stack.push_back(p_box);
	while (!stack.is_empty()) {
		BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		tree.shift_boxes++;
		bx.border_rect.position += p_delta;
		bx.anchor += p_delta;
		if (bx.cross_valid) {
			bx.rare_mut().cross_rect.position += p_delta;
		}
		// Rectangles a flex or grid container keeps for its out-of-flow children are in view space too.
		if (bx.has_static_area) {
			bx.rare_mut().static_area.position += p_delta;
		}
		if (bx.has_abspos_cb) {
			bx.rare_mut().abspos_cb.position += p_delta;
		}
		if (!Math::is_nan(bx.first_baseline)) {
			bx.first_baseline += p_delta.y;
		}
		if (!Math::is_nan(bx.last_baseline)) {
			bx.last_baseline += p_delta.y;
		}
		for (int i = 0; i < bx.text_fragments.size(); i++) {
			TextFragment &f = bx.text_fragments.write[i];
			f.rect.position += p_delta;
			f.baseline += f.baseline_x ? p_delta.x : p_delta.y;
			f.shift_alpha_baseline(f.baseline_x ? p_delta.x : p_delta.y);
		}
		for (int i = 0; i < bx.hidden_text.size(); i++) {
			bx.hidden_text.write[i].rect.position += p_delta;
		}
		for (int i = 0; i < bx.inline_fragments.size(); i++) {
			bx.inline_fragments.write[i].border_rect.position += p_delta;
		}
		for (int i = 0; i < bx.block_fragments.size(); i++) {
			bx.block_fragments.write[i].border_rect.position += p_delta;
		}
		for (int i = 0; i < bx.column_rules.size(); i++) {
			bx.column_rules.write[i].position += p_delta;
		}
		for (int i = 0; i < bx.lines.size(); i++) {
			LineBox &l = bx.lines.write[i];
			l.rect.position += p_delta;
			l.baseline += l.baseline_x ? p_delta.x : p_delta.y;
		}
		if (bx.contents_skipped && !bx.contents_forced) {
			continue; // content-visibility: nothing below was laid out
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			if (p_skip_foreign_positioned && b(c).style && (b(c).style->position == POSITION_ABSOLUTE || b(c).style->position == POSITION_FIXED) && b(c).type != BOX_TEXT) {
				// Skip a positioned descendant whose containing block is outside the moved subtree.
				bool inside = false;
				for (BoxId a = b(c).containing_block; a != INVALID_BOX; a = b(a).parent) {
					if (a == p_box) {
						inside = true;
						break;
					}
				}
				if (!inside) {
					continue;
				}
			}
			stack.push_back(c);
		}
	}
}

void LayoutEngine::move_box(BoxId p_box, const Vector2 &p_delta) {
	Vector2 delta = p_delta;
	Box &bx = tree->boxes[p_box];
	if (bx.lazy_origin) {
		// A cached subtree that was kept where it was laid out: the caller counted from the origin.
		bx.lazy_origin = false;
		delta -= bx.border_rect.position;
	}
	FlowCtx ctx(*this);
	ctx.shift_subtree(p_box, delta, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// The whole pipeline

namespace {

// Chrome counts the transformed box of a child (the bounding box of its overflow after its transform, the perspective of its parent
// included) in the scrollable overflow of what it is in, not where the box is laid out. A corner that lands behind the viewer
// leaves the child as it is.
Rect2 transformed_overflow(const LayoutTree &p_tree, BoxId p_child, const Rect2 &p_rect) {
	const Box &cb = p_tree.boxes[p_child];
	if (!cb.style || cb.type == BOX_TEXT) {
		return p_rect;
	}
	const BoxId parent = cb.parent;
	if (!cb.style->has_transform() && !(parent != INVALID_BOX && p_tree.boxes[parent].style && p_tree.boxes[parent].style->transform3d().perspective > 0.0f)) {
		return p_rect;
	}
	bool any = false;
	const Matrix4 m = transform_box_matrix(p_tree, p_child, &any);
	if (!any || m.is_identity()) {
		return p_rect;
	}
	Rect2 out;
	for (int i = 0; i < 4; i++) {
		const Vector2 corner(p_rect.position.x + ((i & 1) ? p_rect.size.x : 0.0f), p_rect.position.y + ((i & 2) ? p_rect.size.y : 0.0f));
		Vector2 mapped;
		if (!m.project_plane_point(corner, mapped)) {
			return p_rect;
		}
		out = i == 0 ? Rect2(mapped, Vector2()) : out.expand(mapped);
	}
	return out;
}

// Ink/scrollable overflow of one box in view space (of the box and what is inside it, from what the children's own calls left in
// Box::overflow_ink and Box::hit_ink), the scroll size of a scroll container, and the box's hit_ink. The children are done before it:
// compute_overflow() below walks a subtree that way, and a region layout calls this alone along the ancestors of what it laid out again.
// r_scrolls takes the box when it is a scroll container (null: the caller keeps that list).
Rect2 overflow_of_box(FlowCtx &p_ctx, BoxId p_box, LocalVector<BoxId> *r_scrolls) {
	p_ctx.tree.overflow_boxes++;
	Box &bx = p_ctx.b(p_box);
	Rect2 ink = bx.border_rect;
	for (int i = 0; i < bx.text_fragments.size(); i++) {
		ink = ink.merge(bx.text_fragments[i].rect);
	}
	for (int i = 0; i < bx.inline_fragments.size(); i++) {
		ink = ink.merge(bx.inline_fragments[i].border_rect);
	}
	// Where the box can be hit itself: its border box and the pieces a hit test looks at; a text box, or an empty one, is never hit.
	Rect2 hit_own;
	bool hit_any = false;
	if (bx.type != BOX_TEXT) {
		auto add_hit = [&](const Rect2 &p_rect) {
			if (p_rect.size.x > 0.0f && p_rect.size.y > 0.0f) {
				hit_own = hit_any ? hit_own.merge(p_rect) : p_rect;
				hit_any = true;
			}
		};
		add_hit(bx.border_rect);
		for (int i = 0; i < bx.inline_fragments.size(); i++) {
			add_hit(bx.inline_fragments[i].border_rect);
		}
		for (int i = 0; i < bx.block_fragments.size(); i++) {
			add_hit(bx.block_fragments[i].border_rect);
		}
	}
	Rect2 children_ink, children_hit;
	bool have_children = false;
	bool have_hit_children = false;
	bool scroll_below = false;
	// content-visibility: the contents were not laid out (they have no geometry), and paint containment clips them anyway.
	for (BoxId c = (bx.contents_skipped ? INVALID_BOX : p_ctx.b(p_box).first_child); c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		scroll_below = scroll_below || p_ctx.b(c).scroll_below;
		Rect2 ci = p_ctx.b(c).ink_rect();
		if (p_ctx.b(c).top_layer) {
			continue; // an element in the top layer adds nothing to the scrollable overflow of what it is inside
		}
		ci = transformed_overflow(p_ctx.tree, c, ci);
		if (!have_children) {
			children_ink = ci;
			have_children = true;
		} else {
			children_ink = children_ink.merge(ci);
		}
		const Rect2 kid_hit = p_ctx.b(c).hit_rect();
		if (kid_hit.size.x > 0.0f && kid_hit.size.y > 0.0f) {
			children_hit = have_hit_children ? children_hit.merge(kid_hit) : kid_hit;
			have_hit_children = true;
		}
	}
	Box &bx2 = p_ctx.b(p_box);
	const Vector2 prev_scroll_min = bx2.scroll_min;
	const Vector2 prev_scroll_size = bx2.scroll_size;
	bool clips = bx2.style && bx2.type != BOX_INLINE && bx2.type != BOX_TEXT && bx2.style->clips_contents();
	if (clips && bx2.style && bx2.style->is_scroll_container()) {
		Rect2 pr = bx2.scrollport_rect();
		// The scrollable overflow starts from the scrollport: the border and the scrollbars around it are not scrolled into.
		Rect2 own = pr;
		for (int i = 0; i < bx2.text_fragments.size(); i++) {
			own = own.merge(bx2.text_fragments[i].rect);
		}
		for (int i = 0; i < bx2.inline_fragments.size(); i++) {
			own = own.merge(bx2.inline_fragments[i].border_rect);
		}
		Rect2 all = have_children ? own.merge(children_ink) : own;
		if (p_box != 1) {
			// Chrome adds the container's end padding (the inline end and the block end) to where its in-flow content ends: the margin boxes of
			// the in-flow children, floats included, the lines of inline content, as they lay in the flow (a relative offset or a transform
			// does not move them). Only when that reaches beyond the scrollport does it make the container scroll further.
			Rect2 inflow;
			bool have_inflow = false;
			auto add_inflow = [&](const Rect2 &p_rect) {
				inflow = have_inflow ? inflow.merge(p_rect) : p_rect;
				have_inflow = true;
			};
			for (BoxId c = bx2.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
				const Box &cb = p_ctx.b(c);
				if (cb.top_layer || cb.position_hidden || cb.type == BOX_TEXT || cb.type == BOX_INLINE || cb.inline_level || !cb.style || cb.style->position == POSITION_ABSOLUTE || cb.style->position == POSITION_FIXED) {
					continue;
				}
				// A box wider than its right-to-left container gets a negative margin on its left from the over-constraint (it sits at the
				// right edge and spills to the left); Chrome counts the margin the style gave it, not that one.
				float margin_left = cb.margin.left;
				if (bx2.style->direction == DIRECTION_RTL && margin_left < 0.0f && cb.style->margin[3].kind == Length::FIXED && !cb.style->margin[3].has_percent()) {
					margin_left = MAX(margin_left, cb.style->margin[3].px);
				}
				add_inflow(Rect2(cb.border_rect.position - cb.rare().rel_shift - Vector2(margin_left, cb.margin.top), (cb.border_rect.size + Vector2(margin_left + cb.margin.right, cb.margin.top + cb.margin.bottom)).maxf(0.0f))); // (negative margins can be wider than the box: an empty progress bar's fill)
			}
			for (int i = 0; i < bx2.lines.size(); i++) {
				add_inflow(bx2.lines[i].rect);
			}
			if (have_inflow) {
				// The padding of the box without the room its scrollbars take (that is folded into Box::padding).
				const EdgeSizes pad{ bx2.padding.top - bx2.scrollbar.top, bx2.padding.right - bx2.scrollbar.right, bx2.padding.bottom - bx2.scrollbar.bottom, bx2.padding.left - bx2.scrollbar.left };
				// The physical sides the block end and the inline end are on (Writing Modes 4, 6.1).
				const bool rtl = bx2.style->direction == DIRECTION_RTL;
				int block_end, inline_end;
				switch (bx2.frame) {
					case FRAME_RL:
						block_end = 3;
						inline_end = rtl ? 0 : 2;
						break;
					case FRAME_LR:
						block_end = 1;
						inline_end = rtl ? 0 : 2;
						break;
					case FRAME_SLR:
						block_end = 1;
						inline_end = rtl ? 2 : 0;
						break;
					default:
						block_end = 2;
						inline_end = rtl ? 3 : 1;
						break;
				}
				for (const int side : { block_end, inline_end }) {
					const float amount = (&pad.top)[side];
					switch (side) {
						case 0:
							inflow.position.y -= amount;
							inflow.size.y += amount;
							break;
						case 1:
							inflow.size.x += amount;
							break;
						case 2:
							inflow.size.y += amount;
							break;
						default:
							inflow.position.x -= amount;
							inflow.size.x += amount;
							break;
					}
				}
				all = all.merge(inflow);
			}
		}
		// Vertical text scrolls towards where its lines come from: leftwards when they stack from the right, upwards when they run up.
		const bool rtl = bx2.style->direction == DIRECTION_RTL;
		// (A right-to-left box of the page's own flow does the same: its scroll origin is the right edge, scrollLeft counts from there.)
		const bool to_left = bx2.frame == FRAME_RL || (rtl && bx2.frame == FRAME_H);
		const bool to_top = (bx2.frame == FRAME_SLR && !rtl) || ((bx2.frame == FRAME_RL || bx2.frame == FRAME_LR) && rtl);
		bx2.scroll_min = Vector2(to_left ? MIN(0.0f, all.position.x - pr.position.x) : 0.0f, to_top ? MIN(0.0f, all.position.y - pr.position.y) : 0.0f);
		// Overflow past the origin side is unreachable (a box that scrolls from its right edge cannot be scrolled to what is beyond it).
		const float far_x = to_left ? pr.size.x : all.position.x + all.size.x - pr.position.x;
		const float far_y = to_top ? pr.size.y : all.position.y + all.size.y - pr.position.y;
		bx2.scroll_size = Vector2(MAX(pr.size.x, far_x) - bx2.scroll_min.x, MAX(pr.size.y, far_y) - bx2.scroll_min.y);
		if (r_scrolls) {
			r_scrolls->push_back(p_box);
		}
		scroll_below = true;
	} else {
		bx2.scroll_min = Vector2();
		bx2.scroll_size = Vector2(bx2.scrollport_rect().size.x, bx2.scrollport_rect().size.y);
	}
	if (!p_ctx.tree.damage.full && (bx2.scroll_min != prev_scroll_min || bx2.scroll_size != prev_scroll_size)) {
		p_ctx.tree.damage.mark_self(p_box);
	}
	// A box that clips lets nothing of what is inside it be hit outside it, one that does not can be hit where its children are.
	if ((clips && p_box != 1) || !have_hit_children) { // (a hit test does not clip at the root element: its overflow is the viewport's)
		bx2.hit_ink = hit_any ? hit_own : Rect2();
	} else {
		bx2.hit_ink = hit_any ? hit_own.merge(children_hit) : children_hit;
	}
	if (bx2.hit_ink.size.x > 0.0f && bx2.hit_ink.size.y > 0.0f) {
		bx2.hit_ink = bx2.hit_ink.grow(0.5f); // so that rounding in a merged edge never turns a hit away
	}
	bx2.hit_ink_valid = true;
	bx2.scroll_below = scroll_below;
	bx2.ink_size = bx2.border_rect.size;
	const Rect2 overflow = clips ? ink : (have_children ? ink.merge(children_ink) : ink);
	// Kept relative to the box (Box::overflow_ink): what moves with it stays true.
	bx2.overflow_ink = Rect2(overflow.position - bx2.border_rect.position, overflow.size);
	if (bx2.hit_ink.size.x > 0.0f && bx2.hit_ink.size.y > 0.0f) {
		bx2.hit_ink.position -= bx2.border_rect.position; // (an empty one is nowhere)
	}
	return overflow;
}

// overflow_of_box() for a subtree, the children first.
Rect2 compute_overflow(FlowCtx &p_ctx, BoxId p_box, LocalVector<BoxId> *r_scrolls, bool p_skip_kept = false) {
	if (p_skip_kept) {
		// A subtree the incremental layout answered from its cache is what it was, moved or not, and what it was holds its inks
		// relative to itself: only a scroll container below it (which the list wants) makes it walk again, and a parent that gave the
		// box another size since (a stretched flex item) has to have it counted again. Not inside columns, which cut what is in them.
		const Box &kept = p_ctx.b(p_box);
		if (kept.style && kept.type != BOX_TEXT && kept.style->is_multicol()) {
			p_skip_kept = false;
		} else if (kept.hit_pass == p_ctx.eng.cache_pass && kept.laid_pass != p_ctx.eng.cache_pass && kept.hit_ink_valid && !kept.scroll_below && kept.border_rect.size == kept.ink_size) {
			return kept.ink_rect();
		}
	}
	if (!p_ctx.b(p_box).contents_skipped) { // (content-visibility: the contents were not laid out, and paint containment clips them anyway)
		for (BoxId c = p_ctx.b(p_box).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			(void)compute_overflow(p_ctx, c, r_scrolls, p_skip_kept);
		}
	}
	return overflow_of_box(p_ctx, p_box, r_scrolls);
}

} // namespace

namespace {
void mark_leaking_boxes(FlowCtx &p_ctx, const LayoutTree &p_tree, uint32_t p_pass);
} // namespace

void FlowCtx::layout_everything(const Vector2 &p_viewport) {
	tree.viewport_width = p_viewport.x;
	tree.viewport_height = p_viewport.y;
	build();
	tree.document_scroll_size = p_viewport;
	if (tree.boxes.size() < 2) {
		return;
	}
	eng.phys_viewport = p_viewport;
	assign_frames(); // vertical writing modes: every box gets its frame and the style it is seen with (layout_frame.cpp)
	// (Not with vertical flows or boxes that wait for their anchors: their geometry is turned or placed after the layout.)
	eng.pass_memo = eng.pass_memo && !tree.has_flows && tree.anchored.is_empty();
	if (eng.pass_memo) {
		mark_leaking_boxes(*this, tree, eng.cache_pass); // the subtree of a positioned box's containing block above it cannot be answered
	}
	layout_root(p_viewport);
}

bool FlowCtx::build_for_measure(const Vector2 &p_viewport) {
	tree.viewport_width = p_viewport.x;
	tree.viewport_height = p_viewport.y;
	build();
	tree.document_scroll_size = p_viewport;
	if (tree.boxes.size() < 2) {
		return true;
	}
	eng.phys_viewport = p_viewport;
	assign_frames();
	return !tree.has_flows;
}

namespace {

bool root_style_rtl(FlowCtx &p_ctx) {
	const BoxId root = p_ctx.tree.root();
	return root != INVALID_BOX && p_ctx.b(root).pstyle ? p_ctx.b(root).pstyle->direction == DIRECTION_RTL : false;
}

} // namespace

void FlowCtx::layout_root(const Vector2 &p_viewport_physical) {
	// A root element with a vertical writing-mode makes the initial containing block vertical: the page is laid out in the root's frame,
	// where the viewport is turned, and mapped to the page at the end.
	const uint8_t root_frame = tree.has_flows ? b(0).frame : (uint8_t)FRAME_H;
	const Vector2 p_viewport = frame_vertical(root_frame) ? Vector2(p_viewport_physical.y, p_viewport_physical.x) : p_viewport_physical;
	if (frame_vertical(root_frame)) {
		tree.viewport_width = p_viewport.x;
		tree.viewport_height = p_viewport.y;
	}
	b(0).border_rect = Rect2(0, 0, p_viewport.x, p_viewport.y);
	// The initial containing block is the viewport less the document's scrollbars (the ones that take room).
	b(0).scrollbar = relabel_edges(eng.document_scrollbar_edges(dom), FRAME_H, root_frame);
	const EdgeSizes &doc_bars = b(0).scrollbar;
	const Vector2 icb(MAX(0.0f, p_viewport.x - doc_bars.left - doc_bars.right), MAX(0.0f, p_viewport.y - doc_bars.top - doc_bars.bottom));
	BlockMargins margins;
	bool empty = false;
	FloatContext icb_floats; // the initial block formatting context
	eng.float_ctx = &icb_floats;
	eng.float_origin = Vector2();
	layout_block_children(0, doc_bars.left, 0.0f, icb.x, icb.y, false, false, margins, empty);
	eng.float_ctx = nullptr;
	b(0).border_rect = Rect2(0, 0, p_viewport.x, p_viewport.y);
	// Boxes whose containing block is the initial containing block (and fixed boxes) are placed last, in the final frame.
	layout_positioned(0);
	apply_relative_offsets();
	bool page_mapped = false;
	if (tree.has_flows && frame_vertical(root_frame) && !tree.anchored.is_empty()) {
		// The boxes that wait for their anchors are placed in the page's own frame (anchor_layout.cpp): turn a vertical page first.
		map_frame_subtree(0, frame_to_physical(root_frame, p_viewport));
		tree.viewport_width = p_viewport_physical.x;
		tree.viewport_height = p_viewport_physical.y;
		page_mapped = true;
	}
	layout_anchored(); // the boxes that wait for their anchors' final places
	if (eng.cache_enabled) {
		settle_summaries();
	}
	for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : tree.split_groups) {
		Rect2 u = b(kv.key).border_rect;
		for (BoxId m : kv.value) {
			// getBoundingClientRect() leaves out the empty rectangles after the first (CSSOM View).
			const Rect2 &r = b(m).border_rect;
			if (r.size.x > 0.0f && r.size.y > 0.0f) {
				u = u.merge(r);
			}
		}
		b(kv.key).border_rect = u;
	}
	if (tree.has_flows) {
		// The page is done in the root's frame: turn it into the page's, and give the boxes their physical styles back.
		if (!page_mapped) {
			map_frame_subtree(0, frame_to_physical(root_frame, p_viewport));
			tree.viewport_width = p_viewport_physical.x;
			tree.viewport_height = p_viewport_physical.y;
		}
		restore_frames();
	}
	finish_page(root_frame, p_viewport_physical);
}

void FlowCtx::finish_page(uint8_t p_root_frame, const Vector2 &p_viewport_physical) {
	const uint8_t root_frame = p_root_frame;
	tree.scroll_containers.clear();
	tree.layout_stamp++;
	tree.overflow_boxes = 0;
	// (Only a layout of the page that answers from the cache has subtrees to leave alone; a vertical flow or an anchored box is placed
	// after the geometry the cache held.)
	const bool skip_kept = eng.cache_enabled && !tree.has_flows && tree.anchored.is_empty();
	settle_document_overflow(compute_overflow(*this, 0, &tree.scroll_containers, skip_kept), root_frame, p_viewport_physical);
}

void FlowCtx::finish_regions(const LocalVector<BoxId> &p_tops, uint8_t p_root_frame, const Vector2 &p_viewport_physical, const LocalVector<BoxId> *p_transformed, const LocalVector<SoftRegion> *p_soft) {
	tree.layout_stamp++;
	tree.overflow_boxes = 0;
	// What the boxes above a region read of it that this changes (compute_overflow()): its ink and where it can be hit. (Its border box,
	// relative offset and margins are what they were: a region keeps its size, and its place is its parent's to give.)
	struct Seen {
		Rect2 ink, hit_ink;
	};
	LocalVector<Seen> before;
	auto soft_of = [&](BoxId p_box) -> const SoftRegion * {
		if (p_soft) {
			for (const SoftRegion &r : *p_soft) {
				if (r.box == p_box) {
					return &r;
				}
			}
		}
		return nullptr;
	};
	for (BoxId t : p_tops) {
		const SoftRegion *soft = soft_of(t);
		before.push_back(soft ? Seen{ soft->ink, soft->hit_ink } : Seen{ b(t).ink_rect(), b(t).hit_rect() });
	}
	// The scroll containers inside the regions (and the boxes the rebuild dropped) go from the list: the walk of each region brings its own.
	uint32_t kept = 0;
	for (uint32_t i = 0; i < tree.scroll_containers.size(); i++) {
		const BoxId id = tree.scroll_containers[i];
		bool keep = tree.boxes[id].style && tree.boxes[id].parent != INVALID_BOX;
		for (BoxId a = id; a != INVALID_BOX && keep; a = tree.boxes[a].parent) {
			keep = !p_tops.has(a) || soft_of(a); // (a region that settled its own overflow when it was laid out has its scroll containers in the list)
		}
		if (keep) {
			tree.scroll_containers[kept++] = id;
		}
	}
	tree.scroll_containers.resize(kept);
	for (BoxId t : p_tops) {
		if (!soft_of(t)) {
			(void)compute_overflow(*this, t, &tree.scroll_containers);
		}
	}
	// Then the boxes above them, each from its children's (the ones that did not change are what they were), until one's own ink and hit ink
	// are what they were: nothing higher reads anything else of it. All regions are done first, so a box above two of them sees both.
	for (uint32_t i = 0; i < p_tops.size(); i++) {
		const Box &tb = b(p_tops[i]);
		const Seen &was = before[i];
		bool changed = !(was.ink == tb.ink_rect() && was.hit_ink == tb.hit_rect()) || is_out_of_flow(p_tops[i]) || (p_transformed && p_transformed->has(p_tops[i])); // (a positioned box may have moved)
		for (BoxId a = tb.parent; changed && a != INVALID_BOX; a = b(a).parent) {
			const Rect2 old_ink = b(a).ink_rect(), old_hit = b(a).hit_rect();
			(void)overflow_of_box(*this, a, nullptr);
			changed = !(old_ink == b(a).ink_rect() && old_hit == b(a).hit_rect());
		}
	}
	settle_document_overflow(tree.boxes[0].ink_rect(), p_root_frame, p_viewport_physical);
}

void FlowCtx::settle_document_overflow(const Rect2 &p_ink, uint8_t p_root_frame, const Vector2 &p_viewport_physical) {
	const uint8_t root_frame = p_root_frame;
	tree.overflow_frame = p_root_frame;
	const EdgeSizes &doc_bars = tree.boxes[0].scrollbar; // in the page's frame by now
	const Vector2 physical_icb(MAX(0.0f, p_viewport_physical.x - doc_bars.left - doc_bars.right), MAX(0.0f, p_viewport_physical.y - doc_bars.top - doc_bars.bottom));
	const Rect2 &ink = p_ink;
	// A vertical root's page grows towards where its lines come from (leftwards for vertical-rl): the document scrolls that way too.
	const bool root_rtl = root_style_rtl(*this);
	Vector2 doc_min;
	bool from_right = false, from_bottom = false; // the page scrolls from its right or bottom edge: what is beyond that edge is unreachable
	if (tree.has_flows) {
		if (root_frame == FRAME_RL) {
			doc_min.x = MIN(0.0f, ink.position.x);
			from_right = true;
		}
		if ((root_frame == FRAME_SLR && !root_rtl) || ((root_frame == FRAME_RL || root_frame == FRAME_LR) && root_rtl)) {
			doc_min.y = MIN(0.0f, ink.position.y);
			from_bottom = true;
		}
	}
	if (root_frame == FRAME_H && tree.root() != INVALID_BOX && b(tree.root()).style && b(tree.root()).style->direction == DIRECTION_RTL) {
		doc_min.x = MIN(0.0f, ink.position.x - tree.boxes[0].scrollbar.left); // a right-to-left page scrolls from its right edge
		from_right = true;
	}
	const Vector2 prev_doc_min = tree.boxes[0].scroll_min;
	const Vector2 prev_doc_size = tree.document_scroll_size;
	tree.boxes[0].scroll_min = doc_min;
	tree.document_scroll_size = Vector2(MAX(physical_icb.x, from_right ? physical_icb.x : ink.position.x + ink.size.x - tree.boxes[0].scrollbar.left) - doc_min.x, MAX(physical_icb.y, from_bottom ? physical_icb.y : ink.position.y + ink.size.y) - doc_min.y);
	if (tree.boxes[0].scroll_min != prev_doc_min || tree.document_scroll_size != prev_doc_size) {
		tree.damage.document_scroll_changed = true;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Incremental layout (perf package)
//
// A full layout rebuilds the box tree and lays everything out. When only a few elements changed, the change is confined to
// a region that cannot affect anything outside it, or, when it is not, laid out from the root with the unchanged boxes
// answered from a cache:
//   1. Every node with DIRTY_LAYOUT_SELF (its own style changed in a way that matters to layout, its child list or text
//      changed) names an owner: its parent element, whose child boxes are rebuilt from the DOM. The owner's own style is
//      unchanged, so its box type and place in the tree are too.
//   2. The region root B is the nearest ancestor-or-self of the owner whose size does not depend on its content: a block,
//      flex or grid container that establishes a formatting context, is in flow, has a fixed px width and height, and is
//      not a flex/grid item whose automatic minimum size could read its content. Nothing above B can see a change inside
//      it (its intrinsic contributions are its fixed size), so B is laid out again with the inputs of its last layout and
//      put back where it was. (Boxes inside B are laid out again; clean ones do not use the cache here.)
//   3. When there is no such B (the change sits under content-sized ancestors), or B came out another size, or something
//      could leak out of it (an absolutely positioned box whose containing block is outside B), the layout runs again from
//      the initial containing block with LayoutEngine::cache_enabled: the owner and every ancestor are laid out again, and
//      every other box that is asked for the result it already has (same available space, containing block, forced size and
//      style, see Box::cache_cur) is only translated. The ancestors' own algorithms (block flow with its margin collapsing,
//      flex, grid) run over their children as in a full layout, which is what makes the result the same, and flex and grid
//      containers therefore see every item whatever changed in one of them. The cost is the algorithms of the boxes above
//      the change plus a key comparison per child, not a layout of the page.
//   The cache cannot answer for a subtree with a positioned box below it whose containing block is above it (the containing
//   block places it from the static position the flow gives it), so such subtrees, and the chain above the change, are laid
//   out again. Floats, tables and sticky boxes make the layout a full one, as before: a float reaches across its siblings
//   and a table sizes its columns from every cell.

namespace {

bool length_is_fixed_px(const Length &p_len) {
	return p_len.kind == Length::FIXED && !p_len.has_percent();
}

bool floats_equal_or_both_nan(float p_a, float p_b) {
	return (Math::is_nan(p_a) && Math::is_nan(p_b)) || p_a == p_b;
}

const BoxId BOX_OUTSIDE = INVALID_BOX;

struct CbAssignment {
	BoxId box;
	BoxId cb;
};

// Containing blocks of the positioned boxes below p_root, the way FlowCtx::build() assigns them. Returns false when one of
// them is contained by a box outside the subtree.
bool collect_containing_blocks(FlowCtx &p_ctx, BoxId p_root, LocalVector<CbAssignment> &r_out, BoxId p_outside_abs_cb = BOX_OUTSIDE, BoxId p_outside_fixed_cb = BOX_OUTSIDE) {
	struct Frame {
		BoxId box;
		BoxId abs_cb;
		BoxId fixed_cb;
	};
	LocalVector<Frame> stack;
	stack.push_back({ p_root, p_outside_abs_cb, p_outside_fixed_cb });
	LocalVector<BoxId> kids;
	while (!stack.is_empty()) {
		Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		BoxId abs_cb = f.abs_cb;
		BoxId fixed_cb = f.fixed_cb;
		const Box &bx = p_ctx.b(f.box);
		if (bx.style && bx.type != BOX_TEXT) {
			if (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) {
				const BoxId cb = bx.top_layer ? BOX_OUTSIDE : (bx.style->position == POSITION_ABSOLUTE ? f.abs_cb : f.fixed_cb);
				if (cb == BOX_OUTSIDE) {
					return false;
				}
				r_out.push_back({ f.box, cb });
			}
			if (p_ctx.establishes_positioned_cb(f.box)) {
				abs_cb = f.box;
				if (bx.style->makes_containing_block()) {
					fixed_cb = f.box;
				}
			}
		}
		kids.clear();
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back({ kids[i], abs_cb, fixed_cb });
		}
	}
	return true;
}

// The containing blocks of every absolutely and fixed positioned box, the way FlowCtx::build() assigns them, with each
// containing block's list in tree order.
void assign_containing_blocks(FlowCtx &p_ctx, LayoutTree &r_tree) {
	r_tree.positioned_children.clear();
	struct Frame {
		BoxId box;
		BoxId abs_cb;
		BoxId fixed_cb;
	};
	LocalVector<Frame> stack;
	stack.push_back({ 0, 0, 0 });
	LocalVector<BoxId> kids;
	while (!stack.is_empty()) {
		Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		BoxId abs_cb = f.abs_cb;
		BoxId fixed_cb = f.fixed_cb;
		Box &bx = p_ctx.b(f.box);
		if (f.box != 0 && bx.style && bx.type != BOX_TEXT) {
			if (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) {
				const BoxId cb = bx.top_layer ? 0 : (bx.style->position == POSITION_ABSOLUTE ? f.abs_cb : f.fixed_cb);
				bx.containing_block = cb;
				r_tree.positioned_children[cb].push_back(f.box);
			}
			if (p_ctx.establishes_positioned_cb(f.box)) {
				abs_cb = f.box;
				if (bx.style->makes_containing_block()) {
					fixed_cb = f.box;
				}
			}
		}
		kids.clear();
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back({ kids[i], abs_cb, fixed_cb });
		}
	}
}

// Marks (Box::leak_pass) every box with a positioned box below it whose containing block is above it: such a subtree cannot be
// kept, as its positioned boxes are placed by the containing block's layout, from the static position the flow leaves them.
void mark_leaking_boxes(FlowCtx &p_ctx, const LayoutTree &p_tree, uint32_t p_pass) {
	for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_tree.positioned_children) {
		for (BoxId d : kv.value) {
			for (BoxId a = p_ctx.b(d).parent; a != INVALID_BOX && a != kv.key; a = p_ctx.b(a).parent) {
				p_ctx.b(a).leak_pass = p_pass;
			}
		}
	}
}

// A grid item whose width and height are definite px and whose min/max sizes name no content: the grid (its tracks, its
// automatic minimum contributions, its stretching) reads nothing of what is inside it, except the baseline of an item aligned to
// one. A change inside it cannot reach the grid, so it is a region of its own like a scroll container (GridLayout::contribution()).
bool grid_item_ignores_content(FlowCtx &p_ctx, BoxId p_box) {
	const Box &item = p_ctx.b(p_box);
	if (item.parent == INVALID_BOX || !item.style) {
		return false;
	}
	const Box &grid = p_ctx.b(item.parent);
	if (grid.type != BOX_GRID || !grid.style || grid.inline_level || grid.style->grid().grid_template_columns.subgrid || grid.style->grid().grid_template_rows.subgrid || grid.style->grid().grid_template_columns.masonry || grid.style->grid().grid_template_rows.masonry) {
		return false;
	}
	const ComputedStyle &s = *item.style;
	if (!length_is_fixed_px(s.width) || !length_is_fixed_px(s.height)) {
		return false;
	}
	for (const Length *l : { &s.min_width, &s.min_height, &s.max_width, &s.max_height }) {
		if (l->kind != Length::AUTO && l->kind != Length::NONE && !length_is_fixed_px(*l)) {
			return false;
		}
	}
	auto baseline = [](Alignment p_a) { return p_a == ALIGN_BASELINE || p_a == ALIGN_LAST_BASELINE; };
	const Alignment self = s.align_self.value == ALIGN_AUTO ? grid.style->align_items.value : s.align_self.value;
	const Alignment jself = s.justify_self.value == ALIGN_AUTO ? grid.style->justify_items.value : s.justify_self.value;
	return !baseline(self) && !baseline(jself);
}

// The only item of a one-line row container of fixed size, which it always fills: it grows and shrinks, no minimum or maximum of it
// names its content, and its height is fixed. Whatever is inside it, it ends up with the room there is, as a slider's track does
// in its input: what changes inside it cannot reach the container (the baseline is compared after the layout).
bool flex_item_ignores_content(FlowCtx &p_ctx, BoxId p_box) {
	const Box &item = p_ctx.b(p_box);
	if (item.parent == INVALID_BOX || !item.style) {
		return false;
	}
	const Box &flex = p_ctx.b(item.parent);
	if (flex.type != BOX_FLEX || !flex.style || flex.inline_level || flex.first_child != p_box || flex.last_child != p_box) {
		return false;
	}
	const ComputedStyle &f = *flex.style;
	const ComputedStyle &s = *item.style;
	if (f.flex_direction != FLEX_ROW || f.flex_wrap != FLEX_NOWRAP || !length_is_fixed_px(f.width) || !length_is_fixed_px(f.height)) {
		return false;
	}
	// The container's own size: no parent may read more of it than that.
	const bool flex_is_item = flex.parent != INVALID_BOX && (p_ctx.b(flex.parent).type == BOX_FLEX || p_ctx.b(flex.parent).type == BOX_GRID);
	if (flex_is_item && !(f.overflow_x != OVERFLOW_VISIBLE && f.overflow_y != OVERFLOW_VISIBLE) && !grid_item_ignores_content(p_ctx, item.parent)) {
		return false;
	}
	return s.flex_grow >= 1.0f && s.flex_shrink >= 1.0f && length_is_fixed_px(s.min_width) && s.max_width.kind == Length::NONE && length_is_fixed_px(s.height) && (s.min_height.kind == Length::AUTO || length_is_fixed_px(s.min_height)) && (s.max_height.kind == Length::NONE || length_is_fixed_px(s.max_height)) && s.aspect_ratio == 0.0f && s.writing_mode == f.writing_mode;
}

// Whether a box sits in the content of a multicol container: such a box is moved into its column after it is laid out, so it can
// not be laid out again on its own (the container is: layout_multicol() runs over all of its content).
bool inside_multicol(FlowCtx &p_ctx, BoxId p_box) {
	for (BoxId a = p_ctx.b(p_box).parent; a != INVALID_BOX; a = p_ctx.b(a).parent) {
		const Box &ab = p_ctx.b(a);
		if (ab.style && ab.type == BOX_BLOCK_CONTAINER && ab.style->is_multicol()) {
			return true;
		}
	}
	return false;
}

// Frees the text server resources of a box and resets its slot. The slot stays in the array, unused.
void tombstone_box(LayoutTree &p_tree, BoxId p_id, TextServer *p_ts) {
	Box &bx = p_tree.boxes[p_id];
	if (!p_tree.paragraph_keeps.is_empty()) {
		p_tree.paragraph_keeps.erase(p_id); // (the note of its layout, task 707)
	}
	if (p_ts) {
		for (int f = 0; f < bx.text_fragments.size(); f++) {
			if (bx.text_fragments[f].shaped.is_valid()) {
				paragraph_cache_release(bx.text_fragments[f].shaped);
			}
		}
		paragraph_cache_release(bx.paragraph);
	}
	if (bx.node != INVALID_NODE) {
		NodeBoxMap::ConstIterator it = p_tree.node_to_box.find(bx.node);
		if (it && it->value == p_id) {
			p_tree.node_to_box.remove(it);
		}
	}
	if (bx.containing_block != INVALID_BOX) {
		LocalVector<BoxId> *list = p_tree.positioned_children.getptr(bx.containing_block);
		if (list) {
			list->erase(p_id);
		}
	}
	p_tree.positioned_children.erase(p_id);
	p_tree.dropped_children.erase(p_id);
	p_tree.sticky_boxes.erase(p_id);
	bx = Box();
	p_tree.dead_boxes++;
}

// The boxes of some subtrees, in an order that only their shape decides: what a rebuilt subtree is held against, box for box.
struct SubtreeShape {
	struct Entry {
		BoxId id;
		NodeId node = INVALID_NODE;
		int parent; // index of the parent's entry, or -1 for a root
		uint8_t pseudo;
		bool dropped; // in its parent's LayoutTree::dropped_children, not among its children
	};
	LocalVector<Entry> entries;

	void add(const LayoutTree &p_tree, BoxId p_root, bool p_dropped) {
		const uint32_t from = entries.size();
		const Box &rb = p_tree.boxes[p_root];
		entries.push_back({ p_root, rb.node, -1, (uint8_t)rb.pseudo, p_dropped });
		for (uint32_t i = from; i < entries.size(); i++) {
			const BoxId id = entries[i].id;
			for (BoxId c = p_tree.boxes[id].first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
				entries.push_back({ c, p_tree.boxes[c].node, (int)i, (uint8_t)p_tree.boxes[c].pseudo, false });
			}
			// What the builder left out of its list of children (white space) goes with it.
			if (const LocalVector<BoxId> *dropped = p_tree.dropped_children.getptr(id)) {
				for (BoxId c : *dropped) {
					entries.push_back({ c, p_tree.boxes[c].node, (int)i, (uint8_t)p_tree.boxes[c].pseudo, true });
				}
			}
		}
	}

	bool same_as(const SubtreeShape &p_other) const {
		if (entries.size() != p_other.entries.size()) {
			return false;
		}
		for (uint32_t i = 0; i < entries.size(); i++) {
			const Entry &a = entries[i], &o = p_other.entries[i];
			if (a.node != o.node || a.parent != o.parent || a.pseudo != o.pseudo || a.dropped != o.dropped) {
				return false;
			}
		}
		return true;
	}
};

// Boxes built anew at the end of the tree (from p_first_new on) take the ids of the freed boxes they replace, when they are the same
// boxes one for one: what is kept by box id (the display list's chunks, the painter's buckets) then stays what it was, and the tree does
// not grow with every edit. p_owner is the box they hang from. False, with nothing changed, when the shapes differ.
bool take_freed_ids(LayoutTree &p_tree, BoxId p_owner, const SubtreeShape &p_old, const SubtreeShape &p_new, uint32_t p_first_new) {
	const uint32_t count = p_new.entries.size();
	if (count == 0 || p_tree.boxes.size() - p_first_new != count || !p_tree.split_groups.is_empty() || !p_tree.mc_undo.is_empty() || !p_tree.mc_plan.is_empty() || !p_tree.mc_planned.is_empty() || !p_tree.mc_nested.is_empty() || !p_old.same_as(p_new)) {
		// (what a multi-column layout wrote down of its boxes is by id, and is about the boxes that are gone)
		return false;
	}
	LocalVector<BoxId> ids;
	ids.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		ids[p_new.entries[i].id - p_first_new] = p_old.entries[i].id;
	}
	auto moved = [&](BoxId &r_id) {
		if (r_id != INVALID_BOX && (uint32_t)r_id >= p_first_new) {
			r_id = ids[(uint32_t)r_id - p_first_new];
		}
	};
	auto move_dropped = [&](BoxId p_from, BoxId p_to) {
		LocalVector<BoxId> *dropped = p_tree.dropped_children.getptr(p_from);
		if (!dropped) {
			return;
		}
		LocalVector<BoxId> list(*dropped);
		for (BoxId &d : list) {
			moved(d);
		}
		p_tree.dropped_children.erase(p_from);
		p_tree.dropped_children.insert(p_to, list);
	};
	for (uint32_t i = 0; i < count; i++) {
		const BoxId from = p_first_new + i, to = ids[i];
		Box &bx = p_tree.boxes[to];
		bx = std::move(p_tree.boxes[from]);
		moved(bx.parent);
		moved(bx.first_child);
		moved(bx.last_child);
		moved(bx.next_sibling);
		moved(bx.containing_block);
		moved(bx.split_primary);
		moved(bx.split_tail);
		if (bx.node != INVALID_NODE) {
			BoxId *mapped = p_tree.node_to_box.getptr(bx.node);
			if (mapped && *mapped == from) {
				*mapped = to;
			}
		}
		move_dropped(from, to);
	}
	moved(p_tree.boxes[p_owner].first_child);
	moved(p_tree.boxes[p_owner].last_child);
	move_dropped(p_owner, p_owner);
	p_tree.boxes.resize(p_first_new);
	p_tree.dead_boxes -= count;
	p_tree.reused_boxes += count;
	return true;
}

} // namespace

// Whether an absolutely positioned box can be laid out again alone, whatever size it takes: nothing in the flow reads it, so all that is
// needed is its containing block, which stands, and insets that do not ask where the flow would have put it.
static bool positioned_stands_alone(FlowCtx &p_ctx, const LayoutTree &p_tree, BoxId p_box) {
	const Box &bx = p_ctx.b(p_box);
	if (!bx.style || bx.style->position != POSITION_ABSOLUTE || bx.anonymous || bx.node == INVALID_NODE || bx.top_layer || bx.position_hidden || bx.parent == INVALID_BOX || (bx.type != BOX_BLOCK_CONTAINER && bx.type != BOX_FLEX && bx.type != BOX_GRID)) {
		return false;
	}
	if (p_tree.has_flows || p_tree.has_skipped || !p_tree.anchored.is_empty() || !p_tree.split_groups.is_empty() || bx.has_abspos_cb || bx.style->uses_anchor_positioning()) {
		return false;
	}
	const Length *inset = bx.style->inset;
	if ((inset[0].kind == Length::AUTO && inset[2].kind == Length::AUTO) || (inset[1].kind == Length::AUTO && inset[3].kind == Length::AUTO)) {
		return false;
	}
	if (inset[3].kind == Length::AUTO && bx.style->width.kind != Length::FIXED && (!bx.has_abspos_static || bx.has_static_area)) {
		return false; // a width from the content is limited by the room to the right of where the flow put the box: layout_one_positioned() recorded where, unless a flex or grid container gave it an area (move_box() moves that with the box)
	}
	const BoxId cb = bx.containing_block;
	if (cb == INVALID_BOX || p_ctx.b(cb).type == BOX_INLINE || p_ctx.b(cb).field_parts) {
		return false;
	}
	for (BoxId a = bx.parent; a != cb; a = p_ctx.b(a).parent) {
		if (a == INVALID_BOX || a == 0 || !p_ctx.b(a).style || p_ctx.b(a).type == BOX_INLINE || p_ctx.b(a).style->overflow_x != OVERFLOW_VISIBLE || p_ctx.b(a).style->overflow_y != OVERFLOW_VISIBLE) {
			return a == 0 && cb == 0;
		}
	}
	return true;
}

// Whether a box's width is the same whatever is in it: nothing above takes its size from the content either, up to a box with a width of
// its own. (A block fills its containing block; a float, an inline block, a flex or grid item and a table cell ask their content.)
static bool width_ignores_content(FlowCtx &p_ctx, BoxId p_box) {
	for (BoxId a = p_box; a != 0; a = p_ctx.b(a).parent) {
		if (a == INVALID_BOX) {
			return false;
		}
		const Box &ab = p_ctx.b(a);
		if (!ab.style || ab.type != BOX_BLOCK_CONTAINER || ab.ruby != 0 || ab.orthogonal) {
			return false;
		}
		const ComputedStyle &s = *ab.style;
		if (s.display >= DISPLAY_TABLE && s.display <= DISPLAY_TABLE_CAPTION) {
			return false;
		}
		if (p_ctx.size_axes(a) & CONTAINER_AXIS_INLINE) {
			return true;
		}
		const bool plain_limits = (s.min_width.kind == Length::FIXED || s.min_width.kind == Length::AUTO) && (s.max_width.kind == Length::FIXED || s.max_width.kind == Length::NONE);
		if (!plain_limits || ab.parent == INVALID_BOX) {
			return false;
		}
		const BoxType in = p_ctx.b(ab.parent).type;
		if (in == BOX_FLEX || in == BOX_GRID) {
			return !p_ctx.is_out_of_flow(a) && (in == BOX_FLEX ? flex_item_ignores_content(p_ctx, a) : grid_item_ignores_content(p_ctx, a));
		}
		if (length_is_fixed_px(s.width)) {
			return true;
		}
		if (p_ctx.is_out_of_flow(a) || ab.inline_level || s.float_side != 0 || in != BOX_BLOCK_CONTAINER || (s.width.kind != Length::AUTO && s.width.kind != Length::FIXED)) {
			return false;
		}
	}
	return true;
}

// Whether a box has nothing that its width could move: no content, or one line of one text that does not wrap and starts at the left.
static bool content_ignores_width(FlowCtx &p_ctx, const LayoutTree &p_tree, BoxId p_box) {
	const Box &bx = p_ctx.b(p_box);
	const ComputedStyle &s = *bx.style;
	if (bx.first_child == INVALID_BOX) {
		return bx.lines.is_empty();
	}
	if (!bx.has_inline_children || bx.lines.size() != 1 || !bx.paragraph.is_valid() || !bx.inline_fragments.is_empty() || s.direction != DIRECTION_LTR || (s.text_align != TEXT_ALIGN_START && s.text_align != TEXT_ALIGN_LEFT) || s.text_align_last != TEXT_ALIGN_START || s.misc().text_overflow != TEXT_OVERFLOW_CLIP || s.inherited_text().text_indent.kind != Length::FIXED || s.inherited_text().text_indent.has_percent()) {
		return false;
	}
	if (p_tree.positioned_children.has(p_box)) {
		return false;
	}
	// The chain of inline boxes down to the text. (TextFragment::line_max says that the line is nothing but that.)
	for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).first_child) {
		const Box &cb = p_ctx.b(c);
		if (cb.next_sibling != INVALID_BOX || !cb.style) {
			return false;
		}
		if (cb.type == BOX_TEXT) {
			return cb.text_fragments.size() == 1 && cb.text_fragments[0].line_max >= 0.0f && cb.style->text_wrap_mode == TEXT_NOWRAP;
		}
		if (cb.type != BOX_INLINE || cb.style->position != POSITION_STATIC) {
			return false;
		}
		for (int side = 0; side < 4; side++) {
			if (cb.style->margin[side].has_percent() || cb.style->padding[side].has_percent()) {
				return false;
			}
		}
	}
	return false;
}

// A script wrote another width for the box and nothing else changed about it: a progress bar, a health bar. When neither what is in the
// box nor what is around it can tell, the box gets its width and that is the whole layout. Returns the box whose overflow has to be
// worked out again, or INVALID_BOX (nothing was touched).
static BoxId patch_width(FlowCtx &p_ctx, LayoutTree &r_tree, const Dom &p_dom, BoxId p_box) {
	const Box &bx = p_ctx.b(p_box);
	if (bx.type != BOX_BLOCK_CONTAINER || !bx.style || bx.anonymous || bx.node == INVALID_NODE || bx.parent == INVALID_BOX || bx.parent == 0 || bx.inline_level || bx.ruby != 0 || bx.orthogonal || bx.contents_skipped || bx.forced_width >= 0.0f || bx.pseudo != PSEUDO_ELEMENT_NONE) {
		return INVALID_BOX;
	}
	const ComputedStyle &s = *bx.style;
	if (s.width.kind != Length::FIXED || s.float_side != 0 || (s.min_width.kind != Length::FIXED && s.min_width.kind != Length::AUTO) || (s.max_width.kind != Length::FIXED && s.max_width.kind != Length::NONE) || s.is_multicol() || (s.display >= DISPLAY_TABLE && s.display <= DISPLAY_TABLE_CAPTION) || p_ctx.size_axes(p_box) != 0 || p_ctx.used_aspect_ratio(p_box) > 0.0f || s.margin[1].kind == Length::AUTO || s.margin[3].kind == Length::AUTO) {
		return INVALID_BOX;
	}
	for (NodeId a = p_dom.get(bx.node).parent; a != INVALID_NODE; a = p_dom.get(a).parent) {
		if (p_dom.get(a).dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) {
			return INVALID_BOX; // laid out again with what is above it
		}
	}
	const Box &parent = p_ctx.b(bx.parent);
	float cb_width = 0.0f;
	BoxId top = p_box;
	if (s.position == POSITION_ABSOLUTE) {
		if (s.inset[3].kind != Length::FIXED || s.inset[1].kind != Length::AUTO || !positioned_stands_alone(p_ctx, r_tree, p_box)) {
			return INVALID_BOX;
		}
		const Rect2 cb = p_ctx.positioned_cb_rect(bx.containing_block);
		cb_width = cb.size.x;
	} else {
		if (s.position != POSITION_STATIC || parent.type != BOX_BLOCK_CONTAINER || !parent.style || parent.has_inline_children || parent.style->direction != DIRECTION_LTR || parent.style->is_multicol() || parent.style->text_align >= TEXT_ALIGN_WEBKIT_LEFT || !width_ignores_content(p_ctx, bx.parent)) {
			return INVALID_BOX;
		}
		if (bx.establishes_bfc) {
			// Such a box goes beside the floats that leave it room.
			if (!parent.establishes_bfc) {
				return INVALID_BOX;
			}
			for (BoxId c = parent.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
				if (c != p_box && (!p_ctx.b(c).style || p_ctx.b(c).style->float_side != 0 || p_ctx.b(c).type != BOX_BLOCK_CONTAINER || p_ctx.b(c).first_child != INVALID_BOX)) {
					return INVALID_BOX;
				}
			}
		}
		cb_width = parent.content_rect().size.x;
		top = bx.parent;
	}
	if ((r_tree.has_columns && inside_multicol(p_ctx, p_box)) || !content_ignores_width(p_ctx, r_tree, p_box) || r_tree.positioned_children.has(p_box)) {
		return INVALID_BOX;
	}
	// As layout_block() and layout_one_positioned() have it.
	const float bp_w = bx.border.left + bx.border.right + bx.padding.left + bx.padding.right;
	const float bar_w = bx.scrollbar.left + bx.scrollbar.right;
	const float v = floor_lu(s.width.resolve(cb_width));
	const float border_w = snap_lu(p_ctx.eng.clamp_width(p_box, s.box_sizing == BOX_SIZING_BORDER_BOX ? MAX(v, bp_w) : MAX(v, bar_w) + bp_w - bar_w, cb_width));
	Box &wb = p_ctx.b(p_box);
	wb.border_rect.size.x = border_w;
	if (!wb.lines.is_empty()) {
		wb.lines.write[0].rect.size.x = MAX(0.0f, border_w - bp_w);
	}
	for (BoxId a = p_box; a != INVALID_BOX; a = p_ctx.b(a).parent) {
		p_ctx.b(a).cached_min_content = -1.0f;
		p_ctx.b(a).cached_max_content = -1.0f;
		p_ctx.cache_invalidate(a);
	}
	r_tree.damage.mark_patched(p_box);
	r_tree.width_patches++;
	return top;
}

// A script gave items of a flex row another `flex-grow` and nothing else changed about the row: a slider's thumb between the two spacers that
// share the track, a bar made of flex items. When every item that grows is an empty box that starts from nothing, the row's free space is
// shared out again as FlexLayout::resolve_flexible_lengths() does it, the items move along, and that is the whole layout: the row keeps its
// size, and neither its intrinsic widths nor its baselines read a flex factor. Returns the row, or INVALID_BOX (nothing was touched).
static BoxId patch_grow(FlowCtx &p_ctx, LayoutTree &r_tree, const Dom &p_dom, BoxId p_item) {
	const BoxId row = p_ctx.b(p_item).parent;
	if (row == INVALID_BOX || row == 0) {
		return INVALID_BOX;
	}
	const Box &rb = p_ctx.b(row);
	if (rb.type != BOX_FLEX || !rb.style || rb.anonymous || rb.node == INVALID_NODE || rb.ruby != 0 || rb.orthogonal || rb.contents_skipped || rb.lazy_origin || rb.frame != FRAME_H || rb.view_frame != FRAME_H || rb.has_abspos_cb || r_tree.positioned_children.has(row)) {
		return INVALID_BOX;
	}
	const ComputedStyle &rs = *rb.style;
	if (rs.flex_direction != FLEX_ROW || rs.flex_wrap != FLEX_NOWRAP || rs.direction != DIRECTION_LTR || rs.justify_content.value != ALIGN_NORMAL || rb.scrollbar.left + rb.scrollbar.right != 0.0f) {
		return INVALID_BOX;
	}
	for (NodeId a = rb.node; a != INVALID_NODE; a = p_dom.get(a).parent) {
		if (p_dom.get(a).dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) {
			return INVALID_BOX; // laid out again with what is above it
		}
	}
	const float inner = rb.content_rect().size.x;
	if ((rs.column_gap.kind == Length::FIXED && rs.column_gap.resolve(inner) != 0.0f) || (r_tree.has_columns && inside_multicol(p_ctx, row))) {
		return INVALID_BOX;
	}
	float used = 0.0f; // the margins, and the items that do not grow
	float weights = 0.0f;
	for (BoxId c = rb.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		const Box &cb = p_ctx.b(c);
		if (!cb.style || cb.anonymous || cb.node == INVALID_NODE || cb.type != BOX_BLOCK_CONTAINER || cb.style->position != POSITION_STATIC || cb.style->order != 0 || cb.ruby != 0 || cb.orthogonal || cb.lazy_origin || cb.frame != FRAME_H || cb.view_frame != FRAME_H) {
			return INVALID_BOX;
		}
		const ComputedStyle &s = *cb.style;
		if (s.margin[1].is_auto() || s.margin[3].is_auto()) {
			return INVALID_BOX;
		}
		const Node &n = p_dom.get(cb.node);
		const bool written = n.dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST);
		if (written && n.layout_one_value != LAYOUT_ONE_GROW) {
			return INVALID_BOX;
		}
		used += cb.margin.left + cb.margin.right;
		if (!written && s.flex_grow <= 0.0f) {
			used += cb.border_rect.size.x; // as wide as it was: the row had space left, and has it still
			continue;
		}
		// Nothing in it, and nothing of its own that gives it a width or reads one.
		if (cb.first_child != INVALID_BOX || !cb.lines.is_empty() || cb.border.left + cb.border.right + cb.padding.left + cb.padding.right + cb.scrollbar.left + cb.scrollbar.right != 0.0f || s.aspect_ratio != 0.0f || s.flex_basis.kind != Length::FIXED || s.flex_basis.calc.is_valid() || s.flex_basis.resolve(inner) != 0.0f || s.min_width.kind != Length::FIXED || s.min_width.resolve(inner) != 0.0f || s.max_width.kind != Length::NONE || s.padding[0].has_percent() || s.padding[2].has_percent()) {
			return INVALID_BOX;
		}
		weights += MAX(0.0f, s.flex_grow);
	}
	const float free = inner - used;
	if (!(free > 0.0f)) {
		return INVALID_BOX; // the items shrink, or did
	}
	float rem = weights < 1.0f ? MIN(free, free * weights) : free;
	float rem_weight = weights;
	float at = 0.0f;
	const float left = rb.content_rect().position.x;
	for (BoxId c = rb.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		Box &cb = p_ctx.b(c);
		const float weight = MAX(0.0f, cb.style->flex_grow);
		if (weight > 0.0f || (p_dom.get(cb.node).dirty & DIRTY_LAYOUT_SELF)) {
			float width = 0.0f;
			if (weight > 0.0f && rem_weight > 0.0f) {
				width = snap_lu(rem * weight / rem_weight); // each takes its share of what is left, so that no space is lost to rounding
				rem -= width;
				rem_weight -= weight;
			}
			if (cb.border_rect.size.x != width) {
				cb.border_rect.size.x = width;
				cb.scroll_size.x = cb.scrollport_rect().size.x; // (nothing is in it: as compute_overflow() has it)
				if (cb.last_forced_width >= 0.0f) {
					cb.last_forced_width = width;
				}
				p_ctx.cache_invalidate(c);
			}
		}
		const float x = left + snap_lu(at) + cb.margin.left;
		if (x != cb.border_rect.position.x) {
			p_ctx.eng.move_box(c, Vector2(x - cb.border_rect.position.x, 0.0f));
		}
		at += cb.margin.left + p_ctx.b(c).border_rect.size.x + cb.margin.right;
	}
	r_tree.damage.mark_patched(row);
	r_tree.grow_patches++;
	return row;
}

// Whether an absolute or fixed box may be below a box, which starts or stops being the containing block of it. A large subtree is not
// searched to its end: the layout is asked then.
static bool may_contain_positioned(const FlowCtx &p_ctx, const LayoutTree &p_tree, BoxId p_box) {
	const Box &top = p_tree.boxes[p_box];
	if (top.type == BOX_INLINE || top.type == BOX_TEXT || top.anonymous || top.top_layer || p_tree.positioned_children.has(p_box) || p_tree.dropped_children.has(p_box)) {
		return true;
	}
	LocalVector<BoxId> walk;
	walk.push_back(p_box);
	int seen = 0;
	while (!walk.is_empty()) {
		const Box &bx = p_tree.boxes[walk[walk.size() - 1]];
		walk.resize(walk.size() - 1);
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
			const Box &cb = p_tree.boxes[c];
			if (++seen > 256 || (cb.style && cb.type != BOX_TEXT && (cb.style->position == POSITION_ABSOLUTE || cb.style->position == POSITION_FIXED))) {
				return true;
			}
			walk.push_back(c);
		}
	}
	return false;
}

// Whether a box can be laid out again on its own with the inputs of its last layout, and stand if what its parents read of it comes out
// as it was (task 623): its size, its baselines, its margins as a block (what collapses through it) and its min-content and max-content
// widths. A box in flow with a box of its own and the result of that last layout in the cache, with nothing below it that is positioned
// (what it contains is then all in it) and no float in it or beside it (a float reaches across its siblings). Unlike a region of a fixed
// size, its size comes from its content.
static bool soft_region_ok(FlowCtx &p_ctx, const LayoutTree &p_tree, BoxId p_box) {
	const Box &rb = p_tree.boxes[p_box];
	if (rb.anonymous || rb.node == INVALID_NODE || rb.pseudo != PSEUDO_ELEMENT_NONE || !rb.style || rb.parent == INVALID_BOX || rb.parent == 0) {
		return false;
	}
	if ((rb.type != BOX_BLOCK_CONTAINER && rb.type != BOX_FLEX && rb.type != BOX_GRID) || rb.inline_level) {
		return false;
	}
	if (!rb.cache_cur.valid || rb.cache_cur.key.style != rb.style || rb.cache_cur.float_dependent || rb.cache_cur.key.plan != 0 || rb.contains_float || rb.cache_prev().valid || rb.hfw_valid) {
		return false; // (one that its parent asked for more than one result, or measured at a width, was read for more than the last result)
	}
	if (p_ctx.is_out_of_flow(p_box) || rb.style->float_side != 0 || rb.contents_skipped || rb.ruby != 0 || rb.orthogonal || rb.summary_state || rb.frame != rb.view_frame) {
		return false;
	}
	if (rb.style->is_multicol() || inside_multicol(p_ctx, p_box) || (rb.style->display >= DISPLAY_TABLE && rb.style->display <= DISPLAY_TABLE_CAPTION)) {
		return false; // (columns cut what is in them after it is laid out: layout_multicol() runs over all of its content)
	}
	const Box &parent = p_tree.boxes[rb.parent];
	if (parent.style && (parent.style->is_multicol() || (parent.style->display >= DISPLAY_TABLE && parent.style->display <= DISPLAY_TABLE_CAPTION))) {
		return false;
	}
	return !may_contain_positioned(p_ctx, p_tree, p_box);
}

enum IncrementalStep : uint8_t {
	INC_CONTINUE, // this step is done: the next
	INC_DONE, // the layout is finished
	INC_FULL, // the page is laid out in full (bail() says why)
};

// A partial layout (task 620: this was one 1,400-line function). The members are the state the steps share (what each step found for the next);
// run() calls the steps in order. A step returns INC_CONTINUE to go on, INC_DONE when the layout is finished (a partial one, or nothing to do) and
// INC_FULL, through bail(), when the page has to be laid out in full: the reason is counted in LayoutTree::incremental_bails.
struct IncrementalRun {
	LayoutEngine &eng;
	const Dom &p_dom;
	const StyleResult &p_styles;
	const Vector2 &p_viewport;
	LayoutTree &r_tree;
	FlowCtx *main_ctx = nullptr; // (made once the page is attached: the steps from plan_owners() on)

	// One owner whose boxes are rebuilt, and how.
	struct OwnerPlan {
		NodeId node = INVALID_NODE;
		BoxId box = INVALID_BOX;
		LocalVector<NodeId> children; // the owner's children that are dirty or have a dirty descendant that reaches the owner
		LocalVector<FlowCtx::ChildRebuild> kinds; // how each is rebuilt alone, when it can be
		LocalVector<int> indexes;
		LocalVector<BoxId> gone; // boxes of children the DOM has taken from the owner (its child list changed: Dom::DIRTY_CHILD_LIST)
		bool structural = false; // the owner's child list changed (its own box did not)
		bool full = false; // the owner's boxes are all rebuilt
		bool batch = false; // several children came, went or changed (or one did, and others went): each is handled alone (task 696)
		bool reorder = false; // ... and one of them comes or goes, so the owner's list is put in the DOM's order (every box in it is a plain element box: batch_shape_ok())
	};
	// What a soft candidate was laid out with and what came of it, as it is before anything is rebuilt: the inputs of its last layout (the
	// cache's entry, which the rebuild drops), and the widths its parents last read of it.
	struct SoftPlan {
		CacheEntry old;
		float seen_min = -1.0f;
		float seen_max = -1.0f;
	};

	bool viewport_changed = false;
	LocalVector<NodeId> patched; // the nodes whose change was patched in place
	bool counter_mode = false;
	bool placed_apart = false; // the top layer or anchored boxes: placed against the whole view
	LocalVector<OwnerPlan> plans;
	LocalVector<NodeId> demoted; // nodes whose change of child list could not be taken child by child: they are owned by their parent
	LocalVector<NodeId> changed; // the nodes the DOM listed as dirty, in node order: the owners are found in that order, and the boxes are rebuilt in it
	LocalVector<uint32_t> kept_plans;
	LocalVector<BoxId> kept; // the owners that are rebuilt (the ones that lie below another one's rebuilt boxes are rebuilt with it)
	TextServer *ts = nullptr;
	bool soft_page = false;
	bool confined = true;
	LocalVector<BoxId> regions; // the region root of each kept owner, or INVALID_BOX when it has candidates only
	LocalVector<LocalVector<BoxId>> soft_chains;
	LocalVector<BoxId> geometry_kept; // the boxes of children that keep them with another geometry (task 696): none is a region root or a soft candidate
	HashMap<BoxId, SoftPlan> soft_plans;
	LocalVector<BoxId> tops; // the region roots to lay out, each covering the ones inside it
	LocalVector<BoxId> fresh; // the boxes built here
	bool positioned_changed = false;
	bool had_flows = false;
	uint8_t old_root_frame = (uint8_t)FRAME_H;
	Vector2 turned;
	uint8_t root_frame = (uint8_t)FRAME_H;
	LocalVector<FlowCtx::SoftRegion> soft_done;
	bool soft_abort = false;
	bool done = false; // the regions were laid out and nothing around them moved
	bool region_cache = false;
	LocalVector<FlowCtx::SoftRegion> cached_regions; // the regions laid out with the cache, whose overflow was settled with them
	LocalVector<LocalVector<CbAssignment>> all_cbs;
	bool any_leak = false;

	IncrementalRun(LayoutEngine &p_engine, const Dom &p_d, const StyleResult &p_s, const Vector2 &p_v, LayoutTree &p_t) :
			eng(p_engine), p_dom(p_d), p_styles(p_s), p_viewport(p_v), r_tree(p_t) {}

	// The page is laid out in full, and why.
	IncrementalStep bail(IncrementalBail p_reason) {
		r_tree.incremental_bails[p_reason]++;
		return INC_FULL;
	}

	// Lays the changes out in part; false: the page has to be laid out in full.
	bool run();
	// The cheap reasons a page is laid out in full: no retained layout, a new viewport on a page the cache cannot answer for, too many dropped boxes.
	IncrementalStep check_entry();
	// Whether the document reaches the node (a bind:if element that is false, a row that was taken out, is not).
	bool in_document(NodeId p_node);
	// Step 0: texts that measure the same, widths a script set and transforms that came or went are patched in place, with nothing laid out.
	IncrementalStep patch_in_place();
	// The page-wide reasons a partial layout is ruled out: counters, the top layer and anchored boxes, split inlines, collapsed table borders.
	IncrementalStep check_page_gates();
	// Step 1: the owner of each dirty node, and which of the owner's children each change reaches and how each is rebuilt alone.
	IncrementalStep plan_owners();
	// A page with counters builds the children of an owner that changed in the DOM's order (task 789).
	IncrementalStep order_for_counters();
	// An owner that lies below another one's rebuilt boxes is rebuilt with them.
	IncrementalStep drop_nested_owners();
	// Step 2: the region root of each owner, the soft candidates below it, and what each soft candidate was laid out with.
	IncrementalStep find_regions();
	// The region roots to lay out, each covering the ones inside it.
	void find_tops();
	// Boxes read from afar (the top layer, anchored boxes and what they are placed by) must not be in a region that is laid out alone.
	IncrementalStep check_held_by_regions();
	// Records the boxes a rebuild made, reusing the freed ids where it can.
	bool built(BoxId p_owner, const SubtreeShape &p_old, const SubtreeShape &p_new, uint32_t p_first_new);
	// Takes a subtree out: its boxes are tombstoned, and a positioned one among them is noted.
	void doom(BoxId p_root, SubtreeShape &r_shape, bool p_dropped = false);
	// The owner's boxes are all rebuilt.
	void rebuild_all_children(uint32_t ki);
	// Only the children the change reaches get new boxes; the others keep theirs and what the layout cache holds for them.
	void rebuild_changed_children(uint32_t ki);
	// Rebuilds one owner's boxes, then drops the intrinsic sizes and layouts above it up to its region root.
	IncrementalStep rebuild_owner(uint32_t ki);
	// Step 3: rebuild the owners' boxes. This cannot be undone: from here a failure is a full layout.
	IncrementalStep rebuild_owners();
	// What the new boxes may not be (they would reach across their siblings, which the cache cannot see).
	IncrementalStep check_fresh_boxes();
	// Writing modes: the page is turned back into its frames, every box gets its frame, and a page that cannot be settled is laid out in full.
	IncrementalStep settle_frames();
	// Step 4a (task 623): each owner's nearest box whose size comes from its content is laid out again with the inputs it had; when it comes out the same, nothing above it is touched.
	IncrementalStep lay_out_soft_regions();
	// The containing blocks of the positioned boxes in each region (a box whose containing block is the initial one leaves the region).
	void collect_region_cbs();
	// A region inside another is laid out with it: the layouts between the two are dropped too.
	void drop_covered_layouts();
	// The lists of the containing blocks inside each region are forgotten and filled again in tree order.
	void file_positioned_children();
	// Lays each region root out again; a root that comes out another size (or another baseline) makes the page be laid out around it.
	void lay_out_region_roots();
	// Step 4: lay the confined regions out again.
	IncrementalStep lay_out_regions();
	// Step 5: not confined (or a region changed size): the page from the initial containing block, the unchanged boxes from the cache.
	IncrementalStep lay_out_full_page();
	// The overflow, scrolling and regions of what was laid out are settled.
	IncrementalStep finish_layout();
};

IncrementalStep IncrementalRun::check_entry() {
	if (!r_tree.incremental_enabled || !r_tree.retained || r_tree.boxes.size() < 2 || r_tree.retained_epoch != p_styles.styles.epoch()) {
		return bail(INCREMENTAL_BAIL_NOT_RETAINED);
	}
	// A new viewport: the page is laid out again from the initial containing block, and every box that is asked for what it was asked last
	// time (the viewport is in the keys of the ones that read it: the root's available space, a percentage height, a fixed box's
	// containing block) answers from its cache. A page in a vertical writing mode, or with the boxes that read the whole view, is laid out in full.
	viewport_changed = r_tree.retained_viewport != p_viewport;
	if (viewport_changed && (r_tree.has_flows || r_tree.has_skipped || r_tree.has_cv_auto)) {
		return bail(INCREMENTAL_BAIL_VIEWPORT_FLOWS);
	}
	if (r_tree.dead_boxes > 512 && r_tree.dead_boxes * 2 > r_tree.boxes.size()) {
		return bail(INCREMENTAL_BAIL_DEAD_BOXES); // Compact with a full layout.
	}
	return INC_CONTINUE;
}

bool IncrementalRun::in_document(NodeId p_node) {
	for (NodeId a = p_node; a != INVALID_NODE; a = p_dom.get(a).parent) {
		if (a == 0) {
			return true;
		}
	}
	return false;
}

IncrementalStep IncrementalRun::patch_in_place() {
	// 0. Texts whose line measures the same with the new text: the glyphs are swapped in place, and nothing around them can tell.
	// That holds whatever else the page has, so it comes before what rules a partial layout out.
	if (!viewport_changed && !r_tree.has_flows) {
		eng.attach(r_tree, p_dom, p_styles);
		FlowCtx ctx(eng);
		bool others = false;
		// What places a box by another one's size, or scrolls with it, is worked out for the whole page.
		const bool widths = r_tree.regional_overflow && p_dom.get_top_layer().is_empty() && r_tree.top_layer.is_empty() && !r_tree.has_anchored && !r_tree.has_sticky && !r_tree.has_skipped && r_tree.split_groups.is_empty() && !r_tree.has_collapsed_tables;
		LocalVector<BoxId> width_tops;
		LocalVector<BoxId> grown_rows; // flex rows whose free space was shared out again
		LocalVector<BoxId> transformed; // a transform came or went, and no box below is placed by it
		for (const NodeId id : p_dom.get_dirty_nodes()) {
			const Node &n = p_dom.get(id);
			if (id == 0 || n.type == NODE_FREE || !(n.dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) || !in_document(id)) {
				continue;
			}
			if (n.type == NODE_ELEMENT && n.layout_one_value == LAYOUT_ONE_WIDTH && widths) {
				NodeBoxMap::ConstIterator wide = r_tree.node_to_box.find(id);
				const BoxId top = wide ? patch_width(ctx, r_tree, p_dom, wide->value) : INVALID_BOX;
				if (top != INVALID_BOX) {
					patched.push_back(id);
					if (!width_tops.has(top)) {
						width_tops.push_back(top);
					}
					continue;
				}
			}
			if (n.type == NODE_ELEMENT && n.layout_one_value == LAYOUT_ONE_GROW && widths) {
				NodeBoxMap::ConstIterator item = r_tree.node_to_box.find(id);
				// The items of a row are written together (a slider's two spacers): the first of them does the row.
				const BoxId parent = item ? ctx.b(item->value).parent : INVALID_BOX;
				const bool row_done = parent != INVALID_BOX && grown_rows.has(parent);
				const BoxId top = row_done || !item ? parent : patch_grow(ctx, r_tree, p_dom, item->value);
				if (top != INVALID_BOX) {
					patched.push_back(id);
					if (!row_done) {
						grown_rows.push_back(top);
						if (!width_tops.has(top)) {
							width_tops.push_back(top);
						}
					}
					continue;
				}
			}
			if (n.type == NODE_ELEMENT && n.layout_containing_only && r_tree.regional_overflow && !r_tree.has_sticky && !r_tree.has_skipped) {
				NodeBoxMap::ConstIterator turned_box = r_tree.node_to_box.find(id);
				if (turned_box && !may_contain_positioned(ctx, r_tree, turned_box->value)) {
					r_tree.damage.mark_self(turned_box->value);
					patched.push_back(id);
					transformed.push_back(turned_box->value);
					r_tree.transform_patches++;
					if (!width_tops.has(turned_box->value)) {
						width_tops.push_back(turned_box->value);
					}
					continue;
				}
			}
			NodeBoxMap::ConstIterator it = n.type == NODE_TEXT ? r_tree.node_to_box.find(id) : NodeBoxMap::ConstIterator();
			if (it && n.parent != INVALID_NODE && !(p_dom.get(n.parent).dirty & DIRTY_LAYOUT_SELF) && ctx.patch_text(it->value)) {
				patched.push_back(id);
			} else {
				others = true;
			}
		}
		if (!width_tops.is_empty()) {
			ctx.finish_regions(width_tops, ctx.b(0).frame, p_viewport, &transformed);
		}
		if (!others && !patched.is_empty()) {
			r_tree.last_layout_regional = true; // what the last layout left of the page stands, all of it
			r_tree.last_regions.clear();
			return INC_DONE;
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::check_page_gates() {
	// A counter's value depends on the whole document before it. A page with counters of its own is laid out in part when the counters at
	// every element are known (LayoutTree::counter_states): a rebuilt subtree starts from them, and is checked against what it left (task 745).
	// (A page with no counters of its own that has numbered lists knows the counters of its lists alone, and is laid out in part as it always was when
	// that is not so: counter_mode is then what lets a list item that comes, goes or changes be laid out in part, task 789.)
	counter_mode = r_tree.counters_tracked() && !r_tree.counters_exotic && p_dom.get_top_layer().is_empty() && r_tree.top_layer_nodes.is_empty();
	if ((r_tree.counters_author || r_tree.counters_exotic) && !counter_mode) {
		return bail(INCREMENTAL_BAIL_COUNTERS);
	}
	// The top layer and anchored boxes are placed against the whole view, and against boxes anywhere on the page. A change that a region
	// confines moves nothing outside it, so they stand, unless the region holds one of them or an anchor (below).
	placed_apart = !p_dom.get_top_layer().is_empty() || !r_tree.top_layer_nodes.is_empty() || r_tree.has_anchored;
	if (placed_apart) {
		bool same = p_dom.get_top_layer().size() == r_tree.top_layer_nodes.size();
		uint32_t at = 0;
		for (const NodeId n : p_dom.get_top_layer()) {
			same = same && r_tree.top_layer_nodes[at++] == n;
		}
		if (!same || viewport_changed || r_tree.has_flows || r_tree.has_skipped || (r_tree.has_anchored && r_tree.has_sticky)) {
			return bail(INCREMENTAL_BAIL_TOP_LAYER);
		}
	}
	// Inlines split around blocks reach across siblings: partial layout cannot prove them unchanged.
	if (!r_tree.split_groups.is_empty()) {
		return bail(INCREMENTAL_BAIL_SPLIT_GROUPS);
	}
	// Collapsed table borders are resolved for a whole table from the cells' styles, and a cell's border is part of what its cached layout holds.
	if (r_tree.has_collapsed_tables) {
		return bail(INCREMENTAL_BAIL_COLLAPSED_TABLES);
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::plan_owners() {
	FlowCtx &ctx = *main_ctx;
	// 1. Owners of the dirty nodes, and which of the owner's children each of them reaches.
	// Nodes whose change of child list could not be taken child by child: they are owned by their parent, as a change of their own box is.
	// The nodes the DOM listed as dirty (not every node of the document), in node order: the owners are found in that order, and the boxes
	// are rebuilt in it.
	for (const NodeId id : p_dom.get_dirty_nodes()) {
		const Node &n = p_dom.get(id);
		if (id != 0 && n.type != NODE_FREE && (n.dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) && !patched.has(id) && in_document(id)) {
			changed.push_back(id);
		}
	}
	changed.sort();
	for (bool again = true; again;) {
		again = false;
		plans.clear();
		for (const NodeId i : changed) {
			const Node &n = p_dom.get(i);
			// A node whose child list changed (and nothing else about its own box) is the owner of what came and went; one that needs its own
			// box rebuilt has its parent as the owner.
			const bool child_list_only = !(n.dirty & DIRTY_LAYOUT_SELF) && !demoted.has((NodeId)i);
			NodeId owner = child_list_only ? (NodeId)i : n.parent;
			NodeId cur = child_list_only ? INVALID_NODE : (NodeId)i; // the child of the owner that the change is below, or is
			while (true) {
				if (owner == INVALID_NODE || owner == 0) {
					return bail(INCREMENTAL_BAIL_NO_OWNER);
				}
				const Node &on = p_dom.get(owner);
				// (An element whose geometry alone changed keeps its boxes, so what changed below it is its own to rebuild: its parent only has it laid out again.)
				if (((on.dirty & DIRTY_LAYOUT_SELF) && !ctx.can_keep_boxes(owner)) || demoted.has(owner)) {
					cur = owner;
					owner = on.parent; // Its own box may change: its parent rebuilds it.
					continue;
				}
				NodeBoxMap::ConstIterator it = r_tree.node_to_box.find(owner);
				if (!it) {
					cur = owner;
					owner = on.parent;
					continue;
				}
				const Box &ob = r_tree.boxes[it->value];
				if (ob.anonymous || (ob.type != BOX_BLOCK_CONTAINER && ob.type != BOX_FLEX && ob.type != BOX_GRID)) {
					cur = owner;
					owner = on.parent;
					continue;
				}
				break;
			}
			int at = -1;
			for (uint32_t pi = 0; pi < plans.size(); pi++) {
				if (plans[pi].node == owner) {
					at = pi;
					break;
				}
			}
			if (at < 0) {
				OwnerPlan np;
				np.node = owner;
				np.box = r_tree.node_to_box[owner];
				plans.push_back(np);
				at = plans.size() - 1;
			}
			if (cur != INVALID_NODE && !plans[at].children.has(cur)) {
				plans[at].children.push_back(cur);
			}
			if (child_list_only && owner == (NodeId)i) {
				plans[at].structural = true;
			}
		}
		if (plans.is_empty() && !viewport_changed) {
			return INC_DONE; // Nothing in the layout changed.
		}
		// How each owner is rebuilt: only the children the change reaches, when each of them can be built apart, else all of them.
		for (OwnerPlan &pl : plans) {
			if (pl.structural) {
				ctx.find_gone_children(pl.box, pl.gone);
				if (pl.gone.is_empty() && pl.children.is_empty()) {
					pl.full = true; // (a change that left no box to find, such as a child inside an anonymous box: not one to take on trust)
					continue;
				}
				if (!pl.gone.is_empty() && pl.children.is_empty()) {
					// Children went and none came: the boxes of the ones that went are taken out.
					int index = -1;
					if (ctx.plan_child_rebuild(pl.box, INVALID_NODE, true, index, &pl.gone) != FlowCtx::CHILD_REBUILD_REMOVE) {
						pl.full = true;
					}
					continue;
				}
			}
			pl.batch = r_tree.batch_children_enabled && (pl.children.size() > 1 || (!pl.children.is_empty() && !pl.gone.is_empty()));
			for (NodeId c : pl.children) {
				int index = -1;
				const FlowCtx::ChildRebuild kind = ctx.plan_child_rebuild(pl.box, c, pl.children.size() == 1 || pl.batch, index, pl.gone.is_empty() ? nullptr : &pl.gone, pl.batch);
				if (kind == FlowCtx::CHILD_REBUILD_NO) {
					pl.full = true;
					break;
				}
				pl.kinds.push_back(kind);
				pl.indexes.push_back(index);
			}
			if (pl.structural && pl.gone.is_empty() && !pl.full) {
				// The child list changed, and no box of a child that went was found: what went may be a part of inline content or white space, which
				// only a rebuild of the owner takes out. Only when every box in the owner is a plain element box is there nothing of the kind.
				LocalVector<BoxId> all_kids;
				ctx.get_child_boxes(pl.box, all_kids);
				for (BoxId k : all_kids) {
					bool plain = ctx.b(k).node != INVALID_NODE;
					plain = plain && !ctx.b(k).anonymous && ctx.b(k).pseudo == PSEUDO_ELEMENT_NONE && !ctx.b(k).inline_level;
					if (!plain) {
						pl.full = true;
						break;
					}
				}
			}
			if (pl.batch && !pl.full) {
				// One list of boxes comes of all of them: every box that stays must be a plain element box, in the DOM's order.
				bool shape = !pl.gone.is_empty();
				for (FlowCtx::ChildRebuild k : pl.kinds) {
					shape = shape || k == FlowCtx::CHILD_REBUILD_INSERT || k == FlowCtx::CHILD_REBUILD_REMOVE;
				}
				if (shape && !ctx.batch_shape_ok(pl.box, pl.children, pl.kinds, pl.gone)) {
					pl.full = true;
				}
				pl.reorder = shape;
			}
		}
		for (const OwnerPlan &pl : plans) {
			bool fails = pl.full;
			for (FlowCtx::ChildRebuild k : pl.kinds) {
				fails = fails || k == FlowCtx::CHILD_REBUILD_REPLACE || k == FlowCtx::CHILD_REBUILD_NOTHING;
			}
			if (pl.structural && fails) {
				demoted.push_back(pl.node);
				again = true;
			}
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::order_for_counters() {
	// A page with counters builds the children of an owner that changed in the DOM's order: each starts where the one before it left off (task 789).
	if (counter_mode) {
		for (OwnerPlan &pl : plans) {
			if (pl.full || pl.children.size() < 2) {
				continue;
			}
			HashMap<NodeId, uint32_t> ordinal;
			uint32_t next_ordinal = 0;
			for (NodeId c = p_dom.get(pl.node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				ordinal[c] = next_ordinal++;
			}
			struct Placed {
				uint32_t ordinal = 0;
				uint32_t k = 0;
				bool operator<(const Placed &p_other) const { return ordinal < p_other.ordinal; }
			};
			LocalVector<Placed> order;
			for (uint32_t k = 0; k < pl.children.size(); k++) {
				const uint32_t *at = ordinal.getptr(pl.children[k]);
				order.push_back({ at ? *at : UINT32_MAX, k });
			}
			order.sort();
			LocalVector<NodeId> children;
			LocalVector<FlowCtx::ChildRebuild> kinds;
			LocalVector<int> indexes;
			for (const Placed &placed : order) {
				children.push_back(pl.children[placed.k]);
				kinds.push_back(pl.kinds[placed.k]);
				indexes.push_back(pl.indexes[placed.k]);
			}
			pl.children = children;
			pl.kinds = kinds;
			pl.indexes = indexes;
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::drop_nested_owners() {
	FlowCtx &ctx = *main_ctx;
	// Drop an owner that lies below another one's rebuilt boxes: it is rebuilt with them.
	LocalVector<BoxId> full_boxes, rebuilt_boxes;
	for (const OwnerPlan &pl : plans) {
		if (pl.full) {
			full_boxes.push_back(pl.box);
		} else {
			for (uint32_t k = 0; k < pl.children.size(); k++) {
				NodeBoxMap::ConstIterator it = r_tree.node_to_box.find(pl.children[k]);
				if (it && pl.kinds[k] != FlowCtx::CHILD_REBUILD_INSERT && pl.kinds[k] != FlowCtx::CHILD_REBUILD_KEEP) {
					rebuilt_boxes.push_back(it->value);
				}
			}
		}
	}
	for (uint32_t pi = 0; pi < plans.size(); pi++) {
		bool nested = rebuilt_boxes.has(plans[pi].box);
		for (BoxId a = ctx.b(plans[pi].box).parent; a != INVALID_BOX && !nested; a = ctx.b(a).parent) {
			nested = full_boxes.has(a) || rebuilt_boxes.has(a);
		}
		if (!nested) {
			kept_plans.push_back(pi);
		}
	}
	for (uint32_t pi : kept_plans) {
		kept.push_back(plans[pi].box);
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::find_regions() {
	FlowCtx &ctx = *main_ctx;
	ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	// 2. The region root of each owner: the nearest box that is isolated (see above). When some owner has none, the change is
	// not confined and the page is laid out from the initial containing block with the cache.
	// A box whose size comes from its content is no region root, yet it can be tried before the climb goes further (task 623): laid out
	// again with the inputs it had, it may come out the size it was (and with the baselines and intrinsic widths it had), and then nothing
	// above it can tell. Those are the soft candidates of an owner, the nearest first, below its region root when it has one.
	soft_page = r_tree.soft_regions_enabled && !placed_apart && !r_tree.has_flows && !r_tree.has_sticky && !r_tree.has_skipped && !r_tree.has_cv_auto && r_tree.regional_overflow && !viewport_changed && r_tree.anchored.is_empty();
	confined = true;
	soft_chains.resize(kept.size());
	// The boxes of children that keep them with another geometry (task 696): laid out again with the new style by what is above them, so none is a
	// region root or a soft candidate itself, whatever it is made of (a region is laid out with the inputs it had).
	for (const OwnerPlan &pl : plans) {
		for (uint32_t k = 0; !pl.full && k < pl.kinds.size(); k++) {
			NodeBoxMap::ConstIterator it = pl.kinds[k] == FlowCtx::CHILD_REBUILD_KEEP ? r_tree.node_to_box.find(pl.children[k]) : NodeBoxMap::ConstIterator();
			if (it) {
				geometry_kept.push_back(it->value);
			}
		}
	}
	for (uint32_t ki = 0; ki < kept.size(); ki++) {
		const BoxId ob = kept[ki];
		BoxId root = ob;
		bool found = false;
		while (true) {
			if (root == INVALID_BOX || root == 0) {
				break;
			}
			const Box &rb = ctx.b(root);
			if (geometry_kept.has(root)) {
				root = rb.parent;
				continue;
			}
			const bool filler = rb.parent != INVALID_BOX && ctx.b(rb.parent).type == BOX_FLEX && flex_item_ignores_content(ctx, root);
			bool isolated = !rb.anonymous && rb.node != INVALID_NODE && (rb.type == BOX_BLOCK_CONTAINER || rb.type == BOX_FLEX || rb.type == BOX_GRID) && !rb.inline_level && rb.establishes_bfc && rb.has_last_input && rb.style && !ctx.is_out_of_flow(root) && rb.style->float_side == 0 && (filler || length_is_fixed_px(rb.style->width) || (eng.size_axes(root) & CONTAINER_AXIS_INLINE)) && (length_is_fixed_px(rb.style->height) || (eng.size_axes(root) & CONTAINER_AXIS_BLOCK));
			isolated = isolated && !inside_multicol(ctx, root) && !(rb.style->display >= DISPLAY_TABLE && rb.style->display <= DISPLAY_TABLE_CAPTION);
			if (isolated && rb.parent != INVALID_BOX && (ctx.b(rb.parent).type == BOX_FLEX || ctx.b(rb.parent).type == BOX_GRID)) {
				// An item's automatic minimum size reads its content unless it is a scroll container, or a grid item of definite size
				// (the grid reads such an item's size alone, GridLayout::contribution()).
				isolated = (rb.style->overflow_x != OVERFLOW_VISIBLE && rb.style->overflow_y != OVERFLOW_VISIBLE) || filler || grid_item_ignores_content(ctx, root);
			}
			if (isolated || (positioned_stands_alone(ctx, r_tree, root) && !inside_multicol(ctx, root))) {
				found = true;
				break;
			}
			if (soft_page && soft_region_ok(ctx, r_tree, root)) {
				soft_chains[ki].push_back(root);
			}
			root = rb.parent;
		}
		if (!found && soft_chains[ki].is_empty()) {
			confined = false;
			break;
		}
		regions.push_back(found ? root : INVALID_BOX);
	}
	if (confined) {
		for (const LocalVector<BoxId> &chain : soft_chains) {
			for (BoxId c : chain) {
				SoftPlan plan;
				plan.old = ctx.b(c).cache_cur;
				plan.seen_min = ctx.b(c).seen_min_content;
				plan.seen_max = ctx.b(c).seen_max_content;
				soft_plans[c] = plan;
			}
		}
	}
	// The region roots to lay out, each covering the ones inside it. A region inside another is covered by it.
	if (confined) {
		find_tops();
	}
	return INC_CONTINUE;
}

void IncrementalRun::find_tops() {
	FlowCtx &ctx = *main_ctx;
	tops.clear();
	for (BoxId r : regions) {
		if (r == INVALID_BOX) {
			continue;
		}
		bool nested = false;
		for (BoxId other : regions) {
			if (other == r || other == INVALID_BOX) {
				continue;
			}
			for (BoxId a = ctx.b(r).parent; a != INVALID_BOX && !nested; a = ctx.b(a).parent) {
				nested = a == other;
			}
		}
		if (!nested && !tops.has(r)) {
			tops.push_back(r);
		}
	}
}

IncrementalStep IncrementalRun::check_held_by_regions() {
	FlowCtx &ctx = *main_ctx;
	if (placed_apart) {
		if (!confined) {
			return bail(INCREMENTAL_BAIL_PLACED_APART_UNCONFINED);
		}
		// The boxes that are read from afar: in the top layer, anchored, and whatever an anchored box can be placed by.
		auto held = [&](BoxId p_box) {
			for (BoxId a = p_box; a != INVALID_BOX; a = ctx.b(a).parent) {
				if (tops.has(a)) {
					return true;
				}
			}
			return false;
		};
		for (const LayoutTree::TopLayerEntry &e : r_tree.top_layer) {
			if (held(e.box)) {
				return bail(INCREMENTAL_BAIL_TOP_LAYER_IN_REGION);
			}
		}
		for (const BoxId id : r_tree.anchored) {
			if (held(id)) {
				return bail(INCREMENTAL_BAIL_ANCHORED_IN_REGION);
			}
			const NodeId node = ctx.b(id).node;
			const NodeId implicit = node != INVALID_NODE && node != 0 ? p_dom.get_implicit_anchor(node) : INVALID_NODE;
			NodeBoxMap::ConstIterator it = implicit != INVALID_NODE ? r_tree.node_to_box.find(implicit) : NodeBoxMap::ConstIterator();
			if (it && held(it->value)) {
				return bail(INCREMENTAL_BAIL_ANCHOR_IN_REGION);
			}
		}
		if (r_tree.has_anchored) {
			for (const KeyValue<StringName, LocalVector<BoxId>> &kv : r_tree.anchor_index) {
				for (const BoxId id : kv.value) {
					if (held(id)) {
						return bail(INCREMENTAL_BAIL_ANCHOR_INDEX_IN_REGION);
					}
				}
			}
		}
	}
	return INC_CONTINUE;
}

bool IncrementalRun::built(BoxId p_owner, const SubtreeShape &p_old, const SubtreeShape &p_new, uint32_t p_first_new) {
	const bool taken = take_freed_ids(r_tree, p_owner, p_old, p_new, p_first_new);
	if (taken) {
		for (const SubtreeShape::Entry &e : p_old.entries) {
			fresh.push_back(e.id);
		}
	} else {
		for (uint32_t i = p_first_new; i < r_tree.boxes.size(); i++) {
			fresh.push_back(i);
		}
	}
	return taken;
}

void IncrementalRun::doom(BoxId p_root, SubtreeShape &r_shape, bool p_dropped) {
	FlowCtx &ctx = *main_ctx;
	const uint32_t from = r_shape.entries.size();
	r_shape.add(r_tree, p_root, p_dropped);
	// Children first would be neater; order does not matter to tombstone_box().
	for (uint32_t i = from; i < r_shape.entries.size(); i++) {
		const BoxId d = r_shape.entries[i].id;
		const Box &db = ctx.b(d);
		if (db.style && db.type != BOX_TEXT && (db.style->position == POSITION_ABSOLUTE || db.style->position == POSITION_FIXED)) {
			positioned_changed = true;
		}
		tombstone_box(r_tree, d, ts);
	}
}

void IncrementalRun::rebuild_all_children(uint32_t ki) {
	FlowCtx &ctx = *main_ctx;
	const BoxId ob = kept[ki];
	r_tree.owner_rebuilds++;
	auto list_children = [&](LocalVector<BoxId> &r_first) {
		for (BoxId c = ctx.b(ob).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			r_first.push_back(c);
		}
		const uint32_t in_tree = r_first.size();
		if (const LocalVector<BoxId> *dropped = r_tree.dropped_children.getptr(ob)) {
			for (BoxId c : *dropped) {
				r_first.push_back(c);
			}
		}
		return in_tree;
	};
	LocalVector<BoxId> first;
	const uint32_t in_tree = list_children(first);
	r_tree.dropped_children.erase(ob);
	SubtreeShape old_shape;
	for (uint32_t i = 0; i < first.size(); i++) {
		doom(first[i], old_shape, i >= in_tree);
	}
	{
		// The owner may have been a root of inline content: its lines and paragraph belong to the children just freed.
		Box &owner_box = ctx.b(ob);
		owner_box.lines.clear();
		if (ts) {
			paragraph_cache_release(owner_box.paragraph);
		}
		owner_box.paragraph = RID();
	}
	const uint32_t first_new = r_tree.boxes.size();
	ctx.rebuild_children(ob);
	SubtreeShape new_shape;
	LocalVector<BoxId> now;
	const uint32_t now_in_tree = list_children(now);
	for (uint32_t i = 0; i < now.size(); i++) {
		new_shape.add(r_tree, now[i], i >= now_in_tree);
	}
	built(ob, old_shape, new_shape, first_new);
	r_tree.damage.structural = true;
	r_tree.damage.mark_subtree(ob);
}

void IncrementalRun::rebuild_changed_children(uint32_t ki) {
	FlowCtx &ctx = *main_ctx;
	const BoxId ob = kept[ki];
	OwnerPlan &plan = plans[kept_plans[ki]];
	// Only the children the change reaches get new boxes; the others keep theirs (and what the layout cache holds for them). A child
	// whose geometry alone changed keeps its own boxes as well, and has its layout dropped (task 696).
	bool any_shape = !plan.gone.is_empty();
	for (FlowCtx::ChildRebuild kind : plan.kinds) {
		any_shape = any_shape || kind != FlowCtx::CHILD_REBUILD_KEEP;
	}
	if (any_shape) {
		r_tree.child_rebuilds++;
		r_tree.damage.structural = true;
	}
	if (plan.batch) {
		r_tree.child_batches++;
	}
	r_tree.damage.mark_self(ob);
	LocalVector<BoxId> kids;
	ctx.get_child_boxes(ob, kids);
	LocalVector<BoxId> olds;
	for (uint32_t k = 0; k < plan.children.size(); k++) {
		NodeBoxMap::ConstIterator it = r_tree.node_to_box.find(plan.children[k]);
		olds.push_back(it && plan.kinds[k] != FlowCtx::CHILD_REBUILD_INSERT && plan.kinds[k] != FlowCtx::CHILD_REBUILD_NOTHING ? it->value : INVALID_BOX);
	}
	// An empty element keeps its box, made new in place: it is not taken out and built.
	LocalVector<bool> renewed;
	uint32_t renewed_count = 0;
	renewed.resize(olds.size());
	for (uint32_t k = 0; k < olds.size(); k++) {
		renewed[k] = plan.kinds[k] == FlowCtx::CHILD_REBUILD_REPLACE && ctx.renew_empty_child(ob, plan.children[k], olds[k]);
		if (renewed[k]) {
			renewed_count++;
			fresh.push_back(olds[k]);
			r_tree.renewed_boxes++;
			r_tree.child_kind_counts[0]++;
			r_tree.damage.mark_subtree(olds[k]);
		} else if (plan.kinds[k] == FlowCtx::CHILD_REBUILD_KEEP) {
			// The boxes stay as they are; what was laid out of them is no longer so (the style may have changed in place, and so keep its
			// address), and nothing above may answer for them from the cache.
			renewed_count++;
			Box &kb = ctx.b(olds[k]);
			ctx.cache_invalidate(olds[k]);
			kb.cached_min_content = -1.0f;
			kb.cached_max_content = -1.0f;
			if (kb.style) {
				for (uint64_t f = 1; f < 4; f++) {
					r_tree.frame_views.erase((uint64_t)(uintptr_t)kb.style | f);
				}
			}
			r_tree.geometry_keeps++;
			r_tree.damage.mark_subtree(olds[k]);
		}
	}
	LocalVector<SubtreeShape> old_shapes;
	old_shapes.resize(olds.size());
	for (uint32_t k = 0; k < olds.size(); k++) {
		if (olds[k] != INVALID_BOX && !renewed[k] && plan.kinds[k] != FlowCtx::CHILD_REBUILD_KEEP) {
			doom(olds[k], old_shapes[k]);
		}
	}
	// The children the DOM took away (their indexes below count the list without them). What each did to the counters goes with it (task 789).
	if (counter_mode) {
		for (BoxId g : plan.gone) {
			NodeId prev = INVALID_NODE;
			for (int i = (int)kids.size() - 1; i >= 0; i--) {
				if (kids[i] != g) {
					continue;
				}
				for (int j = i - 1; j >= 0 && prev == INVALID_NODE; j--) {
					const Box &pb = ctx.b(kids[j]);
					if (!plan.gone.has(kids[j]) && !pb.anonymous && pb.pseudo == PSEUDO_ELEMENT_NONE && pb.node != INVALID_NODE && p_dom.is_alive(pb.node) && p_dom.get(pb.node).parent == plan.node && p_dom.get(pb.node).type == NODE_ELEMENT) {
						prev = pb.node;
					}
				}
				break;
			}
			const NodeId gone_node = ctx.b(g).node;
			if (gone_node == INVALID_NODE || (p_dom.is_alive(gone_node) && in_document(gone_node))) {
				ctx.counters_failed = true; // (an element that is alive may be somewhere else in the document: its states are for another place)
			} else {
				ctx.counters_gone(gone_node, plan.node, prev);
			}
		}
	}
	for (BoxId g : plan.gone) {
		SubtreeShape gone;
		doom(g, gone);
		kids.erase(g);
		r_tree.child_kind_counts[1]++;
	}
	LocalVector<BoxId> now_boxes; // the box each changed child has when this is done
	now_boxes.resize(olds.size());
	for (uint32_t k = 0; k < olds.size(); k++) {
		now_boxes[k] = renewed[k] || plan.kinds[k] == FlowCtx::CHILD_REBUILD_KEEP ? olds[k] : INVALID_BOX;
	}
	// What a child left (or took away) is not what the ones after it saw: the ones that show it are built again, as children of their own after the
	// rest (their states moved with the change, see counters_settle()). p_k: the child just built (-1: the ones that went), those after it in the
	// plan are built later from the states that have moved.
	HashMap<NodeId, int> child_at;
	for (uint32_t c = 0; c < plan.children.size() && counter_mode; c++) {
		child_at[plan.children[c]] = (int)c;
	}
	uint32_t owner_children = 0; // (counted when the first follower comes)
	bool owner_is_most = false; // the owner holds most of the page's boxes
	auto take_followers = [&](int p_k) {
		if (ctx.counters_followers.is_empty()) {
			return;
		}
		LocalVector<NodeId> followers(ctx.counters_followers);
		ctx.counters_followers.clear();
		if (owner_children == 0) {
			for (BoxId c = r_tree.boxes[ob].first_child; c != INVALID_BOX; c = r_tree.boxes[c].next_sibling) {
				owner_children++;
			}
			// The boxes of the owner against the boxes of the page (a walk of a few nanoseconds a box, against a layout of microseconds).
			auto count = [&](BoxId p_root) {
				uint32_t n = 0;
				LocalVector<BoxId> todo;
				todo.push_back(p_root);
				while (!todo.is_empty()) {
					const BoxId at = todo[todo.size() - 1];
					todo.resize(todo.size() - 1);
					n++;
					for (BoxId c = r_tree.boxes[at].first_child; c != INVALID_BOX; c = r_tree.boxes[c].next_sibling) {
						todo.push_back(c);
					}
				}
				return n;
			};
			owner_is_most = count(ob) * 2 > count(0);
		}
		// Most of the owner to be built again, and the owner most of the page (a row put in near the top of a long list): the walk, the plan and the
		// rebuild of each cost more than the full layout, which does the same for everything. A small list on a big page is built alone (task 789).
		if (owner_is_most && owner_children >= 16 && (plan.children.size() + followers.size()) * 2 > owner_children) {
			ctx.counters_failed = true;
			return;
		}
		for (const NodeId f : followers) {
			const int *found = child_at.getptr(f);
			if (found) {
				const int at = *found;
				if (at > p_k && plan.kinds[at] != FlowCtx::CHILD_REBUILD_KEEP) {
					continue;
				}
				ctx.counters_failed = true;
				return;
			}
			const NodeBoxMap::ConstIterator fit = r_tree.node_to_box.find(f);
			if (!fit) {
				continue; // (no box: nothing of it shows the counter)
			}
			int findex = -1;
			// (An element whose geometry alone changed once says KEEP: it is built again all the same, its text changes.)
			const FlowCtx::ChildRebuild how = ctx.plan_child_rebuild(ob, f, true, findex, nullptr, true);
			bool nested = how != FlowCtx::CHILD_REBUILD_REPLACE && how != FlowCtx::CHILD_REBUILD_KEEP;
			for (const BoxId other : kept) {
				for (BoxId a = other; a != INVALID_BOX && !nested; a = ctx.b(a).parent) {
					nested = a == fit->value; // (another owner's boxes lie in it: they are built with it)
				}
			}
			if (nested) {
				ctx.counters_failed = true;
				return;
			}
			child_at[f] = (int)plan.children.size();
			plan.children.push_back(f);
			plan.kinds.push_back(FlowCtx::CHILD_REBUILD_REPLACE);
			plan.indexes.push_back(-1);
			olds.push_back(fit->value);
			renewed.push_back(false);
			old_shapes.push_back(SubtreeShape());
			now_boxes.push_back(INVALID_BOX);
			r_tree.damage.structural = true; // (its old boxes are taken out when its turn comes: the ones before it read where it stands)
		}
	};
	const uint32_t planned = olds.size(); // (the children the change itself reaches: the ones after are followers)
	if (counter_mode) {
		take_followers(-1);
	}
	for (uint32_t k = 0; k < olds.size(); k++) {
		const FlowCtx::ChildRebuild kind = plan.kinds[k];
		if (k >= planned) {
			doom(olds[k], old_shapes[k]);
		}
		if (kind == FlowCtx::CHILD_REBUILD_NOTHING || kind == FlowCtx::CHILD_REBUILD_KEEP || renewed[k]) {
			continue;
		}
		r_tree.child_kind_counts[kind == FlowCtx::CHILD_REBUILD_REPLACE ? 0 : (kind == FlowCtx::CHILD_REBUILD_REMOVE ? 1 : 2)]++;
		BoxId nb = INVALID_BOX;
		if (kind == FlowCtx::CHILD_REBUILD_REMOVE && counter_mode) {
			ctx.counters_removed(plan.children[k]);
		}
		if (kind != FlowCtx::CHILD_REBUILD_REMOVE) {
			const uint32_t first_new = r_tree.boxes.size();
			nb = ctx.rebuild_child(ob, plan.children[k], kind == FlowCtx::CHILD_REBUILD_INSERT);
			SubtreeShape new_shape;
			if (nb != INVALID_BOX) {
				new_shape.add(r_tree, nb, false);
			}
			if (built(ob, old_shapes[k], new_shape, first_new)) {
				nb = olds[k];
			}
			r_tree.damage.mark_subtree(nb);
		}
		now_boxes[k] = nb;
		if (counter_mode) {
			take_followers((int)k);
			if (ctx.counters_failed) {
				break;
			}
		}
		if (plan.reorder) {
			continue; // (the list is made once, below)
		}
		if (kind == FlowCtx::CHILD_REBUILD_REPLACE) {
			for (uint32_t i = 0; i < kids.size(); i++) {
				if (kids[i] == olds[k]) {
					kids[i] = nb;
					break;
				}
			}
		} else if (kind == FlowCtx::CHILD_REBUILD_REMOVE) {
			kids.remove_at(plan.indexes[k]);
		} else {
			kids.insert(plan.indexes[k], nb);
		}
	}
	const bool same_list = renewed_count == olds.size() && plan.gone.is_empty(); // the owner keeps every box it has
	if (!same_list && !ctx.counters_failed) {
		if (plan.reorder) {
			ctx.order_child_boxes(ob, plan.children, now_boxes, kids);
		}
		ctx.set_child_boxes(ob, kids);
	}
}

IncrementalStep IncrementalRun::rebuild_owner(uint32_t ki) {
	FlowCtx &ctx = *main_ctx;
	const BoxId ob = kept[ki];
	OwnerPlan &plan = plans[kept_plans[ki]];
	if (plan.full) {
		rebuild_all_children(ki);
	} else {
		rebuild_changed_children(ki);
	}
	if (!ctx.counters_followers.is_empty()) {
		ctx.counters_failed = true; // (what shows the counter that changed is in the boxes of another owner, or was not taken)
	}
	if (r_tree.counters_exotic || (r_tree.counters_author && (!counter_mode || r_tree.counter_states->lists_only)) || ctx.counters_failed) {
		return bail(INCREMENTAL_BAIL_COUNTERS_REBUILD); // The rebuilt part brought counters in, or changed what the rest of the page reads of them.
	}
	// Intrinsic sizes of the owner and of every ancestor up to the root depend on what changed. So do the heights measured
	// for them and the layouts they cached, up to the region root (a confined change cannot be seen above it).
	const BoxId stop = !confined ? INVALID_BOX : (!soft_chains[ki].is_empty() ? soft_chains[ki][0] : regions[ki]);
	bool below_stop = true;
	for (BoxId a = ob; a != INVALID_BOX; a = ctx.b(a).parent) {
		Box &ab = ctx.b(a);
		ab.cached_min_content = -1.0f;
		ab.cached_max_content = -1.0f;
		if (below_stop) {
			ctx.cache_invalidate(a);
		}
		if (a == stop) {
			below_stop = false;
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::rebuild_owners() {
	for (uint32_t ki = 0; ki < kept.size(); ki++) {
		const IncrementalStep step = rebuild_owner(ki);
		if (step != INC_CONTINUE) {
			return step;
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::check_fresh_boxes() {
	FlowCtx &ctx = *main_ctx;
	// What the new boxes may not be (they would reach across their siblings, which the cache cannot see).
	for (const BoxId i : fresh) {
		const Box &nb = r_tree.boxes[i];
		if (nb.style) {
			// The style a box is seen with in a frame is a copy made once per style and frame: this style may have changed in place.
			for (uint64_t f = 1; f < 4; f++) {
				r_tree.frame_views.erase((uint64_t)(uintptr_t)nb.style | f);
			}
		}
		if (!nb.style || nb.type == BOX_TEXT) {
			continue;
		}
		if (nb.style->position == POSITION_ABSOLUTE || nb.style->position == POSITION_FIXED) {
			positioned_changed = true;
		}
		if (nb.style->uses_anchor_positioning()) {
			return bail(INCREMENTAL_BAIL_NEW_ANCHOR_POSITIONING);
		}
		if (nb.style->position == POSITION_STICKY) {
			r_tree.has_sticky = true;
			r_tree.sticky_boxes.push_back(i);
		}
		if (nb.style->border_collapse && (nb.style->display == DISPLAY_TABLE || nb.style->display == DISPLAY_INLINE_TABLE)) {
			return bail(INCREMENTAL_BAIL_NEW_COLLAPSED_TABLE);
		}
	}
	if (!r_tree.split_groups.is_empty()) {
		return bail(INCREMENTAL_BAIL_SPLIT_GROUPS_REBUILD);
	}
	if (positioned_changed) {
		r_tree.damage.positioned_changed = true;
	}

	if (placed_apart) {
		for (const BoxId id : fresh) {
			const Box &fb = ctx.b(id);
			if (fb.style && fb.type != BOX_TEXT && (!fb.style->scroll_anchor().anchor_names.is_empty() || fb.style->uses_anchor_positioning() || fb.top_layer)) {
				return bail(INCREMENTAL_BAIL_NEW_ANCHOR_OUTSIDE); // A new anchor may be the one an anchored box outside looks for.
			}
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::settle_frames() {
	FlowCtx &ctx = *main_ctx;
	// Writing modes: the page was turned into its frame at the end of the last layout. Turn it back, and give every box (the new
	// ones too) its frame and the style it is seen with; what a layout run in a frame left is what the cache holds.
	had_flows = r_tree.has_flows;
	old_root_frame = had_flows ? ctx.b(0).frame : (uint8_t)FRAME_H;
	turned = p_viewport;
	if (had_flows && frame_vertical(old_root_frame)) {
		turned = Vector2(p_viewport.y, p_viewport.x);
		ctx.map_frame_subtree(0, frame_to_physical(old_root_frame, turned).inverse());
	}
	if (ctx.assign_frames()) {
		if (positioned_changed || ctx.b(0).frame != old_root_frame) {
			return bail(INCREMENTAL_BAIL_FRAME_CHANGED); // a positioned box came or went (its frame is its containing block's), or the page's own flow changed
		}

		for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : r_tree.positioned_children) {
			if (kv.key != 0 && !kv.value.is_empty()) {
				return bail(INCREMENTAL_BAIL_POSITIONED_IN_FRAME); // a positioned box inside another one's frame is placed from there: laid out in full (a 253 leftover)
			}
		}
		for (uint32_t i = 1; i < r_tree.boxes.size(); i++) {
			const Box &rb = r_tree.boxes[i];
			if (rb.style && rb.type != BOX_TEXT && rb.style->position == POSITION_RELATIVE) {
				for (BoxId a = rb.parent; a != INVALID_BOX && a != 0; a = r_tree.boxes[a].parent) {
					if (r_tree.boxes[a].frame_root) {
						return bail(INCREMENTAL_BAIL_RELATIVE_IN_FRAME); // its offset is applied in the frame of the box of another flow that holds it, which a kept subtree cannot tell (a 253 leftover)
					}
				}
			}
		}
		eng.phys_viewport = p_viewport;
	} else if (frame_vertical(old_root_frame)) {
		return bail(INCREMENTAL_BAIL_FLOW_TURNED);
	}
	root_frame = ctx.b(0).frame;
	if (frame_vertical(root_frame)) {
		r_tree.viewport_width = turned.x;
		r_tree.viewport_height = turned.y;
	}
	if (confined && r_tree.has_flows) {
		for (BoxId root : tops) {
			// A region is laid out in the frame its parent sees it in, and what is left of the page is in the root's: they must be the same.
			if (ctx.b(root).view_frame != root_frame) {
				confined = false;
			}
		}
	}

	if (had_flows || r_tree.has_flows) {
		r_tree.damage.mark_full();
	}
	if (viewport_changed) {
		confined = false; // nothing is confined to a region when the page itself got another size
		r_tree.viewport_width = p_viewport.x;
		r_tree.viewport_height = p_viewport.y;
		r_tree.document_scroll_size = p_viewport;
		eng.phys_viewport = p_viewport;
		r_tree.damage.mark_self(0);
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::lay_out_soft_regions() {
	FlowCtx &ctx = *main_ctx;
	// 4a. The soft candidates (task 623): each owner's nearest box whose size comes from its content is laid out again with the inputs it
	// had. When it comes out the size it was, with the same baselines and the same min-content and max-content widths, what is above it
	// reads the same and is not touched. Otherwise the next candidate is tried, then the owner's region root, and without one the page
	// is laid out from the initial containing block as before.
	soft_abort = false;
	{
		bool any_soft = false;
		for (const LocalVector<BoxId> &chain : soft_chains) {
			any_soft = any_soft || !chain.is_empty();
		}
		const bool soft_possible = confined && any_soft && !r_tree.has_flows && !r_tree.has_skipped && !positioned_changed && !viewport_changed && !had_flows;
		for (uint32_t ki = 0; ki < kept.size() && confined && any_soft; ki++) {
			const LocalVector<BoxId> &chain = soft_chains[ki];
			if (chain.is_empty()) {
				continue;
			}
			bool settled = false;
			BoxId tried = INVALID_BOX; // the last candidate laid out, which came out another size
			// (Two tries: a size that changed climbs through every content-sized box above, so the third box that comes out another size is
			// not worth laying out alone before the page is laid out from the top, which lays it out again.)
			// A box that came out another size twice in a row is skipped for the next two edits of it, then tried again: an edit that always
			// changes the size would lay it out alone for nothing every time.
			bool skip = false;
			if (soft_possible && ctx.b(chain[0]).soft_misses >= 2) {
				ctx.b(chain[0]).soft_misses--;
				skip = true;
			}
			for (uint32_t ci = 0; soft_possible && !skip && !settled && ci < chain.size() && ci < 2; ci++) {
				const BoxId cand = chain[ci];
				// A candidate that an earlier owner's attempt covered (it is inside a box laid out above) stands with that one.
				bool covered = false;
				for (const FlowCtx::SoftRegion &d : soft_done) {
					for (BoxId a = cand; a != INVALID_BOX && !covered; a = ctx.b(a).parent) {
						covered = a == d.box;
					}
				}
				if (covered) {
					settled = true;
					break;
				}
				// What stands between the box laid out last and this one is laid out again with it.
				for (BoxId a = tried; a != INVALID_BOX; a = ctx.b(a).parent) { // (the box tried before too: measuring the next one left what is inside it as it measured it)
					ctx.cache_invalidate(a);
					ctx.b(a).cached_min_content = -1.0f;
					ctx.b(a).cached_max_content = -1.0f;
					if (a == cand) {
						break;
					}
				}
				// Every owner below it has its layouts dropped up to it: the box is laid out with the changes of all of them.
				for (const BoxId other : kept) {
					bool below = false;
					for (BoxId a = other; a != INVALID_BOX && !below; a = ctx.b(a).parent) {
						below = a == cand;
					}
					for (BoxId a = other; below && a != INVALID_BOX; a = ctx.b(a).parent) {
						ctx.cache_invalidate(a);
						ctx.b(a).cached_min_content = -1.0f;
						ctx.b(a).cached_max_content = -1.0f;
						if (a == cand) {
							break;
						}
					}
				}
				Box &rb = ctx.b(cand);
				const SoftPlan &plan = soft_plans[cand];
				const LayoutCacheKey &key = plan.old.key;
				const Vector2 old_size = rb.border_rect.size;
				const Rect2 was_ink = rb.ink_rect(), was_hit = rb.hit_rect();
				const EdgeSizes margin_before = rb.margin;
				// The widths its parents read of it, taken first as they are when a parent asks (before it is laid out): measuring leaves the
				// boxes inside as they were measured, and the layout that follows puts them right.
				const float now_min = plan.seen_min >= 0.0f ? ctx.intrinsic_border_width(cand, INTRINSIC_MIN) : -1.0f;
				const float now_max = plan.seen_max >= 0.0f ? ctx.intrinsic_border_width(cand, INTRINSIC_MAX) : -1.0f;
				ctx.b(cand).forced_width = key.forced_width;
				ctx.b(cand).forced_height = key.forced_height;
				eng.cache_pass++;
				eng.height_memo.clear();
				eng.step5_hits.clear();
				r_tree.damage.limit = MAX(LayoutDamage::MIN_LIMIT, r_tree.boxes.size() / 5);
				const uint32_t summary_start = eng.summary_boxes.size();
				// A box that does not make a formatting context of its own is laid out among the floats of the one it is in: there are none (its
				// last layout was not beside any), and none comes of it (checked below).
				FloatContext no_floats;
				eng.float_ctx = rb.establishes_bfc ? nullptr : &no_floats;
				eng.float_origin = Vector2();
				eng.cache_enabled = true;
				eng.layout_box(cand, key.space, key.cb_width, key.cb_height);
				ctx.apply_relative_offsets(cand);
				ctx.settle_summaries(summary_start);
				eng.cache_enabled = false;
				eng.float_ctx = nullptr;
				Box &after = ctx.b(cand);
				after.margin = margin_before;
				after.forced_width = -1.0f;
				after.forced_height = -1.0f;
				for (const LayoutEngine::Step5Hit &hit : eng.step5_hits) {
					const Box &hb = ctx.b(hit.box);
					if (hb.hit_pass == eng.cache_pass && hb.border_rect.position != hit.pre_pos) {
						r_tree.damage.mark_subtree(hit.box);
					}
				}
				eng.step5_hits.clear();
				for (uint32_t i = summary_start; i < eng.summary_boxes.size(); i++) {
					if (ctx.b(eng.summary_boxes[i]).summary_state) {
						soft_abort = true; // (settle_summaries() lays each of them out again: this is a guard)
					}
				}
				if (soft_abort) {
					break;
				}
				// The overflow of what was laid out (a subtree the cache kept is not walked again).
				{
					uint32_t kept_scrolls = 0;
					for (uint32_t i = 0; i < r_tree.scroll_containers.size(); i++) {
						const BoxId id = r_tree.scroll_containers[i];
						bool keep = r_tree.boxes[id].style && r_tree.boxes[id].parent != INVALID_BOX;
						for (BoxId a = id; a != INVALID_BOX && keep; a = r_tree.boxes[a].parent) {
							keep = a != cand;
						}
						if (keep) {
							r_tree.scroll_containers[kept_scrolls++] = id;
						}
					}
					r_tree.scroll_containers.resize(kept_scrolls);
					(void)compute_overflow(ctx, cand, &r_tree.scroll_containers, true);
				}
				// What its parents read of it: the entry its layout left in the cache holds the size, the baselines and the margins it reports.
				const CacheEntry &now = after.cache_cur;
				bool same = now.valid && !now.float_dependent && !after.contains_float && after.border_rect.size == old_size && now.size == plan.old.size && floats_equal_or_both_nan(now.first_baseline, plan.old.first_baseline) && floats_equal_or_both_nan(now.last_baseline, plan.old.last_baseline) && now.through == plan.old.through;
				for (int m = 0; m < 4 && same; m++) {
					same = now.margins[m] == plan.old.margins[m];
				}
				if (same && plan.seen_min >= 0.0f) {
					same = now_min == plan.seen_min;
				}
				if (same && plan.seen_max >= 0.0f) {
					same = now_max == plan.seen_max;
				}
				if (same) {
					soft_done.push_back({ cand, was_ink, was_hit });
					settled = true;
					r_tree.soft_region_layouts++;
					ctx.b(cand).soft_misses = 0;
				} else {
					r_tree.soft_region_climbs++;
					tried = cand;
					ctx.b(cand).soft_misses = MIN(3, ctx.b(cand).soft_misses + 1);
				}
			}
			if (soft_abort) {
				break;
			}
			if (settled) {
				regions[ki] = INVALID_BOX; // nothing above the candidate was touched, and no region root is laid out for this owner
			} else if (regions[ki] == INVALID_BOX) {
				confined = false;
			} else if (tried != INVALID_BOX) {
				// The region root is laid out in full: what stands between it and the last candidate has its layouts dropped.
				for (BoxId a = ctx.b(tried).parent; a != INVALID_BOX; a = ctx.b(a).parent) {
					ctx.cache_invalidate(a);
					ctx.b(a).cached_min_content = -1.0f;
					ctx.b(a).cached_max_content = -1.0f;
					if (a == regions[ki]) {
						break;
					}
				}
			} else {
				// Not tried at all: the region root's chain is as the first rebuild left it, up to the first candidate only.
				for (BoxId a = ctx.b(chain[0]).parent; a != INVALID_BOX; a = ctx.b(a).parent) {
					ctx.cache_invalidate(a);
					ctx.b(a).cached_min_content = -1.0f;
					ctx.b(a).cached_max_content = -1.0f;
					if (a == regions[ki]) {
						break;
					}
				}
			}
		}
		if (soft_abort) {
			return bail(INCREMENTAL_BAIL_SOFT_ABORT); // (a full layout)
		}
		if (confined) {
			find_tops();
			// A soft region inside a region root that is laid out is laid out with it.
			uint32_t kept_soft = 0;
			for (uint32_t i = 0; i < soft_done.size(); i++) {
				bool inside = false;
				for (BoxId t : tops) {
					for (BoxId a = soft_done[i].box; a != INVALID_BOX && !inside; a = ctx.b(a).parent) {
						inside = a == t;
					}
				}
				if (!inside) {
					soft_done[kept_soft++] = soft_done[i];
				}
			}
			soft_done.resize(kept_soft);
		}
	}
	return INC_CONTINUE;
}

void IncrementalRun::collect_region_cbs() {
	FlowCtx &ctx = *main_ctx;
	// An absolutely positioned box in a region whose containing block is the initial containing block (a tooltip in a slot) does
	// not leave the region: the region lays out the place the flow leaves it (its static position), and the box is laid out
	// against the initial containing block once the region is done, as layout_root() does at the end of a full layout. That holds
	// only when no box above the region is positioned or makes a containing block (a relative offset would move it, a transform
	// would contain it), and in a page of one flow with no skipped contents.
	any_leak = false;
	for (BoxId root : tops) {
		bool icb_contains = !r_tree.has_flows && !r_tree.has_skipped;
		for (BoxId a = ctx.b(root).parent; a != INVALID_BOX && a != 0 && icb_contains; a = ctx.b(a).parent) {
			icb_contains = !ctx.establishes_positioned_cb(a) && !(ctx.b(a).style && (ctx.b(a).style->makes_containing_block() || ctx.b(a).style->position != POSITION_STATIC));
		}
		LocalVector<CbAssignment> cbs;
		const bool positioned_root = ctx.st(root).position == POSITION_ABSOLUTE;
		if (!collect_containing_blocks(ctx, root, cbs, positioned_root ? ctx.b(root).containing_block : (icb_contains ? 0 : BOX_OUTSIDE), icb_contains && !positioned_root ? 0 : BOX_OUTSIDE)) {
			done = false;
			positioned_changed = true;
			break;
		}
		if (positioned_root) {
			cbs.remove_at(0); // the root itself, which stays in the list it is in
		}
		for (const CbAssignment &a : cbs) {
			if (a.cb == 0) {
				if (ctx.st(a.box).uses_anchor_positioning()) {
					done = false; // placed against its anchors when everything else is: a full layout
				}
				any_leak = true;
			}
		}
		all_cbs.push_back(cbs);
	}
	if (!done) {
		positioned_changed = true;
	} else if (any_leak) {
		// The list of the initial containing block holds boxes of regions and boxes of the rest of the page: all of them, in tree order.
		assign_containing_blocks(ctx, r_tree);
	}
}

void IncrementalRun::drop_covered_layouts() {
	FlowCtx &ctx = *main_ctx;
	if (region_cache) {
		// A region inside another is laid out with it, and what stands between the two is on the way from the change to the top: its layouts
		// are dropped too, or the top would answer for the whole subtree from the cache (the chains were dropped up to each owner's own region).
		for (const BoxId ob : kept) {
			BoxId covering = INVALID_BOX;
			for (BoxId a = ob; a != INVALID_BOX && covering == INVALID_BOX; a = ctx.b(a).parent) {
				covering = tops.has(a) ? a : INVALID_BOX;
			}
			for (BoxId a = ob; covering != INVALID_BOX && a != INVALID_BOX; a = ctx.b(a).parent) {
				ctx.cache_invalidate(a);
				ctx.b(a).cached_min_content = -1.0f;
				ctx.b(a).cached_max_content = -1.0f;
				if (a == covering) {
					break;
				}
			}
		}
	}
}

void IncrementalRun::file_positioned_children() {
	FlowCtx &ctx = *main_ctx;
	for (uint32_t ti = 0; ti < tops.size() && done && !any_leak; ti++) {
		const BoxId root = tops[ti];
		const LocalVector<CbAssignment> &cbs = all_cbs[ti];
		// Forget the lists of the containing blocks inside the region, then fill them in tree order.
		LocalVector<BoxId> walk;
		walk.push_back(root);
		while (!walk.is_empty()) {
			BoxId id = walk[walk.size() - 1];
			walk.resize(walk.size() - 1);
			r_tree.positioned_children.erase(id);
			for (BoxId c = ctx.b(id).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				walk.push_back(c);
			}
		}
		for (const CbAssignment &a : cbs) {
			ctx.b(a.box).containing_block = a.cb;
			r_tree.positioned_children[a.cb].push_back(a.box);
		}
	}
}

void IncrementalRun::lay_out_region_roots() {
	FlowCtx &ctx = *main_ctx;
	for (uint32_t ti = 0; ti < tops.size() && done; ti++) {
		const BoxId root = tops[ti];
		const LocalVector<CbAssignment> &cbs = all_cbs[ti];
		if (ctx.st(root).position == POSITION_ABSOLUTE) {
			if (!positioned_stands_alone(ctx, r_tree, root)) {
				done = false;
				break;
			}
			for (BoxId a = root; a != INVALID_BOX; a = ctx.b(a).parent) {
				ctx.b(a).cached_min_content = -1.0f;
				ctx.b(a).cached_max_content = -1.0f;
			}
			ctx.layout_one_positioned(root, ctx.positioned_cb_rect(ctx.b(root).containing_block), true);
			ctx.apply_relative_offsets(root);
			r_tree.damage.mark_subtree(root);
			r_tree.positioned_regions++;
			continue;
		}
		Box &rb = ctx.b(root);
		// The chain between the owner and the region root: intrinsic sizes read the old content.
		const AvailableSpace space = rb.last_space;
		const float cbw = rb.last_cb_width, cbh = rb.last_cb_height;
		struct Done {
			Vector2 size;
			float first_baseline;
			float last_baseline;
		} d = { rb.border_rect.size, rb.first_baseline, rb.last_baseline };
		rb.forced_width = rb.last_forced_width;
		rb.forced_height = rb.last_forced_height;
		for (BoxId a = root; a != INVALID_BOX; a = ctx.b(a).parent) {
			ctx.b(a).cached_min_content = -1.0f;
			ctx.b(a).cached_max_content = -1.0f;
		}
		const EdgeSizes margin_before = rb.margin; // (the margins the flow gave it, auto ones included: laying the box out takes the auto ones for 0)
		const Rect2 was_ink = rb.ink_rect(), was_hit = rb.hit_rect();
		if (region_cache) {
			// With the cache on (task 698): the owners' chains up to the region root had their layouts dropped when the boxes were rebuilt,
			// so what is laid out again is the chain and what asks a new result of it, and every other box is only translated, as in a
			// layout from the top. A positioned box below whose containing block is above it cannot be answered from the cache.
			eng.cache_pass++;
			for (const CbAssignment &a : cbs) {
				for (BoxId x = ctx.b(a.box).parent; x != INVALID_BOX && x != a.cb; x = ctx.b(x).parent) {
					ctx.b(x).leak_pass = eng.cache_pass;
				}
			}
			eng.height_memo.clear();
			eng.step5_hits.clear();
			r_tree.damage.limit = MAX(LayoutDamage::MIN_LIMIT, r_tree.boxes.size() / 5);
			const uint32_t summary_start = eng.summary_boxes.size();
			eng.float_ctx = nullptr; // (a region root makes a formatting context of its own)
			eng.cache_enabled = true;
			eng.layout_box(root, space, cbw, cbh);
			ctx.b(root).margin = margin_before;
			ctx.b(root).forced_width = -1.0f;
			ctx.b(root).forced_height = -1.0f;
			ctx.apply_relative_offsets(root);
			ctx.settle_summaries(summary_start);
			eng.cache_enabled = false;
			for (const LayoutEngine::Step5Hit &hit : eng.step5_hits) {
				const Box &hb = ctx.b(hit.box);
				if (hb.hit_pass == eng.cache_pass && hb.border_rect.position != hit.pre_pos) {
					r_tree.damage.mark_subtree(hit.box);
				}
			}
			eng.step5_hits.clear();
		} else {
			eng.layout_box(root, space, cbw, cbh);
			r_tree.damage.mark_subtree(root);
		}
		Box &after = ctx.b(root);
		after.margin = margin_before;
		after.forced_width = -1.0f;
		after.forced_height = -1.0f;
		if (!region_cache) {
			ctx.apply_relative_offsets(root);
		}
		for (const CbAssignment &a : cbs) {
			if (a.cb == 0) {
				ctx.layout_one_positioned(a.box, ctx.positioned_cb_rect_for(a.box, 0));
				ctx.apply_relative_offsets(a.box);
				r_tree.damage.mark_subtree(a.box);
				r_tree.damage.positioned_changed = true;
			}
		}
		if (region_cache) {
			// The overflow of what was laid out (a subtree the cache kept is not walked again), once the positioned boxes that leave the region are placed.
			uint32_t kept_scrolls = 0;
			for (uint32_t i = 0; i < r_tree.scroll_containers.size(); i++) {
				const BoxId id = r_tree.scroll_containers[i];
				bool keep = r_tree.boxes[id].style && r_tree.boxes[id].parent != INVALID_BOX;
				for (BoxId a = id; a != INVALID_BOX && keep; a = r_tree.boxes[a].parent) {
					keep = a != root;
				}
				if (keep) {
					r_tree.scroll_containers[kept_scrolls++] = id;
				}
			}
			r_tree.scroll_containers.resize(kept_scrolls);
			(void)compute_overflow(ctx, root, &r_tree.scroll_containers, true);
			cached_regions.push_back({ root, was_ink, was_hit });
			r_tree.region_cache_layouts++;
		}
		bool baselines_kept = floats_equal_or_both_nan(after.first_baseline, d.first_baseline) && floats_equal_or_both_nan(after.last_baseline, d.last_baseline);
		if (!baselines_kept && after.border_rect.size == d.size && grid_item_ignores_content(ctx, root)) {
			// A grid takes its own baselines from one item of its first row and one of its last: any other item's baselines are read by
			// nobody (a grid item aligned to a baseline is not a region). The item is that one when its baseline is the grid's.
			const Box &grid = ctx.b(after.parent);
			const float bottom = after.border_rect.position.y + after.border_rect.size.y;
			auto effective = [&](float p_first, float p_last, bool p_want_last) {
				float v = p_want_last ? p_last : p_first;
				if (Math::is_nan(v)) {
					v = p_want_last ? p_first : p_last;
				}
				return Math::is_nan(v) ? bottom : v;
			};
			const float eff_first = effective(d.first_baseline, d.last_baseline, false), eff_last = effective(d.first_baseline, d.last_baseline, true);
			baselines_kept = Math::is_nan(grid.first_baseline) || Math::is_nan(grid.last_baseline) ? false : (Math::abs(eff_first - grid.first_baseline) > 0.01f && Math::abs(eff_last - grid.last_baseline) > 0.01f);
		}
		if (after.border_rect.size != d.size || !baselines_kept) {
			done = false; // The page around it moves: lay it all out again, keeping what did not change.
			break;
		}
	}
}

IncrementalStep IncrementalRun::lay_out_regions() {
	// 4. Lay the confined regions out again.
	done = false;
	// A region root is laid out with the layout cache on (task 698), as the page is from the top: the same pages the cache answers on.
	region_cache = r_tree.region_cache_enabled && !placed_apart && !r_tree.has_flows && !r_tree.has_sticky && !r_tree.has_skipped && !r_tree.has_cv_auto && r_tree.regional_overflow && !viewport_changed && r_tree.anchored.is_empty();
	if (confined) {
		done = true;
		collect_region_cbs();
		drop_covered_layouts();
		file_positioned_children();
		lay_out_region_roots();
		if (done) {
			r_tree.region_layouts += tops.size() + soft_done.size();
		}
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::lay_out_full_page() {
	FlowCtx &ctx = *main_ctx;
	if (!done && placed_apart) {
		return bail(INCREMENTAL_BAIL_PLACED_APART_NOT_DONE);
	}
	if (!done) {
		if (positioned_changed) {
			assign_containing_blocks(ctx, r_tree);
		}
		// Everything above a changed element is laid out again; the rest is asked for the same result as last time.
		for (BoxId ob : kept) {
			for (BoxId a = ob; a != INVALID_BOX; a = ctx.b(a).parent) {
				Box &ab = ctx.b(a);
				ctx.cache_invalidate(a);
				ab.cached_min_content = -1.0f;
				ab.cached_max_content = -1.0f;
			}
		}
		// What the regions above laid out has its relative offsets applied: for the cache it dates from before this pass.
		eng.cache_pass++;
		mark_leaking_boxes(ctx, r_tree, eng.cache_pass);
		eng.summary_boxes.clear();
		eng.step5_hits.clear();
		// Every box a track change moves is marked: a part of a large page is no reason to rebuild all of its display list (the paint
		// stage takes the whole list again past a fifth of the boxes, where the chunk by chunk path is no longer cheaper).
		r_tree.damage.limit = MAX(LayoutDamage::MIN_LIMIT, r_tree.boxes.size() / 5);
		eng.cache_enabled = true;
		eng.height_memo.clear();
		ctx.layout_root(p_viewport);
		eng.cache_enabled = false;
		for (const LayoutEngine::Step5Hit &hit : eng.step5_hits) {
			const Box &hb = ctx.b(hit.box);
			if (hb.hit_pass == eng.cache_pass && hb.border_rect.position != hit.pre_pos) {
				r_tree.damage.mark_subtree(hit.box);
			}
		}
		eng.step5_hits.clear();
		for (BoxId sb : eng.summary_boxes) {
			if (ctx.b(sb).summary_state) {
				return bail(INCREMENTAL_BAIL_SUMMARY_GUARD); // (settle_summaries() lays each of them out again: this is a guard)
			}
		}
		return INC_DONE;
	}
	return INC_CONTINUE;
}

IncrementalStep IncrementalRun::finish_layout() {
	FlowCtx &ctx = *main_ctx;
	if (r_tree.has_flows) {
		ctx.map_frame_subtree(0, frame_to_physical(root_frame, turned));
		r_tree.viewport_width = p_viewport.x;
		r_tree.viewport_height = p_viewport.y;
		ctx.restore_frames();
	}
	if (r_tree.has_flows || !r_tree.regional_overflow) {
		ctx.finish_page(root_frame, p_viewport);
	} else {
		LocalVector<BoxId> laid;
		for (BoxId t : tops) {
			laid.push_back(t);
		}
		for (const FlowCtx::SoftRegion &d : soft_done) {
			laid.push_back(d.box);
		}
		LocalVector<FlowCtx::SoftRegion> settled;
		for (const FlowCtx::SoftRegion &d : soft_done) {
			settled.push_back(d);
		}
		for (const FlowCtx::SoftRegion &d : cached_regions) {
			settled.push_back(d);
		}
		ctx.finish_regions(laid, root_frame, p_viewport, nullptr, &settled);
		r_tree.last_layout_regional = true;
		r_tree.last_regions = laid;
	}
	return INC_DONE;
}

bool IncrementalRun::run() {
	r_tree.sync_styles(p_dom, p_styles);
	IncrementalStep step = INC_CONTINUE;
	if ((step = check_entry()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = patch_in_place()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = check_page_gates()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	eng.attach(r_tree, p_dom, p_styles);
	eng.height_memo.clear();
	FlowCtx ctx(eng);
	main_ctx = &ctx;
	ctx.record_counters = counter_mode;
	if (r_tree.has_sticky) {
		eng.undo_sticky_offsets(r_tree); // the geometry the cache holds is the layout's, not what scrolling made of it (the view applies the offsets again after)
	}
	if ((step = plan_owners()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = order_for_counters()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = drop_nested_owners()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = find_regions()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = check_held_by_regions()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = rebuild_owners()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = check_fresh_boxes()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = settle_frames()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = lay_out_soft_regions()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = lay_out_regions()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = lay_out_full_page()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	if ((step = finish_layout()) != INC_CONTINUE) {
		return step == INC_DONE;
	}
	return false;
}

bool LayoutEngine::layout_incremental(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	IncrementalRun run(*this, p_dom, p_styles, p_viewport, r_tree);
	return run.run();
}

bool LayoutEngine::refresh_moved_overflow(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree, LocalVector<BoxId> &r_scrolls) {
	if (p_dom.get_moved_nodes().is_empty() || r_tree.boxes.size() < 2) {
		return false;
	}
	attach(r_tree, p_dom, p_styles);
	undo_sticky_offsets(r_tree, false); // the overflow is the layout's, not what scrolling made of it
	FlowCtx ctx(*this);
	const Vector2 document_size = r_tree.document_scroll_size;
	for (const NodeId id : p_dom.get_moved_nodes()) {
		NodeBoxMap::ConstIterator it = r_tree.node_to_box.find(id);
		if (!it) {
			continue;
		}
		// From the element itself: its perspective moves what is in it. Its own transform counts in its parent's.
		bool changed = true;
		for (BoxId a = it->value; changed && a != INVALID_BOX; a = ctx.b(a).parent) {
			const Box &box = ctx.b(a);
			const Rect2 ink = box.ink_rect(), hit = box.hit_rect();
			const Vector2 size = box.scroll_size, start = box.scroll_min;
			(void)overflow_of_box(ctx, a, nullptr);
			const Box &now = ctx.b(a);
			if ((now.scroll_size != size || now.scroll_min != start) && !r_scrolls.has(a)) {
				r_scrolls.push_back(a);
			}
			changed = a == it->value || !(ink == now.ink_rect() && hit == now.hit_rect());
		}
	}
	ctx.settle_document_overflow(r_tree.boxes[0].ink_rect(), r_tree.overflow_frame, p_viewport);
	if (r_tree.document_scroll_size != document_size && !r_scrolls.has(0)) {
		r_scrolls.push_back(0);
	}
	return settle_scrollbars(r_tree);
}

void LayoutEngine::layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	r_tree.sync_styles(p_dom, p_styles);
	attach(r_tree, p_dom, p_styles);
	// Scrollbars that take room can change what a container's content needs (an overflow: auto container gets a bar once it overflows,
	// which narrows it): lay out again, from scratch, until the bars are the ones the content asks for.
	for (int pass = 0; pass < 3; pass++) {
		layout_pass(p_dom, p_styles, p_viewport, r_tree);
		if (r_tree.last_layout_regional) {
			LocalVector<BoxId> scrolls; // (the view goes over every scroll container after a layout)
			(void)refresh_moved_overflow(p_dom, p_styles, p_viewport, r_tree, scrolls); // moved by a transform outside the regions
		}
		if (!settle_scrollbars(r_tree)) {
			break;
		}
		r_tree.retained = false;
	}
	// A last pass that laid out regions only left the page around them as it was: the boxes to look at are the ones in the regions.
	collect_content_visibility(r_tree, r_tree.last_layout_regional ? &r_tree.last_regions : nullptr);
}

bool LayoutEngine::measure_min_content_width(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree, float &r_width) {
	r_tree.sync_styles(p_dom, p_styles);
	attach(r_tree, p_dom, p_styles);
	cache_pass++;
	const bool incremental = r_tree.incremental_enabled;
	const bool soft_regions = r_tree.soft_regions_enabled;
	const bool region_cache = r_tree.region_cache_enabled;
	const bool memo = r_tree.pass_memo_enabled;
	const uint32_t inc_count = r_tree.incremental_layouts, full_count = r_tree.full_layouts;
	r_tree.clear();
	r_tree.incremental_layouts = inc_count;
	r_tree.full_layouts = full_count;
	r_tree.incremental_enabled = incremental;
	r_tree.soft_regions_enabled = soft_regions;
	r_tree.region_cache_enabled = region_cache;
	r_tree.pass_memo_enabled = memo;
	r_tree.retained = false; // what is in the tree is boxes: the next layout starts from scratch
	attach(r_tree, p_dom, p_styles);
	height_memo.clear();
	FlowCtx ctx(*this);
	if (!ctx.build_for_measure(p_viewport)) {
		r_tree.clear();
		r_tree.incremental_layouts = inc_count;
		r_tree.full_layouts = full_count;
		r_tree.incremental_enabled = incremental;
		r_tree.soft_regions_enabled = soft_regions;
		r_tree.region_cache_enabled = region_cache;
		r_tree.pass_memo_enabled = memo;
		return false;
	}
	layout_work().measured_without_layout++;
	r_width = r_tree.root() != INVALID_BOX ? ctx.intrinsic_border_width(r_tree.root(), INTRINSIC_MIN) : 0.0f;
	return true;
}

void LayoutEngine::collect_content_visibility(LayoutTree &r_tree, const LocalVector<BoxId> *p_regions) {
	// The boxes the view's content-visibility pass looks at, and the sizes `contain-intrinsic-size: auto` remembers (what a box had
	// while its contents were shown). Boxes under a skipped one were not laid out and are not visited. After a layout of regions only
	// (p_regions), the entries of the boxes in them are dropped and the regions are walked again; the rest of the list is what it was.
	if (!p_regions || r_tree.boxes.is_empty() || (r_tree.styles && !r_tree.styles->may_have_content_visibility)) {
		p_regions = nullptr;
		r_tree.cv_boxes.clear();
		r_tree.has_skipped = false;
		r_tree.has_cv_auto = false;
	}
	if (r_tree.boxes.is_empty() || (r_tree.styles && !r_tree.styles->may_have_content_visibility)) {
		return; // (no style of the page asks for any of it: nothing to find)
	}
	LocalVector<BoxId> stack;
	if (p_regions) {
		uint32_t kept = 0;
		r_tree.has_skipped = false;
		r_tree.has_cv_auto = false;
		for (uint32_t i = 0; i < r_tree.cv_boxes.size(); i++) {
			const BoxId id = r_tree.cv_boxes[i];
			const Box &cb = r_tree.boxes[id];
			bool keep = cb.style && cb.parent != INVALID_BOX; // (a box the rebuild dropped has neither)
			for (BoxId a = id; a != INVALID_BOX && keep; a = r_tree.boxes[a].parent) {
				keep = !p_regions->has(a);
			}
			if (keep) {
				r_tree.cv_boxes[kept++] = id;
				r_tree.has_skipped = r_tree.has_skipped || cb.contents_skipped;
				r_tree.has_cv_auto = r_tree.has_cv_auto || cb.style->used_content_visibility() == CONTENT_VISIBILITY_AUTO;
			}
		}
		r_tree.cv_boxes.resize(kept);
		for (BoxId r : *p_regions) {
			stack.push_back(r);
		}
	} else {
		stack.push_back(0);
	}
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = r_tree.boxes[id];
		if (bx.style && bx.type != BOX_TEXT && bx.type != BOX_INLINE && bx.type != BOX_LINE_BREAK) {
			const ComputedStyle &s = *bx.style;
			const bool remembers = s.misc().contain_intrinsic[0].is_auto || s.misc().contain_intrinsic[1].is_auto;
			if (s.used_content_visibility() != CONTENT_VISIBILITY_VISIBLE || remembers) {
				r_tree.cv_boxes.push_back(id);
				r_tree.has_cv_auto = r_tree.has_cv_auto || s.used_content_visibility() == CONTENT_VISIBILITY_AUTO;
				if (remembers && bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && !bx.contents_skipped && !((s.contain & (CONTAIN_SIZE | CONTAIN_INLINE_SIZE)) && s.contain_size_applies())) { // (`contain: size` never remembers: its own size is the length, not what the contents made)
					r_tree.cv_remembered[bx.node] = bx.content_rect().size;
				}
			}
		}
		if (bx.contents_skipped) {
			r_tree.has_skipped = true;
			if (!bx.contents_forced) {
				continue;
			}
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = r_tree.boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}
}

void LayoutEngine::layout_pass(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	cache_pass++; // names this layout, whichever way it goes
	r_tree.anchor_epoch++; // what anchored boxes remember of their last placement dates from one layout (anchor_layout.cpp)
	r_tree.last_layout_regional = false;
	if (layout_incremental(p_dom, p_styles, p_viewport, r_tree)) {
		r_tree.incremental_layouts++;
		layout_work().incremental_layouts++;
		r_tree.retained_viewport = p_viewport;
		return;
	}
	layout_work().full_layouts++;
	const bool incremental = r_tree.incremental_enabled;
	const bool soft_regions = r_tree.soft_regions_enabled;
	const bool region_cache = r_tree.region_cache_enabled;
	const bool keep_geometry = r_tree.keep_geometry_enabled;
	const bool batch_children = r_tree.batch_children_enabled;
	const bool white_space_skip = r_tree.white_space_skip_enabled;
	const bool memo = r_tree.pass_memo_enabled;
	const uint32_t inc_count = r_tree.incremental_layouts, full_count = r_tree.full_layouts + 1;
	r_tree.clear();
	r_tree.incremental_layouts = inc_count;
	r_tree.full_layouts = full_count;
	r_tree.incremental_enabled = incremental;
	r_tree.soft_regions_enabled = soft_regions;
	r_tree.region_cache_enabled = region_cache;
	r_tree.keep_geometry_enabled = keep_geometry;
	r_tree.batch_children_enabled = batch_children;
	r_tree.white_space_skip_enabled = white_space_skip;
	r_tree.pass_memo_enabled = memo;
	attach(r_tree, p_dom, p_styles);
	height_memo.clear();
	FlowCtx ctx(*this);
	pass_memo = memo; // (every entry of this pass: a box laid out twice with the same inputs is answered the second time)
	ctx.layout_everything(p_viewport);
	pass_memo = false;
	r_tree.retained = incremental;
	r_tree.retained_epoch = p_styles.styles.epoch();
	r_tree.style_sync_epoch = p_styles.styles.epoch(); // the boxes were made from the styles as they are: the moves so far are in them
	r_tree.style_move_cursor = p_styles.move_end();
	r_tree.retained_viewport = p_viewport;
}

} // namespace HtmlUI
