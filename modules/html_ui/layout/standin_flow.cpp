/**************************************************************************/
/*  standin_flow.cpp                                                      */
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

#include "standin_flow.h"

#include "flexgrid_common.h"

// STAND-IN until flow lands (DELETE at merge): the minimum of the LayoutEngine and box helpers that flex_layout.cpp and
// grid_layout.cpp call, with simple block behaviour: a leaf box is as large as its Box::intrinsic_size (-1: no content),
// any other box stacks its children vertically. Also the few out-of-line members of the contract headers that the
// style and flow packages own and the tests link against (Length::resolve, Box::*_rect, LayoutTree::clear).

namespace HtmlUI {

float Length::resolve(float p_basis) const {
	return px + (p_basis < 0.0f ? 0.0f : percent * p_basis / 100.0f);
}

bool Length::operator==(const Length &p_other) const {
	return kind == p_other.kind && px == p_other.px && percent == p_other.percent;
}

Rect2 Box::content_rect() const {
	return Rect2(border_rect.position + Vector2(border.left + padding.left, border.top + padding.top),
			Vector2(border_rect.size.x - border.left - border.right - padding.left - padding.right,
					border_rect.size.y - border.top - border.bottom - padding.top - padding.bottom));
}
Rect2 Box::padding_rect() const {
	return Rect2(border_rect.position + Vector2(border.left, border.top),
			Vector2(border_rect.size.x - border.left - border.right, border_rect.size.y - border.top - border.bottom));
}
Rect2 Box::margin_rect() const {
	return Rect2(border_rect.position - Vector2(margin.left, margin.top),
			border_rect.size + Vector2(margin.left + margin.right, margin.top + margin.bottom));
}

void LayoutTree::clear() {
	for (ComputedStyle *s : anonymous_styles) {
		memdelete(s);
	}
	anonymous_styles.clear();
}

namespace StandIn {
void attach(LayoutEngine &p_engine, LayoutTree &p_tree) {
	// The stand-in layout() only records its arguments, so the Dom is never read: an unconstructed buffer will do.
	static StyleResult style_result;
	alignas(Dom) static char dom_storage[sizeof(Dom)];
	p_engine.layout(*reinterpret_cast<const Dom *>(dom_storage), style_result, Vector2(), p_tree);
}
HashMap<BoxId, float> min_content;
HashMap<BoxId, float> baseline;
HashSet<BoxId> text_leaf;
void (*layout_hook)(const Dom &, const StyleResult &, const Vector2 &, LayoutTree &) = nullptr;

void reset() {
	min_content.clear();
	baseline.clear();
	text_leaf.clear();
}
} // namespace StandIn

using namespace FlexGrid;


void LayoutEngine::resolve_box_edges(BoxId p_box, float p_cb_width) {
	Box &b = box(p_box);
	const ComputedStyle &s = *b.style;
	b.margin.top = resolve_px(s.margin[0], p_cb_width);
	b.margin.right = resolve_px(s.margin[1], p_cb_width);
	b.margin.bottom = resolve_px(s.margin[2], p_cb_width);
	b.margin.left = resolve_px(s.margin[3], p_cb_width);
	b.padding.top = resolve_px(s.padding[0], p_cb_width);
	b.padding.right = resolve_px(s.padding[1], p_cb_width);
	b.padding.bottom = resolve_px(s.padding[2], p_cb_width);
	b.padding.left = resolve_px(s.padding[3], p_cb_width);
	b.border.top = s.border_width[0];
	b.border.right = s.border_width[1];
	b.border.bottom = s.border_width[2];
	b.border.left = s.border_width[3];
}

float LayoutEngine::content_to_border_width(BoxId p_box, float p_content_width) {
	return p_content_width + pb_horizontal(box(p_box));
}
float LayoutEngine::content_to_border_height(BoxId p_box, float p_content_height) {
	return p_content_height + pb_vertical(box(p_box));
}

static float standin_to_border(LayoutEngine &e, BoxId p_box, const Length &p_len, bool p_h, float p_basis, float p_default) {
	if (p_len.kind != Length::FIXED || (p_len.has_percent() && p_basis < 0.0f)) {
		return p_default;
	}
	const Box &b = e.box(p_box);
	const float v = MAX(0.0f, p_len.resolve(p_basis));
	const float pb = p_h ? pb_horizontal(b) : pb_vertical(b);
	return b.style->box_sizing == BOX_SIZING_BORDER_BOX ? MAX(v, pb) : v + pb;
}

float LayoutEngine::clamp_width(BoxId p_box, float p_w, float p_cb_width) {
	const ComputedStyle &s = *box(p_box).style;
	const float mx = standin_to_border(*this, p_box, s.max_width, true, p_cb_width, INFINITY);
	const float mn = standin_to_border(*this, p_box, s.min_width, true, p_cb_width, 0.0f);
	return MAX(MIN(p_w, mx), MAX(mn, pb_horizontal(box(p_box))));
}
float LayoutEngine::clamp_height(BoxId p_box, float p_h, float p_cb_height) {
	const ComputedStyle &s = *box(p_box).style;
	const float mx = standin_to_border(*this, p_box, s.max_height, false, p_cb_height, INFINITY);
	const float mn = standin_to_border(*this, p_box, s.min_height, false, p_cb_height, 0.0f);
	return MAX(MIN(p_h, mx), MAX(mn, pb_vertical(box(p_box))));
}

void LayoutEngine::move_box(BoxId p_box, const Vector2 &p_delta) {
	Box &b = box(p_box);
	b.border_rect.position += p_delta;
	if (!Math::is_nan(b.first_baseline)) {
		b.first_baseline += p_delta.y;
	}
	if (!Math::is_nan(b.last_baseline)) {
		b.last_baseline += p_delta.y;
	}
	if (b.has_static_area) {
		b.static_area.position += p_delta;
	}
	if (b.has_abspos_cb) {
		b.abspos_cb.position += p_delta;
	}
	for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
		move_box(c, p_delta);
	}
}

static bool standin_is_leaf(LayoutEngine &e, BoxId p_box) {
	return e.box(p_box).first_child == INVALID_BOX;
}

float LayoutEngine::min_content_width(BoxId p_box) {
	Box &b = box(p_box);
	const ComputedStyle &s = *b.style;
	const float pb = style_pb(s, true);
	if (b.type == BOX_FLEX) {
		return flex_intrinsic_width(p_box, false);
	}
	if (b.type == BOX_GRID) {
		return grid_intrinsic_width(p_box, false);
	}
	if (standin_is_leaf(*this, p_box)) {
		const HashMap<BoxId, float>::Iterator it = StandIn::min_content.find(p_box);
		if (it) {
			return it->value + pb;
		}
		return MAX(0.0f, b.intrinsic_size.x) + pb;
	}
	float w = 0.0f;
	for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
		w = MAX(w, min_content_width(c) + resolve_px(box(c).style->margin[1], -1) + resolve_px(box(c).style->margin[3], -1));
	}
	return w + pb;
}

float LayoutEngine::max_content_width(BoxId p_box) {
	Box &b = box(p_box);
	const ComputedStyle &s = *b.style;
	const float pb = style_pb(s, true);
	if (b.type == BOX_FLEX) {
		return flex_intrinsic_width(p_box, true);
	}
	if (b.type == BOX_GRID) {
		return grid_intrinsic_width(p_box, true);
	}
	if (standin_is_leaf(*this, p_box)) {
		return MAX(0.0f, b.intrinsic_size.x) + pb;
	}
	float w = 0.0f;
	for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
		w = MAX(w, max_content_width(c) + resolve_px(box(c).style->margin[1], -1) + resolve_px(box(c).style->margin[3], -1));
	}
	return w + pb;
}

float LayoutEngine::height_for_width(BoxId p_box, float p_border_box_width) {
	// Lays the box out at that width (which also leaves its baselines up to date) and reports its height.
	layout_forced(*this, p_box, p_border_box_width, -1.0f, p_border_box_width, -1.0f);
	return box(p_box).border_rect.size.y;
}

void LayoutEngine::layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	dom = &p_dom;
	styles = &p_styles;
	tree = &r_tree;
	r_tree.viewport_width = p_viewport.x;
	r_tree.viewport_height = p_viewport.y;
	if (StandIn::layout_hook) {
		StandIn::layout_hook(p_dom, p_styles, p_viewport, r_tree);
	}
}

void LayoutEngine::layout_box(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	Box &b = box(p_box);
	if (b.type == BOX_FLEX) {
		layout_flex_container(p_box, p_space, p_cb_width, p_cb_height);
	} else if (b.type == BOX_GRID) {
		layout_grid_container(p_box, p_space, p_cb_width, p_cb_height);
	} else {
		layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
	}
}

void LayoutEngine::layout_block_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	resolve_box_edges(p_box, p_cb_width);
	Box &b = box(p_box);
	const ComputedStyle &s = *b.style;
	const float pbh = pb_horizontal(b);
	const float pbv = pb_vertical(b);
	const bool leaf = b.first_child == INVALID_BOX;
	float w = b.forced_width;
	if (w < 0.0f) {
		w = length_to_border_box(*this, p_box, s.width, true, p_cb_width, p_space.width);
		if (w < 0.0f) {
			w = leaf && b.intrinsic_size.x >= 0.0f ? b.intrinsic_size.x + pbh : MAX(0.0f, p_space.width - b.margin.left - b.margin.right);
		}
		w = clamp_width(p_box, w, p_cb_width);
	}
	float h = b.forced_height;
	if (h < 0.0f) {
		h = length_to_border_box(*this, p_box, s.height, false, p_cb_height);
		if (h >= 0.0f) {
			h = clamp_height(p_box, h, p_cb_height);
		}
	}
	b.first_baseline = NAN;
	b.last_baseline = NAN;
	const Vector2 origin = b.border_rect.position;
	const Vector2 content_origin = origin + Vector2(b.border.left + b.padding.left, b.border.top + b.padding.top);
	float content_h = 0.0f;
	if (leaf) {
		const float ch = MAX(0.0f, b.intrinsic_size.y);
		if (StandIn::text_leaf.has(p_box)) {
			const float cw = MAX(1.0f, w - pbh);
			content_h = ch * MAX(1.0f, Math::ceil(MAX(0.0f, b.intrinsic_size.x) / cw - 0.0001f));
		} else {
			content_h = ch;
		}
		const HashMap<BoxId, float>::Iterator it = StandIn::baseline.find(p_box);
		if (it) {
			b.first_baseline = content_origin.y + it->value;
			b.last_baseline = b.first_baseline;
		}
	} else {
		float y = 0.0f;
		const float cw = w - pbh;
		for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			resolve_box_edges(c, cw);
			Box &cb = box(c);
			cb.border_rect.position = content_origin + Vector2(cb.margin.left, y + cb.margin.top);
			AvailableSpace sp;
			sp.width = cw;
			layout_box(c, sp, cw, h >= 0.0f ? h - pbv : -1.0f);
			Box &cb2 = box(c);
			y += cb2.margin.top + cb2.border_rect.size.y + cb2.margin.bottom;
		}
		content_h = y;
		const Box &first = box(b.first_child);
		b.first_baseline = first.first_baseline;
		b.last_baseline = first.last_baseline;
	}
	if (h < 0.0f) {
		h = clamp_height(p_box, content_h + pbv, p_cb_height);
	}
	box(p_box).border_rect.size = Vector2(w, h);
}

void LayoutEngine::layout_replaced(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
}

} // namespace HtmlUI
