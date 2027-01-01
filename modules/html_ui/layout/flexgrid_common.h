/**************************************************************************/
/*  flexgrid_common.h                                                     */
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

#pragma once

#include "layout_tree.h"

#include "core/math/math_funcs.h"

// Helpers shared by flex_layout.cpp and grid_layout.cpp (flexgrid work package). Everything here goes through the
// LayoutEngine's shared helpers; it never re-implements them.
//
// Assumptions about the shared helpers (flow package), which the stand-in in standin_flow.cpp follows:
// - layout_box(p_box, space, cb_w, cb_h) lays out the box with its border box top-left at its current
//   border_rect.position (descendants follow it), honours Box::forced_width/forced_height when >= 0, sets
//   border_rect.size and the baselines. Percentage heights of descendants resolve against the box's own definite height.
// - min_content_width()/max_content_width() return the border-box width of the box's content (ignoring its own
//   width/min-width/max-width), without margins. height_for_width() returns the border-box height of its content at that
//   border-box width (ignoring its own height/min-height/max-height).
// - clamp_width()/clamp_height() apply min-*/max-* (auto min is 0) to a border-box size and return a border-box size
//   that is never less than padding + border. A negative cb basis means indefinite.
// - content_to_border_width()/height() add padding + border to a content size.
// - resolve_box_edges() fills margin/border/padding of the box (auto margins resolve to 0).

namespace HtmlUI {
namespace FlexGrid {

// Chrome's LayoutUnit: 1/64 px.
inline float snap(float p_value) {
	return Math::round(p_value * 64.0f) / 64.0f;
}
// The same by truncation, which is what Blink does to a specified length (layout_internal.h's floor_lu()).
inline float snap_floor(float p_value) {
	return Math::floor(p_value * 64.0f) / 64.0f;
}

inline float pb_horizontal(const Box &p_box) {
	return p_box.padding.left + p_box.padding.right + p_box.border.left + p_box.border.right;
}
inline float pb_vertical(const Box &p_box) {
	return p_box.padding.top + p_box.padding.bottom + p_box.border.top + p_box.border.bottom;
}

// padding + border from the style alone, without writing the box (for intrinsic size queries before layout).
inline float style_pb(const ComputedStyle &p_style, bool p_horizontal) {
	const int a = p_horizontal ? 1 : 0;
	const int b = p_horizontal ? 3 : 2;
	return MAX(0.0f, p_style.padding[a].resolve(-1.0f)) + MAX(0.0f, p_style.padding[b].resolve(-1.0f)) + p_style.border_width[a] + p_style.border_width[b];
}

// A used margin/gap length against a basis; auto, normal and percentages of an indefinite basis are 0.
inline float resolve_px(const Length &p_length, float p_basis) {
	if (p_length.kind != Length::FIXED) {
		return 0.0f;
	}
	return p_length.resolve(p_basis);
}

// Resolves a width/height-like Length to a border-box size; -1 when it is auto/none or indefinite (a percentage of an
// unknown basis, or a keyword that has no meaning in that axis). p_avail is the space fit-content clamps to.
inline float length_to_border_box(LayoutEngine &e, BoxId p_box, const Length &p_length, bool p_horizontal, float p_basis, float p_avail = -1.0f) {
	const Box &b = e.box(p_box);
	switch (p_length.kind) {
		case Length::FIXED: {
			if (p_length.has_percent() && p_basis < 0.0f) {
				return -1.0f;
			}
			// A specified length becomes a LayoutUnit by truncation (777.7px is 777.6875), as block_layout.cpp does for a block's width.
			const float v = snap_floor(MAX(0.0f, p_length.resolve(p_basis)));
			if (b.style->box_sizing == BOX_SIZING_BORDER_BOX) {
				return MAX(v, p_horizontal ? pb_horizontal(b) : pb_vertical(b));
			}
			return p_horizontal ? e.content_to_border_width(p_box, v) : e.content_to_border_height(p_box, v);
		}
		case Length::MIN_CONTENT:
			return p_horizontal ? e.min_content_width(p_box) : -1.0f;
		case Length::MAX_CONTENT:
			return p_horizontal ? e.max_content_width(p_box) : -1.0f;
		case Length::FIT_CONTENT: {
			if (!p_horizontal) {
				return -1.0f;
			}
			const float mx = e.max_content_width(p_box);
			if (p_avail < 0.0f) {
				return mx;
			}
			return MIN(MAX(e.min_content_width(p_box), p_avail), mx);
		}
		default:
			return -1.0f;
	}
}

// An auto height the content gave (p_content_border: the border box height it makes): the box's own height when it has a calc-size() on a
// keyword, the sum over what the content gave, within min-height and max-height.
inline float container_auto_height(LayoutEngine &e, BoxId p_box, float p_content_border, float p_pbv, float p_cb_h) {
	const ComputedStyle &s = *e.box(p_box).style;
	if (s.height.kind == Length::FIXED || s.height.calc.is_null()) {
		return p_content_border;
	}
	return e.clamp_height(p_box, LayoutEngine::apply_calc_size(s.height, p_content_border, p_pbv, s.box_sizing == BOX_SIZING_BORDER_BOX, p_cb_h), p_cb_h, p_content_border);
}

// The preferred aspect ratio (width / height) of the box, 0 when it has none.
inline float effective_ratio(const Box &p_box) {
	const ComputedStyle &s = *p_box.style;
	if (s.aspect_ratio > 0.0f) {
		if (s.aspect_ratio_auto && p_box.type == BOX_REPLACED && p_box.intrinsic_ratio > 0.0f) {
			return p_box.intrinsic_ratio;
		}
		return s.aspect_ratio;
	}
	if (p_box.type == BOX_REPLACED && p_box.intrinsic_ratio > 0.0f) {
		return p_box.intrinsic_ratio;
	}
	return 0.0f;
}

// Border-box width from a border-box height (or the other way round) through the box's ratio, which applies to its
// box-sizing box (CSS Sizing 4 aspect-ratio).
inline float transfer_size(const Box &p_box, float p_ratio, float p_border_size, bool p_from_height) {
	const bool content = p_box.style->box_sizing == BOX_SIZING_CONTENT_BOX;
	const float pbh = pb_horizontal(p_box);
	const float pbv = pb_vertical(p_box);
	if (p_from_height) {
		const float h = content ? MAX(0.0f, p_border_size - pbv) : p_border_size;
		const float w = h * p_ratio;
		return content ? w + pbh : w;
	}
	const float w = content ? MAX(0.0f, p_border_size - pbh) : p_border_size;
	const float h = w / p_ratio;
	return content ? h + pbv : h;
}

// Lays out an item at a forced border-box size (-1 on an axis: let the item decide) and returns its border box.
inline void layout_forced(LayoutEngine &e, BoxId p_box, float p_w, float p_h, float p_cb_w, float p_cb_h) {
	Box &b = e.box(p_box);
	b.forced_width = p_w;
	b.forced_height = p_h;
	AvailableSpace space;
	space.width_kind = AvailableSpace::DEFINITE;
	space.width = p_w >= 0.0f ? p_w : MAX(0.0f, p_cb_w);
	space.height_kind = AvailableSpace::DEFINITE;
	space.height = p_h;
	e.layout_box(p_box, space, p_cb_w, p_cb_h);
	Box &after = e.box(p_box);
	after.forced_width = -1.0f;
	after.forced_height = -1.0f;
}

// Moves a laid-out box so its border box top-left sits at p_target.
inline void place_box(LayoutEngine &e, BoxId p_box, const Vector2 &p_target) {
	const Vector2 delta = p_target - e.box(p_box).border_rect.position;
	if (delta != Vector2()) {
		e.move_box(p_box, delta);
	}
}

// A flex or grid container's own border-box size before its content is laid out (CSS Sizing 3 + the formatting
// context's own rules); the height stays -1 (indefinite) when the content decides it.
struct ContainerSizes {
	float width = 0.0f; // border box
	float height = -1.0f; // border box; -1 = indefinite
	float content_w = 0.0f;
	float content_h = -1.0f;
	float pbh = 0.0f;
	float pbv = 0.0f;
	float cb_h = -1.0f; // the containing block's height the box's own percentage min-height and max-height resolve against (-1 = indefinite)
};

inline ContainerSizes resolve_container_sizes(LayoutEngine &e, BoxId p_box, const AvailableSpace &p_space, float p_cb_w, float p_cb_h, bool p_grid) {
	e.resolve_box_edges(p_box, p_cb_w);
	ContainerSizes r;
	r.cb_h = p_cb_h;
	{
		const Box &b = e.box(p_box);
		r.pbh = pb_horizontal(b);
		r.pbv = pb_vertical(b);
	}
	const ComputedStyle &s = *e.box(p_box).style;
	// A size imposed through the available space (positioned boxes with both insets) as well as one set on the box.
	const float forced_w = p_space.forced_width >= 0.0f ? p_space.forced_width : e.box(p_box).forced_width;
	const float forced_h = p_space.forced_height >= 0.0f ? p_space.forced_height : e.box(p_box).forced_height;
	float w = 0.0f;
	if (forced_w >= 0.0f) {
		w = forced_w;
	} else {
		const Box &b = e.box(p_box);
		const float margins = b.margin.left + b.margin.right;
		const float avail = p_space.width_kind == AvailableSpace::DEFINITE ? MAX(0.0f, p_space.width - margins) : -1.0f;
		w = length_to_border_box(e, p_box, s.width, true, p_cb_w, avail);
		if (w < 0.0f) {
			// The widths the box keeps (task 704): the parent that measured it has asked already, and one question gives both. A subgrid takes the
			// tracks of its parent, which the kept widths were not made with, and a box of another flow has its widths worked out in its own frame.
			const bool direct = e.get_tree().has_flows || (p_grid && (s.grid().grid_template_columns.subgrid || s.grid().grid_template_rows.subgrid));
			auto min_w = [&]() { return direct ? (p_grid ? e.grid_intrinsic_width(p_box, false) : e.flex_intrinsic_width(p_box, false)) : e.min_content_width(p_box); };
			auto max_w = [&]() { return direct ? (p_grid ? e.grid_intrinsic_width(p_box, true) : e.flex_intrinsic_width(p_box, true)) : e.max_content_width(p_box); };
			if (p_space.width_kind == AvailableSpace::MIN_CONTENT) {
				w = min_w();
			} else if (p_space.width_kind == AvailableSpace::MAX_CONTENT) {
				w = max_w();
			} else if (s.is_inline_level() || s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED || s.float_side != 0) {
				// Shrink-to-fit: min(max(min-content, available), max-content).
				const float mn = min_w();
				const float mx = max_w();
				w = MIN(MAX(mn, avail < 0.0f ? mx : avail), mx);
			} else {
				w = avail;
			}
		}
		if (s.width.kind != Length::FIXED && s.width.calc.is_valid()) {
			w = LayoutEngine::apply_calc_size(s.width, w, r.pbh, s.box_sizing == BOX_SIZING_BORDER_BOX, p_cb_w); // calc-size() on a keyword
		}
		w = e.clamp_width(p_box, w, p_cb_w);
	}
	r.width = snap(MAX(w, r.pbh));
	r.content_w = r.width - r.pbh;

	float h = -1.0f;
	if (forced_h >= 0.0f) {
		h = forced_h;
	} else {
		h = length_to_border_box(e, p_box, s.height, false, p_cb_h);
		if (h < 0.0f) {
			const float ratio = effective_ratio(e.box(p_box));
			if (ratio > 0.0f) {
				h = transfer_size(e.box(p_box), ratio, r.width, false);
			}
		}
		if (h < 0.0f && (e.size_axes(p_box) & CONTAINER_AXIS_BLOCK)) {
			h = r.pbv + e.contain_intrinsic(p_box, false); // size containment: the block size is the intrinsic one, and definite (the items stretch to it)
		}
		if (h >= 0.0f) {
			h = e.clamp_height(p_box, h, p_cb_h);
		}
	}
	if (h >= 0.0f) {
		r.height = snap(MAX(h, r.pbv));
		r.content_h = r.height - r.pbv;
	}
	return r;
}

// Resolves an Alignment (align-self style keyword) to a position along one axis in the axis's forward direction.
enum AxisPos : uint8_t {
	POS_START,
	POS_END,
	POS_CENTER,
	POS_STRETCH,
	POS_BASELINE,
	POS_LAST_BASELINE,
};

struct AxisInfo {
	bool horizontal = true;
	bool reversed = false; // forward direction runs from the high side (right/bottom) to the low side
	bool rtl = false; // writing mode start side is the high side (horizontal axes only)
};

inline AxisPos map_alignment(Alignment p_align, const AxisInfo &p_axis) {
	const bool fwd_start_low = !p_axis.reversed;
	const bool writing_start_low = !(p_axis.horizontal && p_axis.rtl);
	switch (p_align) {
		case ALIGN_FLEX_START:
			return POS_START;
		case ALIGN_FLEX_END:
			return POS_END;
		case ALIGN_START:
		case ALIGN_SELF_START:
			return writing_start_low == fwd_start_low ? POS_START : POS_END;
		case ALIGN_END:
		case ALIGN_SELF_END:
			return writing_start_low == fwd_start_low ? POS_END : POS_START;
		case ALIGN_LEFT:
			return p_axis.horizontal ? (fwd_start_low ? POS_START : POS_END) : (writing_start_low == fwd_start_low ? POS_START : POS_END);
		case ALIGN_RIGHT:
			return p_axis.horizontal ? (fwd_start_low ? POS_END : POS_START) : (writing_start_low == fwd_start_low ? POS_START : POS_END);
		case ALIGN_CENTER:
			return POS_CENTER;
		case ALIGN_STRETCH:
		case ALIGN_NORMAL:
		case ALIGN_AUTO:
			return POS_STRETCH;
		case ALIGN_BASELINE:
			return POS_BASELINE;
		case ALIGN_LAST_BASELINE:
			return POS_LAST_BASELINE;
		default:
			return POS_START;
	}
}

} // namespace FlexGrid
} // namespace HtmlUI
