/**************************************************************************/
/*  flex_layout.cpp                                                       */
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

#include "flexgrid_common.h"

#include "core/templates/local_vector.h"
#include "core/templates/sort_array.h"

// Flexbox layout: CSS Flexible Box Layout Module Level 1, section 9 (the flex layout algorithm), section 4.1 (static
// position of out-of-flow children), section 4.5 (automatic minimum size), section 8.5 (baselines) and section 9.9
// (intrinsic sizes, as Chrome computes them).
// The structure of the algorithm (line collection, resolving flexible lengths with freezing, cross sizing, alignment)
// follows Taffy's src/compute/flexbox.rs (MIT, https://github.com/DioxusLabs/taffy) and Ladybird's
// Libraries/LibWeb/Layout/FlexFormattingContext.cpp (BSD-2-Clause); the code is written for this box tree and the
// shared LayoutEngine helpers, and rounds to Chrome's 1/64 px LayoutUnit.

namespace HtmlUI {

namespace {

using namespace FlexGrid;

struct FlexItem {
	BoxId id = INVALID_BOX;
	int order = 0;
	int index = 0;
	float m[4] = {}; // margins, physical: top right bottom left
	bool am[4] = {}; // margin is auto
	float pb_main = 0.0f;
	float pb_cross = 0.0f;
	float grow = 0.0f;
	float shrink = 1.0f;
	float base = 0.0f; // flex base size, border box
	float hyp = 0.0f; // hypothetical main size
	float target = 0.0f; // used main size
	float unclamped = 0.0f;
	float min_auto = 0.0f;
	bool min_auto_applies = false;
	bool frozen = false;
	float cross = 0.0f; // border-box cross size
	float cross_forced = -1.0f; // the cross size passed to layout (-1: the item decides)
	bool cross_auto = true;
	AxisPos align = POS_START;
	float off_first = 0.0f; // first/last baseline, from the border box top (row containers)
	float off_last = 0.0f;
	float main_pos = 0.0f; // forward position of the margin box, relative to the content box / the line
	float cross_pos = 0.0f;
	float laid_w = -2.0f;
	float laid_h = -2.0f;
};

struct FlexItemOrder {
	const LocalVector<FlexItem> *items;
	bool operator()(int p_a, int p_b) const {
		const FlexItem &a = (*items)[p_a];
		const FlexItem &b = (*items)[p_b];
		return a.order != b.order ? a.order < b.order : a.index < b.index;
	}
};

struct FlexLine {
	int begin = 0;
	int end = 0; // exclusive
	float cross = 0.0f;
	float cross_pos = 0.0f;
	float main_sum = 0.0f; // sum of outer hypothetical sizes + gaps
};

class FlexLayout {
	LayoutEngine &e;
	BoxId id;
	const ComputedStyle &style;

	bool row = true;
	bool main_rev = false;
	bool cross_rev = false;
	bool wrap = false;
	bool rtl = false;
	AxisInfo main_ax;
	AxisInfo cross_ax;

	ContainerSizes cs;
	float inner_main = -1.0f; // content box main size, -1 while indefinite
	float inner_cross = -1.0f;
	float gap_main = 0.0f;
	float gap_cross = 0.0f;

	LocalVector<FlexItem> items;
	LocalVector<FlexLine> lines;
	LocalVector<BoxId> out_of_flow;

	int main_start_side() const { return row ? (main_rev ? 1 : 3) : (main_rev ? 2 : 0); }
	int main_end_side() const { return row ? (main_rev ? 3 : 1) : (main_rev ? 0 : 2); }
	int cross_start_side() const { return row ? (cross_rev ? 2 : 0) : (cross_rev ? 1 : 3); }
	int cross_end_side() const { return row ? (cross_rev ? 0 : 2) : (cross_rev ? 3 : 1); }

	float ms(const FlexItem &p_it) const { return p_it.m[main_start_side()]; }
	float me(const FlexItem &p_it) const { return p_it.m[main_end_side()]; }
	float cms(const FlexItem &p_it) const { return p_it.m[cross_start_side()]; }
	float cme(const FlexItem &p_it) const { return p_it.m[cross_end_side()]; }
	float outer_main(const FlexItem &p_it, float p_size) const { return p_size + ms(p_it) + me(p_it); }
	float outer_cross(const FlexItem &p_it) const { return p_it.cross + cms(p_it) + cme(p_it); }
	bool has_auto_cross_margin(const FlexItem &p_it) const { return p_it.am[cross_start_side()] || p_it.am[cross_end_side()]; }

	float clamp_main(const FlexItem &p_it, float p_value) {
		float r = row ? e.clamp_width(p_it.id, p_value, cs.content_w) : e.clamp_height(p_it.id, p_value, cs.content_h);
		if (p_it.min_auto_applies) {
			r = MAX(r, p_it.min_auto);
		}
		return MAX(r, p_it.pb_main);
	}
	float clamp_cross(const FlexItem &p_it, float p_value) {
		const float r = row ? e.clamp_height(p_it.id, p_value, cs.content_h) : e.clamp_width(p_it.id, p_value, cs.content_w);
		return MAX(r, p_it.pb_cross);
	}

	float container_cross_clamp(float p_inner) {
		// Clamps a content-box cross size of the container by its own min/max cross size.
		if (row) {
			return e.clamp_height(id, p_inner + cs.pbv, cs.cb_h) - cs.pbv;
		}
		return e.clamp_width(id, p_inner + cs.pbh, -1.0f) - cs.pbh;
	}

	void collect_items();
	void resolve_item_cross_alignment(FlexItem &p_it);
	float column_cross_width(FlexItem &p_it);
	float definite_cross(FlexItem &p_it);
	void compute_base_size(FlexItem &p_it);
	void compute_min_auto(FlexItem &p_it);
	void collect_lines();
	void resolve_flexible_lengths(FlexLine &p_line);
	void measure_cross(FlexItem &p_it);
	void layout_item(FlexItem &p_it, float p_w, float p_h);
	void compute_line_cross(FlexLine &p_line);
	void align_lines();
	void align_main(FlexLine &p_line);
	void align_cross(FlexLine &p_line);
	void finish_items();
	void set_baselines(const Vector2 &p_origin);
	void place_out_of_flow(const Vector2 &p_content_origin);

public:
	FlexLayout(LayoutEngine &p_engine, BoxId p_id) :
			e(p_engine), id(p_id), style(*p_engine.box(p_id).style) {}
	void run(const AvailableSpace &p_space, float p_cb_w, float p_cb_h);
};

void FlexLayout::resolve_item_cross_alignment(FlexItem &p_it) {
	const ComputedStyle &s = *e.box(p_it.id).style;
	const AlignValue &av = s.align_self.value == ALIGN_AUTO ? style.align_items : s.align_self;
	AxisPos pos = map_alignment(av.value, cross_ax);
	if (!row && (pos == POS_BASELINE || pos == POS_LAST_BASELINE)) {
		pos = POS_START; // The cross axis of a column container is an inline axis: baselines fall back to start.
	}
	p_it.align = pos;
	p_it.cross_auto = true;
	const Length &cross_prop = row ? s.height : s.width;
	if (cross_prop.kind != Length::FIXED && cross_prop.calc.is_valid()) {
		p_it.cross_auto = false; // calc-size() on a keyword: the item's own layout gives its size, it is not stretched
	} else if (cross_prop.kind != Length::AUTO) {
		const float v = length_to_border_box(e, p_it.id, cross_prop, !row, row ? cs.content_h : cs.content_w);
		if (v >= 0.0f) {
			p_it.cross_auto = false;
		}
	}
}

void FlexLayout::collect_items() {
	LocalVector<BoxId> children;
	for (BoxId c = e.box(id).first_child; c != INVALID_BOX; c = e.box(c).next_sibling) {
		children.push_back(c);
	}
	LocalVector<FlexItem> unsorted;
	for (BoxId c : children) {
		const ComputedStyle &s = *e.box(c).style;
		if (s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED) {
			out_of_flow.push_back(c);
			continue;
		}
		FlexItem it;
		it.id = c;
		it.index = (int)unsorted.size();
		it.order = s.order;
		e.resolve_box_edges(c, cs.content_w);
		const Box &cb = e.box(c);
		it.m[0] = cb.margin.top;
		it.m[1] = cb.margin.right;
		it.m[2] = cb.margin.bottom;
		it.m[3] = cb.margin.left;
		for (int i = 0; i < 4; i++) {
			it.am[i] = s.margin[i].is_auto();
			if (it.am[i]) {
				it.m[i] = 0.0f;
			}
		}
		it.pb_main = row ? pb_horizontal(cb) : pb_vertical(cb);
		it.pb_cross = row ? pb_vertical(cb) : pb_horizontal(cb);
		it.grow = MAX(0.0f, s.flex_grow);
		it.shrink = MAX(0.0f, s.flex_shrink);
		unsorted.push_back(it);
	}
	// Order-modified document order: stable sort by `order`.
	LocalVector<int> idx;
	bool sorted = true;
	for (uint32_t i = 0; i < unsorted.size(); i++) {
		idx.push_back((int)i);
		if (i > 0 && unsorted[i].order < unsorted[i - 1].order) {
			sorted = false;
		}
	}
	if (!sorted) {
		FlexItemOrder cmp = { &unsorted };
		SortArray<int, FlexItemOrder> sorter;
		sorter.compare = cmp;
		sorter.sort(idx.ptr(), idx.size());
	}
	for (int i : idx) {
		items.push_back(unsorted[i]);
	}
	for (FlexItem &it : items) {
		resolve_item_cross_alignment(it);
	}
}

// The border-box width a column container item gets when laid out (its cross size): definite width, else stretched to the
// container, else fit-content.
float FlexLayout::column_cross_width(FlexItem &p_it) {
	const ComputedStyle &s = *e.box(p_it.id).style;
	const float avail = MAX(0.0f, cs.content_w - p_it.m[1] - p_it.m[3]);
	float w = length_to_border_box(e, p_it.id, s.width, true, cs.content_w, avail);
	if (w < 0.0f) {
		const bool stretch = p_it.align == POS_STRETCH && !has_auto_cross_margin(p_it);
		if (stretch) {
			w = avail;
		} else {
			w = MIN(MAX(e.min_content_width(p_it.id), avail), e.max_content_width(p_it.id));
		}
		const float ratio = effective_ratio(e.box(p_it.id));
		if (ratio > 0.0f && s.height.kind == Length::FIXED && !stretch) {
			const float h = length_to_border_box(e, p_it.id, s.height, false, cs.content_h);
			if (h >= 0.0f) {
				w = transfer_size(e.box(p_it.id), ratio, h, true);
			}
		}
	}
	return snap(MAX(e.clamp_width(p_it.id, w, cs.content_w), p_it.pb_cross));
}

// The item's border-box cross size when it is already known before the main size is (CSS Flexbox 9.8 definite sizes), else -1.
float FlexLayout::definite_cross(FlexItem &p_it) {
	if (!row) {
		return p_it.cross;
	}
	const ComputedStyle &s = *e.box(p_it.id).style;
	const float v = length_to_border_box(e, p_it.id, s.height, false, cs.content_h);
	if (v >= 0.0f) {
		return snap(clamp_cross(p_it, v));
	}
	if (!wrap && inner_cross >= 0.0f && p_it.align == POS_STRETCH && p_it.cross_auto && !has_auto_cross_margin(p_it)) {
		return snap(clamp_cross(p_it, inner_cross - cms(p_it) - cme(p_it)));
	}
	return -1.0f;
}

void FlexLayout::compute_base_size(FlexItem &p_it) {
	Box &c = e.box(p_it.id);
	const ComputedStyle &s = *c.style;
	const Length &used = s.flex_basis.kind == Length::AUTO ? (row ? s.width : s.height) : s.flex_basis;
	const float basis = row ? cs.content_w : cs.content_h;
	const float avail = row ? MAX(0.0f, cs.content_w - ms(p_it) - me(p_it)) : -1.0f;
	float v = length_to_border_box(e, p_it.id, used, row, basis, avail);
	if (v < 0.0f) {
		const float ratio = effective_ratio(c);
		const float dc = ratio > 0.0f ? definite_cross(p_it) : -1.0f;
		if (ratio > 0.0f && dc >= 0.0f) {
			v = transfer_size(c, ratio, dc, row);
		} else if (row) {
			v = e.max_content_width(p_it.id);
		} else {
			v = e.height_for_width(p_it.id, p_it.cross);
		}
	}
	if (used.kind != Length::FIXED && used.calc.is_valid()) {
		v = LayoutEngine::apply_calc_size(used, v, p_it.pb_main, s.box_sizing == BOX_SIZING_BORDER_BOX, basis); // calc-size() on a keyword
	}
	p_it.base = snap(MAX(v, p_it.pb_main));
}

// Automatic minimum size of a flex item (CSS Flexbox 4.5).
void FlexLayout::compute_min_auto(FlexItem &p_it) {
	Box &c = e.box(p_it.id);
	const ComputedStyle &s = *c.style;
	p_it.min_auto_applies = false;
	if ((row ? s.min_width : s.min_height).kind != Length::AUTO) {
		return;
	}
	const Overflow ov = row ? s.overflow_x : s.overflow_y;
	if (ov != OVERFLOW_VISIBLE && ov != OVERFLOW_CLIP) {
		return; // A scroll container's automatic minimum is 0.
	}
	const Length &prop = row ? s.width : s.height;
	float specified = -1.0f;
	if (prop.kind == Length::FIXED) {
		specified = length_to_border_box(e, p_it.id, prop, row, row ? cs.content_w : cs.content_h);
	}
	float content = row ? e.min_content_width(p_it.id) : e.height_for_width(p_it.id, p_it.cross);
	const float ratio = effective_ratio(c);
	float transferred = -1.0f;
	if (ratio > 0.0f && specified < 0.0f && prop.kind == Length::AUTO) {
		const float dc = definite_cross(p_it);
		if (dc >= 0.0f) {
			transferred = transfer_size(c, ratio, dc, row);
		}
	}
	float m = content;
	if (specified >= 0.0f) {
		m = MIN(specified, content);
	} else if (transferred >= 0.0f) {
		m = MIN(transferred, content);
	}
	const float max_main = row ? e.clamp_width(p_it.id, 1e9f, cs.content_w) : e.clamp_height(p_it.id, 1e9f, cs.content_h);
	if (max_main < 1e8f) {
		m = MIN(m, max_main);
	}
	p_it.min_auto = snap(MAX(m, p_it.pb_main));
	p_it.min_auto_applies = true;
}

void FlexLayout::collect_lines() {
	float avail = inner_main;
	if (avail < 0.0f) {
		const float mx = e.clamp_height(id, 1e9f, cs.cb_h);
		avail = mx < 1e8f ? MAX(0.0f, mx - cs.pbv) : INFINITY;
	}
	FlexLine line;
	float sum = 0.0f;
	const int n = (int)items.size();
	for (int i = 0; i < n; i++) {
		const FlexItem &it = items[i];
		const float outer = outer_main(it, it.hyp);
		const bool first = i == line.begin;
		if (wrap && !first && sum + gap_main + outer > avail + 0.0001f) {
			line.end = i;
			line.main_sum = sum;
			lines.push_back(line);
			line = FlexLine();
			line.begin = i;
			sum = 0.0f;
		}
		sum += (i == line.begin ? 0.0f : gap_main) + outer;
	}
	line.end = n;
	line.main_sum = sum;
	if (n > 0 || lines.is_empty()) {
		lines.push_back(line);
	}
}

// CSS Flexbox 9.7 "Resolving Flexible Lengths".
void FlexLayout::resolve_flexible_lengths(FlexLine &p_line) {
	const int n = p_line.end - p_line.begin;
	if (n <= 0) {
		return;
	}
	const float gaps = gap_main * (n - 1);
	float sum_hyp = gaps;
	for (int i = p_line.begin; i < p_line.end; i++) {
		sum_hyp += outer_main(items[i], items[i].hyp);
	}
	const bool use_grow = sum_hyp < inner_main;
	for (int i = p_line.begin; i < p_line.end; i++) {
		FlexItem &it = items[i];
		const float factor = use_grow ? it.grow : it.shrink;
		it.frozen = false;
		it.target = it.base;
		if (factor == 0.0f || (use_grow && it.base > it.hyp) || (!use_grow && it.base < it.hyp)) {
			it.frozen = true;
			it.target = it.hyp;
		}
	}
	auto used_space = [&]() {
		float used = gaps;
		for (int i = p_line.begin; i < p_line.end; i++) {
			const FlexItem &it = items[i];
			used += outer_main(it, it.frozen ? it.target : it.base);
		}
		return used;
	};
	const float initial_free = inner_main - used_space();
	for (int guard = 0; guard <= n; guard++) {
		bool all_frozen = true;
		float sum_factors = 0.0f;
		float sum_scaled = 0.0f;
		for (int i = p_line.begin; i < p_line.end; i++) {
			const FlexItem &it = items[i];
			if (it.frozen) {
				continue;
			}
			all_frozen = false;
			sum_factors += use_grow ? it.grow : it.shrink;
			sum_scaled += it.shrink * MAX(0.0f, it.base - it.pb_main);
		}
		if (all_frozen) {
			break;
		}
		float remaining = inner_main - used_space();
		if (sum_factors < 1.0f) {
			const float scaled = initial_free * sum_factors;
			if (Math::abs(scaled) < Math::abs(remaining)) {
				remaining = scaled;
			}
		}
		float rem = remaining;
		float rem_weight = use_grow ? sum_factors : sum_scaled;
		for (int i = p_line.begin; i < p_line.end; i++) {
			FlexItem &it = items[i];
			if (it.frozen) {
				continue;
			}
			const float weight = use_grow ? it.grow : it.shrink * MAX(0.0f, it.base - it.pb_main);
			float share = 0.0f;
			if (remaining != 0.0f && rem_weight > 0.0f && weight > 0.0f) {
				// Each item takes its share of what is left, so the rounding to 1/64 px never loses space.
				share = snap(rem * weight / rem_weight);
				rem -= share;
				rem_weight -= weight;
			}
			it.unclamped = it.base + share; // `remaining` is signed: a shrink share is negative.
		}
		// Fix min/max violations (9.7 step 4 e-f), then freeze.
		float total_violation = 0.0f;
		for (int i = p_line.begin; i < p_line.end; i++) {
			FlexItem &it = items[i];
			if (it.frozen) {
				continue;
			}
			it.target = snap(clamp_main(it, it.unclamped));
			total_violation += it.target - it.unclamped;
		}
		for (int i = p_line.begin; i < p_line.end; i++) {
			FlexItem &it = items[i];
			if (it.frozen) {
				continue;
			}
			const float v = it.target - it.unclamped;
			if (Math::is_zero_approx(total_violation) || (total_violation > 0.0f && v > 0.0f) || (total_violation < 0.0f && v < 0.0f)) {
				it.frozen = true;
			}
		}
	}
}

void FlexLayout::layout_item(FlexItem &p_it, float p_w, float p_h) {
	layout_forced(e, p_it.id, p_w, p_h, cs.content_w, cs.content_h);
	p_it.laid_w = p_w;
	p_it.laid_h = p_h;
}

// Hypothetical cross size (CSS Flexbox 9.4.7); row items are laid out at their used width, which also gives their baselines.
void FlexLayout::measure_cross(FlexItem &p_it) {
	if (!row) {
		return;
	}
	Box &c = e.box(p_it.id);
	const ComputedStyle &s = *c.style;
	const float fw = p_it.target;
	float fh = -1.0f;
	const float v = length_to_border_box(e, p_it.id, s.height, false, cs.content_h);
	if (v >= 0.0f) {
		fh = snap(clamp_cross(p_it, v));
	} else if (!wrap && inner_cross >= 0.0f && p_it.align == POS_STRETCH && p_it.cross_auto && !has_auto_cross_margin(p_it)) {
		fh = snap(clamp_cross(p_it, inner_cross - cms(p_it) - cme(p_it)));
	} else {
		const float ratio = effective_ratio(c);
		if (ratio > 0.0f) {
			fh = snap(clamp_cross(p_it, transfer_size(c, ratio, fw, false)));
		}
	}
	layout_item(p_it, fw, fh);
	const Box &after = e.box(p_it.id);
	p_it.cross = snap(after.border_rect.size.y);
	p_it.cross_forced = fh;
	const float top = after.border_rect.position.y;
	p_it.off_first = Math::is_nan(after.first_baseline) ? p_it.cross : after.first_baseline - top;
	p_it.off_last = Math::is_nan(after.last_baseline) ? (Math::is_nan(after.first_baseline) ? p_it.cross : after.first_baseline - top) : after.last_baseline - top;
}

// The distance from the margin box's cross-start edge to the item's baseline (forward direction).
static inline float baseline_from_start(float p_start_margin, float p_end_margin, float p_cross, float p_off, bool p_reversed) {
	return p_reversed ? p_end_margin + (p_cross - p_off) : p_start_margin + p_off;
}

void FlexLayout::compute_line_cross(FlexLine &p_line) {
	float max_outer = 0.0f;
	float asc_first = 0.0f, desc_first = 0.0f, asc_last = 0.0f, desc_last = 0.0f;
	bool any_first = false, any_last = false;
	for (int i = p_line.begin; i < p_line.end; i++) {
		const FlexItem &it = items[i];
		const float outer = outer_cross(it);
		if (row && !has_auto_cross_margin(it) && it.align == POS_BASELINE) {
			const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_first, cross_rev);
			asc_first = any_first ? MAX(asc_first, b) : b;
			desc_first = any_first ? MAX(desc_first, outer - b) : outer - b;
			any_first = true;
		} else if (row && !has_auto_cross_margin(it) && it.align == POS_LAST_BASELINE) {
			const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_last, cross_rev);
			asc_last = any_last ? MAX(asc_last, b) : b;
			desc_last = any_last ? MAX(desc_last, outer - b) : outer - b;
			any_last = true;
		} else {
			max_outer = MAX(max_outer, outer);
		}
	}
	if (any_first) {
		max_outer = MAX(max_outer, asc_first + desc_first);
	}
	if (any_last) {
		max_outer = MAX(max_outer, asc_last + desc_last);
	}
	if (!wrap && inner_cross >= 0.0f) {
		p_line.cross = inner_cross;
	} else if (!wrap) {
		p_line.cross = snap(container_cross_clamp(max_outer));
	} else {
		p_line.cross = snap(max_outer);
	}
}

// align-content: positions the lines in the container's content box (CSS Flexbox 9.4.9, 9.4.10).
void FlexLayout::align_lines() {
	const int n = (int)lines.size();
	float total = gap_cross * (n - 1);
	for (const FlexLine &l : lines) {
		total += l.cross;
	}
	if (inner_cross < 0.0f) {
		inner_cross = snap(container_cross_clamp(total));
	}
	float free = inner_cross - total;
	float lead = 0.0f;
	float between = 0.0f;
	if (n == 1 && !wrap) {
		lines[0].cross = inner_cross;
		lines[0].cross_pos = 0.0f;
		return;
	}
	const AlignValue &ac = style.align_content;
	Alignment a = ac.value;
	if (a == ALIGN_NORMAL || a == ALIGN_AUTO) {
		a = ALIGN_STRETCH;
	}
	AxisPos pos = POS_START;
	switch (a) {
		case ALIGN_SPACE_BETWEEN:
			if (free > 0.0f && n > 1) {
				between = free / (n - 1);
			}
			break;
		case ALIGN_SPACE_AROUND:
			if (free > 0.0f) {
				between = free / n;
				lead = between / 2.0f;
			} else {
				lead = free / 2.0f;
			}
			break;
		case ALIGN_SPACE_EVENLY:
			if (free > 0.0f) {
				between = free / (n + 1);
				lead = between;
			} else {
				lead = free / 2.0f;
			}
			break;
		case ALIGN_STRETCH:
			if (free > 0.0f) {
				const float add = free / n;
				for (FlexLine &l : lines) {
					l.cross += add;
				}
			}
			break;
		default:
			pos = map_alignment(a, cross_ax);
			if (ac.safe && free < 0.0f) {
				pos = POS_START;
			}
			if (pos == POS_END) {
				lead = free;
			} else if (pos == POS_CENTER) {
				lead = free / 2.0f;
			}
			break;
	}
	float p = lead;
	for (FlexLine &l : lines) {
		l.cross_pos = snap(p);
		p += l.cross + gap_cross + between;
	}
}

// justify-content and auto margins on the main axis (CSS Flexbox 9.5).
void FlexLayout::align_main(FlexLine &p_line) {
	const int n = p_line.end - p_line.begin;
	if (n <= 0) {
		return;
	}
	float used = gap_main * (n - 1);
	int autos = 0;
	for (int i = p_line.begin; i < p_line.end; i++) {
		const FlexItem &it = items[i];
		used += outer_main(it, it.target);
		autos += (int)it.am[main_start_side()] + (int)it.am[main_end_side()];
	}
	float free = inner_main - used;
	float lead = 0.0f;
	float between = 0.0f;
	if (autos > 0) {
		if (free > 0.0f) {
			const float each = free / autos;
			for (int i = p_line.begin; i < p_line.end; i++) {
				FlexItem &it = items[i];
				if (it.am[main_start_side()]) {
					it.m[main_start_side()] = snap(each);
				}
				if (it.am[main_end_side()]) {
					it.m[main_end_side()] = snap(each);
				}
			}
		}
	} else {
		const AlignValue &jc = style.justify_content;
		switch (jc.value) {
			case ALIGN_SPACE_BETWEEN:
				if (free > 0.0f && n > 1) {
					between = free / (n - 1);
				}
				break;
			case ALIGN_SPACE_AROUND:
				if (free > 0.0f) {
					between = free / n;
					lead = between / 2.0f;
				} else {
					lead = free / 2.0f;
				}
				break;
			case ALIGN_SPACE_EVENLY:
				if (free > 0.0f) {
					between = free / (n + 1);
					lead = between;
				} else {
					lead = free / 2.0f;
				}
				break;
			default: {
				AxisPos pos = map_alignment(jc.value, main_ax);
				if (pos == POS_STRETCH || pos == POS_BASELINE || pos == POS_LAST_BASELINE) {
					pos = POS_START;
				}
				if (jc.safe && free < 0.0f) {
					pos = POS_START;
				}
				if (pos == POS_END) {
					lead = free;
				} else if (pos == POS_CENTER) {
					lead = free / 2.0f;
				}
				break;
			}
		}
	}
	float p = lead;
	for (int i = p_line.begin; i < p_line.end; i++) {
		FlexItem &it = items[i];
		it.main_pos = snap(p);
		p += outer_main(it, it.target) + gap_main + between;
	}
}

// Cross-axis alignment of the items of one line (CSS Flexbox 9.6), once the line's cross size is final.
void FlexLayout::align_cross(FlexLine &p_line) {
	float asc_first = 0.0f, asc_last = 0.0f, desc_last = 0.0f;
	bool any_first = false, any_last = false;
	for (int i = p_line.begin; i < p_line.end; i++) {
		FlexItem &it = items[i];
		// Stretch (auto cross size, no auto cross margins), else the item keeps its hypothetical cross size.
		const bool stretchable = it.align == POS_STRETCH && it.cross_auto && !has_auto_cross_margin(it);
		if (stretchable) {
			const float want = snap(clamp_cross(it, p_line.cross - cms(it) - cme(it)));
			if (Math::abs(want - it.cross) > 0.0001f || it.cross_forced < 0.0f) {
				it.cross = want;
				it.cross_forced = want;
			}
		}
		if (row && !has_auto_cross_margin(it) && it.align == POS_BASELINE) {
			const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_first, cross_rev);
			asc_first = any_first ? MAX(asc_first, b) : b;
			any_first = true;
		} else if (row && !has_auto_cross_margin(it) && it.align == POS_LAST_BASELINE) {
			const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_last, cross_rev);
			const float outer = outer_cross(it);
			asc_last = any_last ? MAX(asc_last, b) : b;
			desc_last = any_last ? MAX(desc_last, outer - b) : outer - b;
			any_last = true;
		}
	}
	for (int i = p_line.begin; i < p_line.end; i++) {
		FlexItem &it = items[i];
		float outer = outer_cross(it);
		const float free = p_line.cross - outer;
		if (has_auto_cross_margin(it)) {
			const int s0 = cross_start_side();
			const int s1 = cross_end_side();
			if (free > 0.0f) {
				const int count = (int)it.am[s0] + (int)it.am[s1];
				if (it.am[s0]) {
					it.m[s0] = snap(free / count);
				}
				if (it.am[s1]) {
					it.m[s1] = snap(free / count);
				}
			} else {
				if (it.am[s0]) {
					it.m[s0] = 0.0f;
				}
				if (it.am[s1]) {
					it.m[s1] = MAX(0.0f, p_line.cross - it.cross - it.m[s0]);
					if (free < 0.0f) {
						it.m[s1] = 0.0f; // Overflow past the end side.
					}
				}
			}
			it.cross_pos = p_line.cross_pos;
			continue;
		}
		float off = 0.0f;
		switch (it.align) {
			case POS_START:
			case POS_STRETCH:
				break;
			case POS_END:
				off = free;
				break;
			case POS_CENTER:
				off = free / 2.0f;
				break;
			case POS_BASELINE: {
				const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_first, cross_rev);
				off = asc_first - b;
				break;
			}
			case POS_LAST_BASELINE: {
				const float b = baseline_from_start(cms(it), cme(it), it.cross, it.off_last, cross_rev);
				off = p_line.cross - desc_last - b;
				(void)asc_last;
				break;
			}
		}
		it.cross_pos = p_line.cross_pos + snap(off);
		(void)outer;
	}
}

void FlexLayout::finish_items() {
	const Box &self = e.box(id);
	const Vector2 content_origin = self.border_rect.position + Vector2(self.border.left + self.padding.left, self.border.top + self.padding.top);
	for (FlexItem &it : items) {
		float fw, fh;
		if (row) {
			fw = it.target;
			fh = it.cross_forced;
		} else {
			fw = it.cross;
			fh = it.target;
		}
		if (fw != it.laid_w || fh != it.laid_h) {
			if (row && fw == it.laid_w && it.laid_h == -1.0f && fh >= 0.0f && e.retarget_item_height(it.id, fw, fh, cs.content_w, cs.content_h)) {
				// Measured at its width and an auto height, and nothing inside reads the height it is stretched to: only the box grows.
				it.laid_h = fh;
			} else {
				layout_item(it, fw, fh);
			}
		}
		const float om = outer_main(it, it.target);
		const float oc = outer_cross(it);
		const float pm = main_rev ? inner_main - it.main_pos - om : it.main_pos;
		const float pc = cross_rev ? inner_cross - it.cross_pos - oc : it.cross_pos;
		// Physical margin-box start plus the physical start margin gives the border box origin.
		const float mx = row ? pm : pc;
		const float my = row ? pc : pm;
		const Vector2 pos = content_origin + Vector2(mx + it.m[3], my + it.m[0]);
		place_box(e, it.id, pos);
		// The auto margins the flex layout resolved are the item's used margins (getComputedStyle reads them).
		Box &item_box = e.box(it.id);
		float *used_margin[4] = { &item_box.margin.top, &item_box.margin.right, &item_box.margin.bottom, &item_box.margin.left };
		for (int side = 0; side < 4; side++) {
			if (it.am[side]) {
				*used_margin[side] = it.m[side];
			}
		}
	}
}

void FlexLayout::set_baselines(const Vector2 &p_origin) {
	(void)p_origin;
	Box &self = e.box(id);
	self.first_baseline = NAN;
	self.last_baseline = NAN;
	if (items.is_empty()) {
		return;
	}
	auto item_baseline = [&](const FlexItem &p_it, bool p_last) {
		const Box &b = e.box(p_it.id);
		float v = p_last ? b.last_baseline : b.first_baseline;
		if (Math::is_nan(v)) {
			v = p_last ? b.first_baseline : b.last_baseline;
		}
		if (Math::is_nan(v)) {
			v = b.border_rect.position.y + b.border_rect.size.y; // Synthesised from the border box.
		}
		return v;
	};
	const FlexLine &first_line = lines[0];
	const FlexLine &last_line = lines[lines.size() - 1];
	if (row) {
		// First line: the items aligned by baseline, else the first item.
		int pick = first_line.begin;
		for (int i = first_line.begin; i < first_line.end; i++) {
			if (items[i].align == POS_BASELINE && !has_auto_cross_margin(items[i])) {
				pick = i;
				break;
			}
		}
		self.first_baseline = item_baseline(items[pick], false);
		pick = last_line.end - 1;
		for (int i = last_line.begin; i < last_line.end; i++) {
			if (items[i].align == POS_LAST_BASELINE && !has_auto_cross_margin(items[i])) {
				pick = i;
				break;
			}
		}
		self.last_baseline = item_baseline(items[pick], true);
	} else {
		self.first_baseline = item_baseline(items[first_line.begin], false);
		self.last_baseline = item_baseline(items[last_line.end - 1], true);
	}
}

// CSS Flexbox 4.1: the static position of an out-of-flow child is that of a sole flex item; the content box is the
// static position rectangle and justify-content / align-self place the child's box in it.
void FlexLayout::place_out_of_flow(const Vector2 &p_content_origin) {
	const float w = row ? inner_main : inner_cross;
	const float h = row ? inner_cross : inner_main;
	for (BoxId c : out_of_flow) {
		Box &b = e.box(c);
		const ComputedStyle &s = *b.style;
		const AlignValue &av = s.align_self.value == ALIGN_AUTO ? style.align_items : s.align_self;
		AxisPos mp = map_alignment(style.justify_content.value, main_ax);
		if (style.justify_content.value == ALIGN_SPACE_AROUND || style.justify_content.value == ALIGN_SPACE_EVENLY) {
			mp = POS_CENTER;
		}
		if (mp == POS_STRETCH || mp == POS_BASELINE || mp == POS_LAST_BASELINE) {
			mp = POS_START;
		}
		AxisPos cp = map_alignment(av.value, cross_ax);
		if (cp == POS_STRETCH || cp == POS_BASELINE || cp == POS_LAST_BASELINE) {
			cp = POS_START;
		}
		auto physical = [](AxisPos p_pos, bool p_reversed) {
			uint8_t a = p_pos == POS_CENTER ? 1 : (p_pos == POS_END ? 2 : 0);
			if (p_reversed && a != 1) {
				a = 2 - a;
			}
			return a;
		};
		const uint8_t main_phys = physical(mp, main_rev);
		const uint8_t cross_phys = physical(cp, cross_rev);
		b.has_static_area = true;
		b.rare_mut().static_area = Rect2(p_content_origin, Vector2(w, h));
		b.rare_mut().static_align_x = row ? main_phys : cross_phys;
		b.rare_mut().static_align_y = row ? cross_phys : main_phys;
		b.border_rect.position = p_content_origin;
	}
}

void FlexLayout::run(const AvailableSpace &p_space, float p_cb_w, float p_cb_h) {
	const ComputedStyle &s = style;
	row = s.flex_direction == FLEX_ROW || s.flex_direction == FLEX_ROW_REVERSE;
	wrap = s.flex_wrap != FLEX_NOWRAP;
	rtl = s.direction == DIRECTION_RTL;
	const bool reverse_dir = s.flex_direction == FLEX_ROW_REVERSE || s.flex_direction == FLEX_COLUMN_REVERSE;
	main_rev = row ? (reverse_dir != rtl) : reverse_dir;
	cross_rev = row ? (s.flex_wrap == FLEX_WRAP_REVERSE) : ((s.flex_wrap == FLEX_WRAP_REVERSE) != rtl);
	main_ax.horizontal = row;
	main_ax.reversed = main_rev;
	main_ax.rtl = rtl;
	cross_ax.horizontal = !row;
	cross_ax.reversed = cross_rev;
	cross_ax.rtl = rtl;

	cs = resolve_container_sizes(e, id, p_space, p_cb_w, p_cb_h, false);
	inner_main = row ? cs.content_w : cs.content_h;
	inner_cross = row ? cs.content_h : cs.content_w;
	gap_main = snap(resolve_px(row ? s.column_gap : s.row_gap, row ? cs.content_w : cs.content_h));
	gap_cross = snap(resolve_px(row ? s.row_gap : s.column_gap, row ? cs.content_h : cs.content_w));

	collect_items();

	for (FlexItem &it : items) {
		if (!row) {
			it.cross = column_cross_width(it);
		}
		compute_base_size(it);
		compute_min_auto(it);
		it.hyp = snap(clamp_main(it, it.base));
	}

	collect_lines();

	if (inner_main < 0.0f) {
		// Indefinite main size (a column container with auto height): the content decides, within min/max-height.
		float mx = 0.0f;
		for (const FlexLine &l : lines) {
			mx = MAX(mx, l.main_sum);
		}
		const float h = snap(e.clamp_height(id, mx + cs.pbv, p_cb_h));
		inner_main = h - cs.pbv;
	}

	for (FlexLine &l : lines) {
		resolve_flexible_lengths(l);
	}
	for (FlexItem &it : items) {
		measure_cross(it);
	}
	for (FlexLine &l : lines) {
		compute_line_cross(l);
	}
	align_lines();
	for (FlexLine &l : lines) {
		align_main(l);
		align_cross(l);
	}

	// Container's own size.
	Box &self = e.box(id);
	const float width = cs.width;
	float height = 0.0f;
	if (cs.height >= 0.0f) {
		height = cs.height;
	} else if (e.size_axes(id) & CONTAINER_AXIS_BLOCK) {
		height = snap(e.clamp_height(id, cs.pbv + e.contain_intrinsic(id, false), p_cb_h)); // Size containment: the content does not make the box taller, contain-intrinsic-size does.
	} else {
		height = snap((row ? inner_cross : inner_main) + cs.pbv);
		height = snap(container_auto_height(e, id, height, cs.pbv, p_cb_h)); // (calc-size() on a keyword)
	}
	finish_items();
	const Vector2 origin = self.border_rect.position;
	const Vector2 content_origin = origin + Vector2(self.border.left + self.padding.left, self.border.top + self.padding.top);
	place_out_of_flow(content_origin);
	set_baselines(origin);
	e.box(id).border_rect.size = Vector2(width, height);
}

} // namespace

void LayoutEngine::layout_flex_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	FlexLayout layout(*this, p_box);
	layout.run(p_space, p_cb_width, p_cb_height);
}

// Intrinsic widths of a flex container (CSS Flexbox 9.9, with Chrome's simplifications): a row container's max-content
// width is the sum of its items' max-content contributions, its min-content width the sum of their min-content
// contributions (the largest one when it wraps); a column container's is the largest contribution.
float LayoutEngine::flex_intrinsic_width(BoxId p_box, bool p_max) {
	using namespace FlexGrid;
	const ComputedStyle &s = *box(p_box).style;
	if (size_axes(p_box) & CONTAINER_AXIS_INLINE) {
		return snap(style_pb(s, true) + contain_intrinsic(p_box, true)); // Inline-size containment: no content size, contain-intrinsic-size instead.
	}
	const bool row = s.flex_direction == FLEX_ROW || s.flex_direction == FLEX_ROW_REVERSE;
	const bool wrap = s.flex_wrap != FLEX_NOWRAP;
	float total = 0.0f;
	float largest = 0.0f;
	int count = 0;
	for (BoxId c = box(p_box).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
		const ComputedStyle &cs = *box(c).style;
		if (cs.position == POSITION_ABSOLUTE || cs.position == POSITION_FIXED) {
			continue;
		}
		resolve_box_edges(c, 0.0f);
		float w = length_to_border_box(*this, c, cs.width, true, -1.0f, -1.0f);
		if (w < 0.0f) {
			w = p_max ? max_content_width(c) : min_content_width(c);
		}
		w = clamp_width(c, w, -1.0f);
		const float outer = w + resolve_px(cs.margin[1], -1.0f) + resolve_px(cs.margin[3], -1.0f);
		total += outer;
		largest = MAX(largest, outer);
		count++;
	}
	float content = 0.0f;
	if (row) {
		if (!p_max && wrap) {
			content = largest;
		} else {
			content = total + resolve_px(s.column_gap, -1.0f) * MAX(0.0f, (float)(count - 1));
		}
	} else {
		content = largest;
	}
	return snap(content + style_pb(s, true));
}

} // namespace HtmlUI
