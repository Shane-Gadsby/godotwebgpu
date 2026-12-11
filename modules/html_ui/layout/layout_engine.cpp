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

#include "layout_internal.h"

// LayoutEngine: the entry point, the layout_box dispatch, intrinsic sizes and the box-model helpers shared by every
// formatting context.

namespace HtmlUI {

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

Rect2 Box::margin_rect() const {
	return Rect2(border_rect.position.x - margin.left, border_rect.position.y - margin.top,
			border_rect.size.x + margin.left + margin.right, border_rect.size.y + margin.top + margin.bottom);
}

// ---------------------------------------------------------------------------------------------------------------------
// FlowCtx helpers

FontMetricsPx FlowCtx::font_metrics(const ComputedStyle &p_style) {
	FontMetricsPx m;
	m.size = MAX(1, (int)Math::round(p_style.font_size));
	m.font = FontResolver::resolve(p_style);
	if (m.font.is_null()) {
		m.ascent = Math::round(p_style.font_size * 0.9f);
		m.descent = Math::round(p_style.font_size * 0.2f);
		m.x_height = p_style.font_size * 0.5f;
		return m;
	}
	// Chrome rounds ascent and descent to whole pixels; on Linux with sub-pixel positioning it borrows a pixel from the
	// ascent when the descent was rounded down (SimpleFontData::PlatformInit).
	float a = m.font->get_ascent(m.size);
	float d = m.font->get_descent(m.size);
	float ra = Math::round(a);
	float rd = Math::round(d);
	if (rd < d && ra >= 1.0f) {
		rd += 1.0f;
		ra -= 1.0f;
	}
	m.ascent = ra;
	m.descent = rd;
	m.x_height = p_style.font_size * 0.52f;
	return m;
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
	{
		Box &bx = b(p_box);
		float cached = p_mode == INTRINSIC_MIN ? bx.cached_min_content : bx.cached_max_content;
		if (cached >= 0.0f) {
			return cached;
		}
	}
	const ComputedStyle &s = st(p_box);
	float bp = horizontal_bp(s, -1.0f);
	float result = 0.0f;
	BoxType type = b(p_box).type;
	switch (type) {
		case BOX_FLEX:
			result = eng.flex_intrinsic_width(p_box, p_mode == INTRINSIC_MAX);
			break;
		case BOX_GRID:
			result = eng.grid_intrinsic_width(p_box, p_mode == INTRINSIC_MAX);
			break;
		case BOX_REPLACED: {
			const Box &bx = b(p_box);
			float content;
			float ratio = used_aspect_ratio(p_box);
			if (bx.intrinsic_size.x >= 0.0f) {
				content = bx.intrinsic_size.x;
			} else if (ratio > 0.0f && s.height.kind == Length::FIXED && !s.height.has_percent()) {
				content = s.height.resolve(-1.0f) * ratio;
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
			if (b(p_box).first_child == INVALID_BOX && b(p_box).intrinsic_size.x >= 0.0f) {
				content = b(p_box).intrinsic_size.x; // a leaf with a content size of its own
			} else if (b(p_box).has_inline_children) {
				float mn, mx;
				inline_intrinsic(p_box, mn, mx);
				content = p_mode == INTRINSIC_MIN ? mn : mx;
			} else {
				for (BoxId c = b(p_box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
					if (is_out_of_flow(c)) {
						continue;
					}
					content = MAX(content, intrinsic_contribution(c, p_mode, -1.0f));
				}
			}
			result = content + bp;
			// A box with a definite specified width contributes it, content notwithstanding (handled by the caller);
			// the intrinsic size itself stays content-based.
		} break;
		default:
			result = bp;
			break;
	}
	result = snap_lu(result);
	Box &bx = b(p_box);
	if (p_mode == INTRINSIC_MIN) {
		bx.cached_min_content = result;
	} else {
		bx.cached_max_content = result;
	}
	return result;
}

float FlowCtx::intrinsic_contribution(BoxId p_box, IntrinsicMode p_mode, float p_cb_width) {
	const ComputedStyle &s = st(p_box);
	float ml = s.margin[3].kind == Length::FIXED ? resolve_len(s.margin[3], p_cb_width) : 0.0f;
	float mr = s.margin[1].kind == Length::FIXED ? resolve_len(s.margin[1], p_cb_width) : 0.0f;
	float bw;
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
	bx.forced_width = p_border_box_width;
	bx.forced_height = -1.0f;
	AvailableSpace space;
	space.width = p_border_box_width;
	layout_box(p_box, space, p_border_box_width, -1.0f);
	tree->boxes[p_box].style = original;
	tree->boxes[p_box].forced_width = saved_fw;
	tree->boxes[p_box].forced_height = saved_fh;
	return tree->boxes[p_box].border_rect.size.y;
}

void LayoutEngine::resolve_box_edges(BoxId p_box, float p_cb_width) {
	FlowCtx ctx(*this);
	ctx.resolve_edges(p_box, p_cb_width);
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
	}
	if (s.max_width.kind == Length::FIXED && !(s.max_width.has_percent() && p_cb_width < 0)) {
		float v = s.max_width.resolve(p_cb_width);
		max_b = border_box ? v : v + bp;
	} else if (s.max_width.kind == Length::MIN_CONTENT) {
		max_b = min_content_width(p_box);
	} else if (s.max_width.kind == Length::MAX_CONTENT || s.max_width.kind == Length::FIT_CONTENT) {
		max_b = max_content_width(p_box);
	}
	float w = MAX(min_b, MIN(max_b, p_border_box_width));
	return MAX(w, bp);
}

float LayoutEngine::clamp_height(BoxId p_box, float p_border_box_height, float p_cb_height) {
	const ComputedStyle &s = *tree->boxes[p_box].style;
	// Padding percentages resolve against the containing block width, which this function is not given: use the box's
	// already resolved edges when the caller has laid the box out, else the fixed part only.
	const Box &bx = tree->boxes[p_box];
	float bp = bx.padding.top + bx.padding.bottom + bx.border.top + bx.border.bottom;
	if (bp == 0.0f) {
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
// layout_box / move_box

void LayoutEngine::layout_box(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	Box &bx = tree->boxes[p_box];
	// Block and replaced layout works in the box's own frame (border box at the origin); the box is then moved back to where
	// it was. Flex and grid containers lay out in place.
	const Vector2 pos = bx.border_rect.position;
	switch (bx.type) {
		case BOX_BLOCK_CONTAINER:
			bx.border_rect.position = Vector2();
			layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
			move_box(p_box, pos);
			break;
		case BOX_FLEX:
			layout_flex_container(p_box, p_space, p_cb_width, p_cb_height);
			break;
		case BOX_GRID:
			layout_grid_container(p_box, p_space, p_cb_width, p_cb_height);
			break;
		case BOX_REPLACED:
			bx.border_rect.position = Vector2();
			layout_replaced(p_box, p_space, p_cb_width, p_cb_height);
			move_box(p_box, pos);
			break;
		default:
			bx.border_rect = Rect2(pos.x, pos.y, 0, 0);
			break;
	}
	FlowCtx ctx(*this);
	if (bx.type != BOX_INLINE && bx.type != BOX_TEXT && ctx.establishes_positioned_cb(p_box)) {
		layout_positioned_descendants(p_box);
	}
}

void FlowCtx::shift_subtree(BoxId p_box, const Vector2 &p_delta, bool p_skip_foreign_positioned) {
	if (p_delta == Vector2()) {
		return;
	}
	LocalVector<BoxId> stack;
	stack.push_back(p_box);
	while (!stack.is_empty()) {
		BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		bx.border_rect.position += p_delta;
		if (!Math::is_nan(bx.first_baseline)) {
			bx.first_baseline += p_delta.y;
		}
		if (!Math::is_nan(bx.last_baseline)) {
			bx.last_baseline += p_delta.y;
		}
		for (int i = 0; i < bx.text_fragments.size(); i++) {
			TextFragment &f = bx.text_fragments.write[i];
			f.rect.position += p_delta;
			f.baseline += p_delta.y;
		}
		for (int i = 0; i < bx.inline_fragments.size(); i++) {
			bx.inline_fragments.write[i].border_rect.position += p_delta;
		}
		for (int i = 0; i < bx.lines.size(); i++) {
			LineBox &l = bx.lines.write[i];
			l.rect.position += p_delta;
			l.baseline += p_delta.y;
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
	FlowCtx ctx(*this);
	ctx.shift_subtree(p_box, p_delta, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// The whole pipeline

namespace {

// Ink/scrollable overflow of a subtree in view space, and the scroll sizes of scroll containers.
Rect2 compute_overflow(FlowCtx &p_ctx, BoxId p_box) {
	Box &bx = p_ctx.b(p_box);
	Rect2 ink = bx.border_rect;
	for (int i = 0; i < bx.text_fragments.size(); i++) {
		ink = ink.merge(bx.text_fragments[i].rect);
	}
	for (int i = 0; i < bx.inline_fragments.size(); i++) {
		ink = ink.merge(bx.inline_fragments[i].border_rect);
	}
	Rect2 children_ink;
	bool have_children = false;
	for (BoxId c = p_ctx.b(p_box).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		Rect2 ci = compute_overflow(p_ctx, c);
		if (!have_children) {
			children_ink = ci;
			have_children = true;
		} else {
			children_ink = children_ink.merge(ci);
		}
	}
	Box &bx2 = p_ctx.b(p_box);
	bool clips = bx2.style && bx2.type != BOX_INLINE && bx2.type != BOX_TEXT && (bx2.style->overflow_x != OVERFLOW_VISIBLE || bx2.style->overflow_y != OVERFLOW_VISIBLE);
	if (clips && bx2.style && bx2.style->is_scroll_container()) {
		Rect2 pr = bx2.padding_rect();
		Rect2 all = have_children ? ink.merge(children_ink) : ink;
		bx2.scroll_size = Vector2(MAX(pr.size.x, all.position.x + all.size.x - pr.position.x), MAX(pr.size.y, all.position.y + all.size.y - pr.position.y));
	} else {
		bx2.scroll_size = Vector2(bx2.padding_rect().size.x, bx2.padding_rect().size.y);
	}
	if (clips) {
		return ink;
	}
	return have_children ? ink.merge(children_ink) : ink;
}

} // namespace

void FlowCtx::layout_everything(const Vector2 &p_viewport) {
	tree.viewport_width = p_viewport.x;
	tree.viewport_height = p_viewport.y;
	build();
	tree.document_scroll_size = p_viewport;
	if (tree.boxes.size() < 2) {
		return;
	}
	b(0).border_rect = Rect2(0, 0, p_viewport.x, p_viewport.y);
	BlockMargins margins;
	bool empty = false;
	layout_block_children(0, 0.0f, 0.0f, p_viewport.x, p_viewport.y, false, false, margins, empty);
	b(0).border_rect = Rect2(0, 0, p_viewport.x, p_viewport.y);
	// Boxes whose containing block is the initial containing block (and fixed boxes) are placed last, in the final frame.
	layout_positioned(0);
	apply_relative_offsets();
	Rect2 ink = compute_overflow(*this, 0);
	tree.document_scroll_size = Vector2(MAX(p_viewport.x, ink.position.x + ink.size.x), MAX(p_viewport.y, ink.position.y + ink.size.y));
}

void LayoutEngine::layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	r_tree.clear();
	attach(r_tree, p_dom, p_styles);
	FlowCtx ctx(*this);
	ctx.layout_everything(p_viewport);
}

} // namespace HtmlUI
