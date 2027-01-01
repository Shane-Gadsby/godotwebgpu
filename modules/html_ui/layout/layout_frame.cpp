/**************************************************************************/
/*  layout_frame.cpp                                                      */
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

#include "layout_frame.h"

#include "layout_internal.h"

// Writing modes (task 186): frames, the style a box has in one, mapping a laid-out subtree from one frame to another, and the layout of a
// box whose flow differs from its parent's. See layout_frame.h for the model.

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// Maps

Rect2 FrameXf::rect(const Rect2 &p_r) const {
	const Vector2 p0 = point(p_r.position);
	const Vector2 p1 = point(p_r.position + p_r.size);
	return Rect2(MIN(p0.x, p1.x), MIN(p0.y, p1.y), Math::abs(p1.x - p0.x), Math::abs(p1.y - p0.y));
}

EdgeSizes FrameXf::edges(const EdgeSizes &p_e) const {
	// The outward normals of top, right, bottom and left.
	static const Vector2 normals[4] = { Vector2(0, -1), Vector2(1, 0), Vector2(0, 1), Vector2(-1, 0) };
	const float in[4] = { p_e.top, p_e.right, p_e.bottom, p_e.left };
	float out[4] = { 0, 0, 0, 0 };
	for (int i = 0; i < 4; i++) {
		const Vector2 n = vec(normals[i]);
		const int j = n.y < -0.5f ? 0 : n.x > 0.5f ? 1
				: n.y > 0.5f					   ? 2
												   : 3;
		out[j] = in[i];
	}
	EdgeSizes r;
	r.top = out[0];
	r.right = out[1];
	r.bottom = out[2];
	r.left = out[3];
	return r;
}

FrameXf FrameXf::inverse() const {
	// The linear part is a signed permutation: its inverse is its transpose.
	FrameXf r;
	r.a = a;
	r.b = c;
	r.c = b;
	r.d = d;
	r.tx = -(float)(r.a) * tx - (float)(r.b) * ty;
	r.ty = -(float)(r.c) * tx - (float)(r.d) * ty;
	return r;
}

FrameXf FrameXf::then(const FrameXf &p_next) const {
	FrameXf r;
	r.a = p_next.a * a + p_next.b * c;
	r.b = p_next.a * b + p_next.b * d;
	r.c = p_next.c * a + p_next.d * c;
	r.d = p_next.c * b + p_next.d * d;
	r.tx = (float)p_next.a * tx + (float)p_next.b * ty + p_next.tx;
	r.ty = (float)p_next.c * tx + (float)p_next.d * ty + p_next.ty;
	return r;
}

void FrameXf::baseline(float p_value, bool p_is_x, float &r_value, bool &r_is_x) const {
	const Vector2 on_line = p_is_x ? Vector2(p_value, 0) : Vector2(0, p_value);
	const Vector2 n = vec(p_is_x ? Vector2(1, 0) : Vector2(0, 1));
	const Vector2 q = point(on_line);
	r_is_x = Math::abs(n.x) > 0.5f;
	r_value = r_is_x ? q.x : q.y;
}

FrameXf frame_to_physical(uint8_t p_frame, const Vector2 &p_logical_size) {
	FrameXf f;
	switch (p_frame) {
		case FRAME_RL: // x' = (logical height) - y, y' = x
			f.a = 0;
			f.b = -1;
			f.c = 1;
			f.d = 0;
			f.tx = p_logical_size.y;
			break;
		case FRAME_LR: // x' = y, y' = x
			f.a = 0;
			f.b = 1;
			f.c = 1;
			f.d = 0;
			break;
		case FRAME_SLR: // x' = y, y' = (logical width) - x
			f.a = 0;
			f.b = 1;
			f.c = -1;
			f.d = 0;
			f.ty = p_logical_size.x;
			break;
		default:
			break;
	}
	return f;
}

FrameXf physical_to_frame(uint8_t p_frame, const Vector2 &p_physical_size) {
	// The logical size of a vertical frame is the physical one turned.
	const Vector2 logical = frame_vertical(p_frame) ? Vector2(p_physical_size.y, p_physical_size.x) : p_physical_size;
	return frame_to_physical(p_frame, logical).inverse();
}

int frame_side(uint8_t p_frame, int p_logical_side) {
	static const int8_t sigma[4][4] = {
		{ 0, 1, 2, 3 }, // horizontal-tb
		{ 1, 2, 3, 0 }, // vertical-rl: blocks start at the right, lines at the top
		{ 3, 2, 1, 0 }, // vertical-lr: blocks start at the left, lines at the top
		{ 3, 0, 1, 2 }, // sideways-lr: blocks start at the left, lines at the bottom
	};
	return sigma[p_frame & 3][p_logical_side & 3];
}

EdgeSizes relabel_edges(const EdgeSizes &p_edges, uint8_t p_from, uint8_t p_to) {
	if (p_from == p_to) {
		return p_edges;
	}
	const float in[4] = { p_edges.top, p_edges.right, p_edges.bottom, p_edges.left };
	float out[4] = {};
	for (int to = 0; to < 4; to++) {
		const int physical = frame_side(p_to, to);
		for (int from = 0; from < 4; from++) {
			if (frame_side(p_from, from) == physical) {
				out[to] = in[from];
			}
		}
	}
	EdgeSizes r;
	r.top = out[0];
	r.right = out[1];
	r.bottom = out[2];
	r.left = out[3];
	return r;
}

void relabel_style(ComputedStyle &r_dst, const ComputedStyle &p_src, uint8_t p_from, uint8_t p_to) {
	r_dst = p_src;
	if (p_from == p_to) {
		return;
	}
	int map[4]; // r_dst's side i is p_src's side map[i]
	for (int to = 0; to < 4; to++) {
		const int physical = frame_side(p_to, to);
		map[to] = to;
		for (int from = 0; from < 4; from++) {
			if (frame_side(p_from, from) == physical) {
				map[to] = from;
			}
		}
	}
	for (int i = 0; i < 4; i++) {
		r_dst.inset[i] = p_src.inset[map[i]];
		r_dst.margin[i] = p_src.margin[map[i]];
		r_dst.padding[i] = p_src.padding[map[i]];
		r_dst.border_width[i] = p_src.border_width[map[i]];
		r_dst.border_style[i] = p_src.border_style[map[i]];
		r_dst.border_color[i] = p_src.border_color[map[i]];
		r_dst.set_rare_at(&scroll_anchor_record::scroll_margin, i, p_src.scroll_anchor().scroll_margin[map[i]]);
	}
	if (p_src.scroll_anchor_box.is_valid() || r_dst.scroll_anchor_box.is_valid()) {
		ScrollPaddingSides sides;
		for (int i = 0; i < 4; i++) {
			sides.v[i] = p_src.scroll_anchor().scroll_padding.v[map[i]];
		}
		r_dst.set_rare(&ScrollAnchorStyle::scroll_padding, sides);
	}
	if (frame_vertical(p_from) != frame_vertical(p_to)) {
		SWAP(r_dst.width, r_dst.height);
		SWAP(r_dst.min_width, r_dst.min_height);
		SWAP(r_dst.max_width, r_dst.max_height);
		SWAP(r_dst.overflow_x, r_dst.overflow_y);
		SWAP(r_dst.border_spacing_h, r_dst.border_spacing_v);
		if (r_dst.aspect_ratio > 0.0f) {
			r_dst.aspect_ratio = 1.0f / r_dst.aspect_ratio;
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Text orientation

namespace {

struct UprightRange {
	char32_t first;
	char32_t last;
	uint8_t cls; // 0: U or Tu, 1: Tr
};

const UprightRange upright_ranges[] = {
#include "vertical_orientation.inc"
};

} // namespace

bool vertical_char_upright(char32_t p_c) {
	int lo = 0, hi = (int)(sizeof(upright_ranges) / sizeof(upright_ranges[0])) - 1;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		if (p_c < upright_ranges[mid].first) {
			hi = mid - 1;
		} else if (p_c > upright_ranges[mid].last) {
			lo = mid + 1;
		} else {
			return true;
		}
	}
	return false;
}

bool char_is_upright(char32_t p_c, uint8_t p_text_orientation) {
	switch (p_text_orientation) {
		case TEXT_ORIENTATION_SIDEWAYS:
			return false;
		case TEXT_ORIENTATION_UPRIGHT:
			return true;
		default:
			return vertical_char_upright(p_c);
	}
}

float upright_glyph_advance(TextServer *p_ts, const Glyph &p_glyph) {
	if (!p_glyph.font_rid.is_valid()) {
		return p_glyph.advance;
	}
	const float v = p_ts->font_get_glyph_advance(p_glyph.font_rid, p_glyph.font_size, p_glyph.index).y;
	if (Math::abs(v - (float)p_glyph.font_size) < 0.5f) {
		return (float)p_glyph.font_size; // one em (the glyph's advance as the text server scales it is a little over, which adds up along a line)
	}
	// A Latin letter standing upright advances by the font's rounded ascent plus its rounded descent (Chrome, the sizes unhinted and linear:
	// measured big and scaled, as the line metrics are).
	const float k = (float)p_glyph.font_size / 1000.0f;
	return Math::round(p_ts->font_get_ascent(p_glyph.font_rid, 1000) * k) + Math::round(p_ts->font_get_descent(p_glyph.font_rid, 1000) * k);
}

// ---------------------------------------------------------------------------------------------------------------------
// The style of a box in a frame

namespace {

const ComputedStyle *frame_view_style(LayoutTree &p_tree, const ComputedStyle *p_phys, uint8_t p_frame) {
	if (!p_phys || p_frame == FRAME_H) {
		return p_phys;
	}
	const uint64_t key = (uint64_t)(uintptr_t)p_phys | p_frame;
	if (const ComputedStyle *const *found = p_tree.frame_views.getptr(key)) {
		return *found;
	}
	ComputedStyle *view = memnew(ComputedStyle);
	relabel_style(*view, *p_phys, FRAME_H, p_frame);
	p_tree.anonymous_styles.push_back(view);
	p_tree.frame_views[key] = view;
	return view;
}

// What a box's replaced content size is when its axes are the other way round.
void transpose_intrinsics(Box &r_box) {
	SWAP(r_box.intrinsic_size.x, r_box.intrinsic_size.y);
	if (r_box.intrinsic_ratio > 0.0f) {
		r_box.intrinsic_ratio = 1.0f / r_box.intrinsic_ratio;
	}
	r_box.intrinsic_baseline = NAN;
}

} // namespace

bool FlowCtx::assign_frames() {
	bool any = false;
	for (int i = 0; styles.may_have_flows && i < styles.styles.size() && !any; i++) { // (the style engine says when no style has a flow: nothing to look for)
		const ComputedStyle *si = styles.styles.get_or_null(i);
		any = si && (si->writing_mode != WRITING_MODE_HORIZONTAL_TB || si->display == DISPLAY_RUBY); // ruby restructures its boxes: not incremental either
	}
	tree.has_flows = any;
	if (!any || tree.boxes.size() < 1) {
		return false;
	}
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		tree.boxes[i].pstyle = tree.boxes[i].style;
	}
	const BoxId root = tree.root();
	Box &icb = b(0);
	icb.frame = root != INVALID_BOX && b(root).style ? frame_of_writing_mode(b(root).style->writing_mode) : (uint8_t)FRAME_H;
	icb.view_frame = FRAME_H;
	// Pre-order: a box's frame comes after its parent's and its containing block's.
	LocalVector<BoxId> stack;
	for (BoxId c = icb.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
		stack.push_back(c);
	}
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		const Box &parent = b(bx.parent);
		bx.frame = bx.style ? frame_of_writing_mode(bx.style->writing_mode) : parent.frame;
		uint8_t vf = parent.frame;
		if (bx.type != BOX_TEXT && bx.style && (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) && bx.containing_block != INVALID_BOX) {
			vf = b(bx.containing_block).frame; // placed by the layout of its containing block
		}
		bx.view_frame = vf;
		bx.frame_root = bx.frame != vf;
		bx.orthogonal = frame_vertical(bx.frame) != frame_vertical(vf);
		if (bx.frame_root && bx.type != BOX_TEXT && bx.type != BOX_INLINE) {
			bx.establishes_bfc = true; // a box of another flow is an independent formatting context
		}
		bx.rel_done = false;
		if (bx.has_rare()) {
			bx.rare_mut().cached_cross_min = -1.0f;
			bx.rare_mut().cached_cross_max = -1.0f;
		}
		if (vf != FRAME_H) {
			bx.style = frame_view_style(tree, bx.pstyle, vf);
			if (frame_vertical(vf)) {
				transpose_intrinsics(bx);
			}
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			stack.push_back(c);
		}
	}
	return true;
}

uint8_t FlowCtx::seat_in_page_frame(BoxId p_box) {
	Box &bx = b(p_box);
	if (!tree.has_flows || !bx.pstyle || bx.view_frame == FRAME_H) {
		return FRAME_H;
	}
	const uint8_t was = bx.view_frame;
	if (frame_vertical(bx.view_frame)) {
		transpose_intrinsics(bx);
	}
	bx.style = bx.pstyle;
	bx.view_frame = FRAME_H;
	bx.frame_root = bx.frame != FRAME_H;
	bx.orthogonal = frame_vertical(bx.frame);
	if (bx.frame_root && bx.type != BOX_TEXT && bx.type != BOX_INLINE) {
		bx.establishes_bfc = true;
	}
	bx.rel_done = false;
	if (bx.has_rare()) {
		bx.rare_mut().cached_cross_min = -1.0f;
		bx.rare_mut().cached_cross_max = -1.0f;
	}
	return was;
}

void FlowCtx::restore_frames() {
	if (!tree.has_flows) {
		return;
	}
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		Box &bx = tree.boxes[i];
		if (bx.pstyle) {
			bx.style = bx.pstyle;
		}
		if (i != 0 && frame_vertical(bx.view_frame)) {
			transpose_intrinsics(bx);
		}
		bx.view_frame = FRAME_H;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Mapping a laid-out subtree

void FlowCtx::map_frame_subtree(BoxId p_root, const FrameXf &p_xf) {
	if (p_xf.is_identity()) {
		return;
	}
	LocalVector<BoxId> stack;
	stack.push_back(p_root);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Box &bx = b(id);
		bx.border_rect = p_xf.rect(bx.border_rect);
		bx.margin = p_xf.edges(bx.margin);
		bx.border = p_xf.edges(bx.border);
		bx.padding = p_xf.edges(bx.padding);
		bx.scrollbar = p_xf.edges(bx.scrollbar);
		if (bx.has_rare()) { // (a box with none holds the defaults, which the map leaves as they are)
			bx.rare_mut().border_override = p_xf.edges(bx.rare().border_override);
			bx.rare_mut().rel_shift = p_xf.vec(bx.rare().rel_shift);
		}
		bx.anchor = bx.border_rect.position; // the cache keeps a box's geometry at its anchor: it goes where the map put the box
		if (bx.cross_valid) {
			bx.rare_mut().cross_rect = p_xf.rect(bx.rare().cross_rect);
		}
		if (bx.has_static_area) {
			bx.rare_mut().static_area = p_xf.rect(bx.rare().static_area);
		}
		if (bx.has_abspos_cb) {
			bx.rare_mut().abspos_cb = p_xf.rect(bx.rare().abspos_cb);
		}
		bx.first_baseline = NAN; // a baseline is along the block axis of the frame it was measured in
		bx.last_baseline = NAN;
		for (int i = 0; i < bx.text_fragments.size(); i++) {
			TextFragment &f = bx.text_fragments.write[i];
			f.rect = p_xf.rect(f.rect);
			const bool was_x = f.baseline_x;
			if (f.central) {
				bool unused = false;
				float alpha = f.alpha_baseline();
				p_xf.baseline(alpha, was_x, alpha, unused);
				f.set_alpha_baseline(alpha);
			}
			bool now_x = f.baseline_x;
			p_xf.baseline(f.baseline, was_x, f.baseline, now_x);
			f.baseline_x = now_x;
		}
		for (int i = 0; i < bx.hidden_text.size(); i++) {
			bx.hidden_text.write[i].rect = p_xf.rect(bx.hidden_text[i].rect);
		}
		for (int i = 0; i < bx.inline_fragments.size(); i++) {
			InlineFragment &f = bx.inline_fragments.write[i];
			f.border_rect = p_xf.rect(f.border_rect);
		}
		for (int i = 0; i < bx.block_fragments.size(); i++) {
			bx.block_fragments.write[i].border_rect = p_xf.rect(bx.block_fragments[i].border_rect);
		}
		for (int i = 0; i < bx.column_rules.size(); i++) {
			bx.column_rules.write[i] = p_xf.rect(bx.column_rules[i]);
		}
		for (int i = 0; i < bx.lines.size(); i++) {
			LineBox &l = bx.lines.write[i];
			l.rect = p_xf.rect(l.rect);
			p_xf.baseline(l.baseline, l.baseline_x, l.baseline, l.baseline_x);
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			const Box &cb = b(c);
			if (p_root != 0 && cb.type != BOX_TEXT && cb.style && (cb.style->position == POSITION_ABSOLUTE || cb.style->position == POSITION_FIXED) && cb.containing_block != INVALID_BOX) {
				// A positioned box whose containing block is above the mapped box is placed by that one, in its frame, later (or was, in
				// the layout before): this map does not reach it.
				bool inside = false;
				for (BoxId a = cb.containing_block; a != INVALID_BOX; a = b(a).parent) {
					if (a == p_root) {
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

// ---------------------------------------------------------------------------------------------------------------------
// Laying out a box of another flow

void LayoutEngine::layout_cross(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, bool p_origin_frame) {
	FlowCtx ctx(*this);
	Box &bx0 = tree->boxes[p_box];
	const uint8_t pf = bx0.view_frame, cf = bx0.frame;
	const bool orth = frame_vertical(pf) != frame_vertical(cf);
	// Called with the box at the origin (p_origin_frame), the caller places it after: where an earlier layout left it does not count.
	const Vector2 pos = p_origin_frame ? Vector2() : bx0.border_rect.position;
	const float saved_fw = bx0.forced_width, saved_fh = bx0.forced_height;
	AvailableSpace sp = p_space;
	float cbw = p_cb_width, cbh = p_cb_height;
	float fw = saved_fw, fh = saved_fh;
	if (orth) {
		// The box's inline size is what its parent calls its height (and the other way round). Its available inline size is the
		// parent's block size when that is definite, else the size of the initial containing block along that axis (CSS Writing
		// Modes 4 section 7.3.1).
		float avail_inline = p_space.height >= 0.0f ? p_space.height : (p_cb_height >= 0.0f ? p_cb_height : (frame_vertical(cf) ? phys_viewport.y : phys_viewport.x));
		AvailableSpace t;
		t.width_kind = AvailableSpace::DEFINITE;
		t.width = MAX(0.0f, avail_inline);
		t.height_kind = p_space.width_kind;
		t.height = p_space.width_kind == AvailableSpace::DEFINITE ? p_space.width : -1.0f;
		t.forced_width = p_space.forced_height;
		t.forced_height = p_space.forced_width;
		sp = t;
		cbw = p_cb_height;
		cbh = p_cb_width;
		SWAP(fw, fh);
	}
	const ComputedStyle *saved_style = bx0.style;
	const Vector2 saved_intrinsic = bx0.intrinsic_size;
	const float saved_ratio = bx0.intrinsic_ratio;
	const float saved_intrinsic_baseline = bx0.intrinsic_baseline;
	if (bx0.pstyle && saved_style == frame_view_style(*tree, bx0.pstyle, pf)) {
		bx0.style = frame_view_style(*tree, bx0.pstyle, cf);
	} else {
		// A copy of the style that something changed for a measurement (height_for_width()): relabelled, and gone with the tree.
		ComputedStyle *own = memnew(ComputedStyle);
		relabel_style(*own, *saved_style, pf, cf);
		tree->anonymous_styles.push_back(own);
		bx0.style = own;
	}
	if (orth) {
		transpose_intrinsics(bx0);
		// The percentages of the margins and the padding of a box of another flow are of the inline size of its containing block, which
		// is the containing block's width or height, not the box's own width (what the frame sees as its containing block's width).
		bool percent = false;
		for (int i = 0; i < 4; i++) {
			percent = percent || bx0.style->padding[i].has_percent() || bx0.style->margin[i].has_percent();
		}
		if (percent) {
			ComputedStyle *own = memnew(ComputedStyle);
			*own = *bx0.style;
			for (int i = 0; i < 4; i++) {
				if (own->padding[i].has_percent()) {
					own->padding[i] = Length::make_px(own->padding[i].resolve(p_cb_width));
				}
				if (own->margin[i].has_percent()) {
					own->margin[i] = Length::make_px(own->margin[i].resolve(p_cb_width));
				}
			}
			tree->anonymous_styles.push_back(own);
			bx0.style = own;
		}
	}
	if (bx0.cross_valid && bx0.rare().cross_pf == pf && bx0.rare().cross_cf == cf) {
		// An incremental layout, or a box measured before it is laid out: what is below was left in the parent's frame, and what is kept of
		// it (the cache, the lines of a paragraph) is as it was in this box's own.
		// Turn it back (the map layout_cross() applied last time, undone), so the boxes that did not change can be kept.
		const FrameXf was_to_page = frame_to_physical(cf, bx0.rare().cross_size);
		const FrameXf was_xf = was_to_page.then(physical_to_frame(pf, was_to_page.size(bx0.rare().cross_size)));
		ctx.shift_subtree(p_box, -bx0.rare().cross_rect.position, false);
		ctx.map_frame_subtree(p_box, was_xf.inverse());
		tree->boxes[p_box].lazy_origin = false;
	}
	Box &bx1 = tree->boxes[p_box];
	// The box is laid out again (what is below can still be kept): its own cache entries describe a size in its own frame, which
	// is not what it holds now, and a summary of it would be mapped with a size the geometry below does not have.
	bx1.cache_cur.valid = false;
	if (bx1.has_cache_prev()) {
		bx1.cache_prev_mut().valid = false;
	}
	bx1.summary_state = false;
	const uint32_t summary_start = summary_boxes.size();
	bx1.view_frame = cf;
	bx1.forced_width = fw;
	bx1.forced_height = fh;
	bx1.border_rect.position = Vector2();
	bx1.anchor = Vector2();
	// A box laid out again (a position-try fallback is tried over a box already laid out, the anchored layout repeats on a scroll) must
	// lay its positioned boxes out again too: layout_positioned() skips a box whose flag says its own frame already did.
	bx1.rel_done = false;
	layout_box(p_box, sp, cbw, cbh, false);
	ctx.apply_relative_offsets(p_box);
	if (cache_enabled) {
		ctx.settle_summaries(summary_start); // still in the box's own frame, which is what they are laid out in
	}
	Box &bx = tree->boxes[p_box];
	bx.rel_done = true;
	// Its own frame, then the page, then the parent's frame.
	const Vector2 own_size = bx.border_rect.size;
	const FrameXf to_page = frame_to_physical(cf, own_size);
	const Vector2 page_size = to_page.size(own_size);
	ctx.map_frame_subtree(p_box, to_page.then(physical_to_frame(pf, page_size)));
	bx.style = saved_style;
	bx.intrinsic_size = saved_intrinsic;
	bx.intrinsic_ratio = saved_ratio;
	bx.intrinsic_baseline = saved_intrinsic_baseline;
	bx.view_frame = pf;
	bx.forced_width = saved_fw;
	bx.forced_height = saved_fh;
	if (pos != Vector2()) {
		move_box(p_box, pos);
	}
	Box &done = tree->boxes[p_box];
	done.cross_valid = true;
	done.rare_mut().cross_rect = done.border_rect;
	done.rare_mut().cross_size = own_size;
	done.rare_mut().cross_pf = pf;
	done.rare_mut().cross_cf = cf;
}

float FlowCtx::intrinsic_cross(BoxId p_box, IntrinsicMode p_mode) {
	Box &bx = b(p_box);
	const float cache = p_mode == INTRINSIC_MIN ? bx.rare().cached_cross_min : bx.rare().cached_cross_max;
	if (cache >= 0.0f) {
		return cache;
	}
	float result = 0.0f;
	if (!bx.orthogonal) {
		// The same axes, the flow only runs the other way along the block axis: the inline size is the same in either frame.
		const uint8_t vf = bx.view_frame;
		bx.view_frame = bx.frame;
		result = intrinsic_border_width(p_box, p_mode);
		b(p_box).view_frame = vf;
	} else {
		// The size along the parent's x axis is the box's block size: lay it out at its own fit-content inline size and read it.
		const Rect2 saved_rect = bx.border_rect;
		const float saved_fw = bx.forced_width, saved_fh = bx.forced_height;
		const AvailableSpace saved_space = bx.last_space;
		const float saved_cbw = bx.last_cb_width, saved_cbh = bx.last_cb_height;
		const float saved_lfw = bx.last_forced_width, saved_lfh = bx.last_forced_height;
		const bool saved_has = bx.has_last_input;
		bx.forced_width = -1.0f;
		bx.forced_height = -1.0f;
		bx.border_rect.position = Vector2();
		AvailableSpace sp;
		sp.width_kind = AvailableSpace::MAX_CONTENT;
		sp.width = -1.0f;
		eng.layout_cross(p_box, sp, -1.0f, -1.0f, true);
		Box &after = b(p_box);
		result = after.border_rect.size.x;
		after.border_rect = saved_rect;
		after.forced_width = saved_fw;
		after.forced_height = saved_fh;
		after.last_space = saved_space;
		after.last_cb_width = saved_cbw;
		after.last_cb_height = saved_cbh;
		after.last_forced_width = saved_lfw;
		after.last_forced_height = saved_lfh;
		after.has_last_input = saved_has;
		after.cache_cur.valid = false;
		after.hfw_valid = false;
	}
	result = snap_lu(result);
	Box &out = b(p_box);
	if (out.orthogonal) {
		out.rare_mut().cached_cross_min = result; // its block size, whichever was asked for
		out.rare_mut().cached_cross_max = result;
	} else {
		(p_mode == INTRINSIC_MIN ? out.rare_mut().cached_cross_min : out.rare_mut().cached_cross_max) = result;
	}
	return result;
}

} // namespace HtmlUI
