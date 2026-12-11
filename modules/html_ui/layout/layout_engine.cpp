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
#include "paragraph_cache.h"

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
		bx.border = bx.border_override;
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
	if (type != BOX_REPLACED && (s.contained_axes() & CONTAINER_AXIS_INLINE)) {
		type = BOX_TEXT; // Inline-size containment: the content contributes nothing, only the padding and border do.
	}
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
			if (is_table_box(p_box)) {
				result = table_intrinsic_width(p_box, p_mode);
				break;
			}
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
	uint32_t width_bits;
	memcpy(&width_bits, &p_border_box_width, sizeof(width_bits));
	const uint64_t memo_key = ((uint64_t)p_box << 32) | width_bits;
	if (const float *memo = height_memo.getptr(memo_key)) {
		return *memo;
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
	return height;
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
	bx.last_space = p_space;
	bx.last_cb_width = p_cb_width;
	bx.last_cb_height = p_cb_height;
	bx.last_forced_width = bx.forced_width;
	bx.last_forced_height = bx.forced_height;
	bx.has_last_input = true;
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
	FloatContext icb_floats; // the initial block formatting context
	eng.float_ctx = &icb_floats;
	eng.float_origin = Vector2();
	layout_block_children(0, 0.0f, 0.0f, p_viewport.x, p_viewport.y, false, false, margins, empty);
	eng.float_ctx = nullptr;
	b(0).border_rect = Rect2(0, 0, p_viewport.x, p_viewport.y);
	// Boxes whose containing block is the initial containing block (and fixed boxes) are placed last, in the final frame.
	layout_positioned(0);
	apply_relative_offsets();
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
	Rect2 ink = compute_overflow(*this, 0);
	tree.document_scroll_size = Vector2(MAX(p_viewport.x, ink.position.x + ink.size.x), MAX(p_viewport.y, ink.position.y + ink.size.y));
}

// ---------------------------------------------------------------------------------------------------------------------
// Incremental layout (perf package)
//
// A full layout rebuilds the box tree and lays everything out. When only a few elements changed, the change is confined to
// a region that cannot affect anything outside it:
//   1. Every node with DIRTY_LAYOUT_SELF (its own style changed in a way that matters to layout, its child list or text
//      changed) names an owner: its parent element, whose child boxes are rebuilt from the DOM. The owner's own style is
//      unchanged, so its box type and place in the tree are too.
//   2. The region root B is the nearest ancestor-or-self of the owner whose size does not depend on its content: a block,
//      flex or grid container that establishes a formatting context, is in flow, has a fixed px width and height, and is
//      not a flex/grid item whose automatic minimum size could read its content. Nothing above B can see a change inside
//      it (its intrinsic contributions are its fixed size), so B is laid out again with the inputs of its last layout and
//      put back where it was.
//   3. Anything that could leak out (an absolutely positioned box in B whose containing block is outside it, a changed
//      size or baseline of B, no boundary below the root) falls back to the full layout.
// What this does not do: reuse the layout of clean boxes inside B (they are laid out again), or avoid relaying out the
// document when the change is not under a fixed size box.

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
bool collect_containing_blocks(FlowCtx &p_ctx, BoxId p_root, LocalVector<CbAssignment> &r_out) {
	struct Frame {
		BoxId box;
		BoxId abs_cb;
		BoxId fixed_cb;
	};
	LocalVector<Frame> stack;
	stack.push_back({ p_root, BOX_OUTSIDE, BOX_OUTSIDE });
	LocalVector<BoxId> kids;
	while (!stack.is_empty()) {
		Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		BoxId abs_cb = f.abs_cb;
		BoxId fixed_cb = f.fixed_cb;
		const Box &bx = p_ctx.b(f.box);
		if (bx.style && bx.type != BOX_TEXT) {
			if (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) {
				const BoxId cb = bx.style->position == POSITION_ABSOLUTE ? f.abs_cb : f.fixed_cb;
				if (cb == BOX_OUTSIDE) {
					return false;
				}
				r_out.push_back({ f.box, cb });
			}
			if (p_ctx.establishes_positioned_cb(f.box)) {
				abs_cb = f.box;
				if (!bx.style->transform.is_empty()) {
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

// Frees the text server resources of a box and resets its slot. The slot stays in the array, unused.
void tombstone_box(LayoutTree &p_tree, BoxId p_id, TextServer *p_ts) {
	Box &bx = p_tree.boxes[p_id];
	if (p_ts) {
		for (int f = 0; f < bx.text_fragments.size(); f++) {
			if (bx.text_fragments[f].shaped.is_valid()) {
				p_ts->free_rid(bx.text_fragments[f].shaped);
			}
		}
		paragraph_cache_release(bx.paragraph);
	}
	if (bx.node != INVALID_NODE) {
		HashMap<NodeId, BoxId>::Iterator it = p_tree.node_to_box.find(bx.node);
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
	bx = Box();
	p_tree.dead_boxes++;
}

} // namespace

bool LayoutEngine::layout_incremental(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	if (!r_tree.incremental_enabled || !r_tree.retained || r_tree.boxes.size() < 2 || r_tree.retained_viewport != p_viewport || r_tree.retained_styles != p_styles.styles.ptr()) {
		return false;
	}
	if (r_tree.dead_boxes > 512 && r_tree.dead_boxes * 2 > r_tree.boxes.size()) {
		return false; // Compact with a full layout.
	}
	if (r_tree.counters_author || r_tree.counters_exotic) {
		return false; // A counter's value depends on the whole document before it.
	}
	// Floats and inlines split around blocks reach across siblings: partial layout cannot prove them unchanged.
	if (!r_tree.split_groups.is_empty()) {
		return false;
	}
	for (uint32_t i = 0; i < r_tree.boxes.size(); i++) {
		if (r_tree.boxes[i].contains_float) {
			return false;
		}
		// Tables size their columns from every cell, and sticky boxes move with the scroll position: lay these out in full.
		const ComputedStyle *bs = r_tree.boxes[i].style;
		if (bs && r_tree.boxes[i].type != BOX_TEXT && ((bs->display >= DISPLAY_TABLE && bs->display <= DISPLAY_TABLE_CAPTION) || bs->position == POSITION_STICKY)) {
			return false;
		}
	}
	attach(r_tree, p_dom, p_styles);
	height_memo.clear();
	FlowCtx ctx(*this);

	// 1. Owners of the dirty nodes.
	LocalVector<NodeId> owners;
	for (uint32_t i = 1; i < p_dom.size(); i++) {
		const Node &n = p_dom.get(i);
		if (n.type == NODE_FREE || !(n.dirty & DIRTY_LAYOUT_SELF)) {
			continue;
		}
		NodeId owner = n.parent;
		while (true) {
			if (owner == INVALID_NODE || owner == 0) {
				return false;
			}
			const Node &on = p_dom.get(owner);
			if (on.dirty & DIRTY_LAYOUT_SELF) {
				owner = on.parent; // Its own box may change: its parent rebuilds it.
				continue;
			}
			HashMap<NodeId, BoxId>::ConstIterator it = r_tree.node_to_box.find(owner);
			if (!it) {
				owner = on.parent;
				continue;
			}
			const Box &ob = r_tree.boxes[it->value];
			if (ob.anonymous || (ob.type != BOX_BLOCK_CONTAINER && ob.type != BOX_FLEX && ob.type != BOX_GRID)) {
				owner = on.parent;
				continue;
			}
			break;
		}
		if (!owners.has(owner)) {
			owners.push_back(owner);
		}
	}
	if (owners.is_empty()) {
		return true; // Nothing in the layout changed.
	}
	// Drop an owner that lies below another one: its boxes are rebuilt with the outer owner's.
	LocalVector<BoxId> owner_boxes;
	for (NodeId o : owners) {
		owner_boxes.push_back(r_tree.node_to_box[o]);
	}
	LocalVector<BoxId> kept;
	for (BoxId ob : owner_boxes) {
		bool nested = false;
		for (BoxId a = ctx.b(ob).parent; a != INVALID_BOX && !nested; a = ctx.b(a).parent) {
			nested = owner_boxes.has(a);
		}
		if (!nested) {
			kept.push_back(ob);
		}
	}

	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	LocalVector<BoxId> regions;
	for (BoxId ob : kept) {
		// 2. The region root.
		BoxId root = ob;
		while (true) {
			if (root == INVALID_BOX || root == 0) {
				return false; // The caller falls back to the full layout; boxes rebuilt so far are rebuilt again by it.
			}
			const Box &rb = ctx.b(root);
			bool isolated = !rb.anonymous && rb.node != INVALID_NODE && (rb.type == BOX_BLOCK_CONTAINER || rb.type == BOX_FLEX || rb.type == BOX_GRID) && !rb.inline_level && rb.establishes_bfc && rb.has_last_input && rb.style && !ctx.is_out_of_flow(root) && rb.style->float_side == 0 && length_is_fixed_px(rb.style->width) && length_is_fixed_px(rb.style->height);
			if (isolated && rb.parent != INVALID_BOX && (ctx.b(rb.parent).type == BOX_FLEX || ctx.b(rb.parent).type == BOX_GRID)) {
				// An item's automatic minimum size reads its content unless it is a scroll container.
				isolated = rb.style->overflow_x != OVERFLOW_VISIBLE && rb.style->overflow_y != OVERFLOW_VISIBLE;
			}
			if (isolated) {
				break;
			}
			root = rb.parent;
		}
		regions.push_back(root);
	}
	// A region inside another is covered by it.
	LocalVector<BoxId> tops;
	for (BoxId r : regions) {
		bool nested = false;
		for (BoxId other : regions) {
			if (other == r) {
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

	// 3. Rebuild the owners' boxes. This cannot be undone: from here a failure is a full layout.
	for (BoxId ob : kept) {
		LocalVector<BoxId> doomed;
		for (BoxId c = ctx.b(ob).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			doomed.push_back(c);
		}
		for (uint32_t i = 0; i < doomed.size(); i++) {
			for (BoxId c = ctx.b(doomed[i]).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				doomed.push_back(c);
			}
		}
		// Children first would be neater; order does not matter to tombstone_box().
		for (BoxId d : doomed) {
			tombstone_box(r_tree, d, ts);
		}
		ctx.rebuild_children(ob);
		if (r_tree.counters_author || r_tree.counters_exotic) {
			return false; // The rebuilt part brought counters in.
		}
		// Intrinsic sizes of the owner and of every ancestor up to the region root depend on what changed.
		for (BoxId a = ob; a != INVALID_BOX; a = ctx.b(a).parent) {
			ctx.b(a).cached_min_content = -1.0f;
			ctx.b(a).cached_max_content = -1.0f;
		}
	}

	// 4. Containing blocks, then lay the regions out again.
	struct Done {
		BoxId root;
		Vector2 size;
		float first_baseline;
		float last_baseline;
	};
	for (BoxId root : tops) {
		LocalVector<CbAssignment> cbs;
		if (!collect_containing_blocks(ctx, root, cbs)) {
			return false;
		}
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
		Box &rb = ctx.b(root);
		// The chain between the owner and the region root: intrinsic sizes read the old content.
		const AvailableSpace space = rb.last_space;
		const float cbw = rb.last_cb_width, cbh = rb.last_cb_height;
		Done d = { root, rb.border_rect.size, rb.first_baseline, rb.last_baseline };
		rb.forced_width = rb.last_forced_width;
		rb.forced_height = rb.last_forced_height;
		for (BoxId a = root; a != INVALID_BOX; a = ctx.b(a).parent) {
			ctx.b(a).cached_min_content = -1.0f;
			ctx.b(a).cached_max_content = -1.0f;
		}
		layout_box(root, space, cbw, cbh);
		Box &after = ctx.b(root);
		after.forced_width = -1.0f;
		after.forced_height = -1.0f;
		ctx.apply_relative_offsets(root);
		if (after.border_rect.size != d.size || !floats_equal_or_both_nan(after.first_baseline, d.first_baseline) || !floats_equal_or_both_nan(after.last_baseline, d.last_baseline)) {
			return false;
		}
	}

	Rect2 ink = compute_overflow(ctx, 0);
	r_tree.document_scroll_size = Vector2(MAX(p_viewport.x, ink.position.x + ink.size.x), MAX(p_viewport.y, ink.position.y + ink.size.y));
	return true;
}

void LayoutEngine::layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	if (layout_incremental(p_dom, p_styles, p_viewport, r_tree)) {
		r_tree.incremental_layouts++;
		return;
	}
	const bool incremental = r_tree.incremental_enabled;
	const uint32_t inc_count = r_tree.incremental_layouts, full_count = r_tree.full_layouts + 1;
	r_tree.clear();
	r_tree.incremental_layouts = inc_count;
	r_tree.full_layouts = full_count;
	r_tree.incremental_enabled = incremental;
	attach(r_tree, p_dom, p_styles);
	height_memo.clear();
	FlowCtx ctx(*this);
	ctx.layout_everything(p_viewport);
	r_tree.retained = incremental;
	r_tree.retained_styles = p_styles.styles.ptr();
	r_tree.retained_viewport = p_viewport;
}

} // namespace HtmlUI
