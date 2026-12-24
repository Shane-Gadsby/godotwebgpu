/**************************************************************************/
/*  designer_geometry.cpp                                                 */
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

#include "designer_geometry.h"

#include "designer_patch.h"

#include "core/templates/hash_map.h"
#include "core/templates/sort_array.h"

namespace HtmlUI {

namespace {

constexpr float LINE_EPS = 0.51f;

bool on_line(float p_a, float p_b) {
	return Math::abs(p_a - p_b) <= LINE_EPS;
}

VisualEditResult fail(const String &p_error) {
	VisualEditResult r;
	r.error = p_error;
	return r;
}

bool is_positioned(const VisualTarget &p_target) {
	return p_target.position == "absolute" || p_target.position == "fixed" || p_target.position == "relative";
}

} // namespace

// ---- Snapping ----

VisualSnap DesignerGeometry::snap_lines(const Vector<Rect2> &p_boxes) {
	return VisualEdit::snap_lines(p_boxes, Rect2());
}

Vector<SnapGuide> DesignerGeometry::guides_for(const Rect2 &p_moved, const Vector<float> &p_hit_x, const Vector<float> &p_hit_y, const Vector<Rect2> &p_targets) {
	Vector<SnapGuide> out;
	for (float x : p_hit_x) {
		SnapGuide g;
		g.vertical = true;
		g.position = x;
		g.from = p_moved.position.y;
		g.to = p_moved.get_end().y;
		for (const Rect2 &t : p_targets) {
			if (on_line(t.position.x, x) || on_line(t.position.x + t.size.x / 2.0f, x) || on_line(t.get_end().x, x)) {
				g.from = MIN(g.from, t.position.y);
				g.to = MAX(g.to, t.get_end().y);
			}
		}
		out.push_back(g);
	}
	for (float y : p_hit_y) {
		SnapGuide g;
		g.vertical = false;
		g.position = y;
		g.from = p_moved.position.x;
		g.to = p_moved.get_end().x;
		for (const Rect2 &t : p_targets) {
			if (on_line(t.position.y, y) || on_line(t.position.y + t.size.y / 2.0f, y) || on_line(t.get_end().y, y)) {
				g.from = MIN(g.from, t.position.x);
				g.to = MAX(g.to, t.get_end().x);
			}
		}
		out.push_back(g);
	}
	return out;
}

namespace {

bool nearest_shift(const Vector<float> &p_lines, const Vector<float> &p_values, float p_threshold, float &r_shift, float &r_line) {
	bool found = false;
	float best = p_threshold + 1.0f;
	for (float v : p_values) {
		for (float line : p_lines) {
			const float d = line - v;
			if (Math::abs(d) <= p_threshold && Math::abs(d) < best) {
				best = Math::abs(d);
				r_shift = d;
				r_line = line;
				found = true;
			}
		}
	}
	return found;
}

} // namespace

DesignerSnapResult DesignerGeometry::snap_move(const Rect2 &p_rect, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold) {
	DesignerSnapResult out;
	out.delta = p_delta;
	if (p_snap && p_threshold > 0) {
		const Rect2 r(p_rect.position + p_delta, p_rect.size);
		Vector<float> xs, ys;
		xs.push_back(r.position.x);
		xs.push_back(r.position.x + r.size.x / 2.0f);
		xs.push_back(r.get_end().x);
		ys.push_back(r.position.y);
		ys.push_back(r.position.y + r.size.y / 2.0f);
		ys.push_back(r.get_end().y);
		float shift = 0, line = 0;
		if (nearest_shift(p_snap->x, xs, p_threshold, shift, line)) {
			out.delta.x += shift;
			out.hit_x.push_back(line);
		}
		if (nearest_shift(p_snap->y, ys, p_threshold, shift, line)) {
			out.delta.y += shift;
			out.hit_y.push_back(line);
		}
	}
	if (out.hit_x.is_empty()) {
		out.delta.x = Math::round(out.delta.x);
	}
	if (out.hit_y.is_empty()) {
		out.delta.y = Math::round(out.delta.y);
	}
	return out;
}

// ---- Size and position handles ----

Vector2 DesignerGeometry::constrain_axis(const Vector2 &p_delta) {
	return Math::abs(p_delta.x) >= Math::abs(p_delta.y) ? Vector2(p_delta.x, 0) : Vector2(0, p_delta.y);
}

namespace {

// The target as it stands after a move wrote these properties.
void apply_to_target(VisualTarget &r_target, const Vector<StyleProperty> &p_properties) {
	for (const StyleProperty &p : p_properties) {
		if (p.name == "left") {
			r_target.left = p.value;
		} else if (p.name == "top") {
			r_target.top = p.value;
		} else if (p.name == "right") {
			r_target.right = p.value;
		} else if (p.name == "bottom") {
			r_target.bottom = p.value;
		} else if (p.name == "transform") {
			r_target.transform = p.value;
		}
	}
}

} // namespace

VisualEditResult DesignerGeometry::drag(const VisualTarget &p_target, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold, bool p_keep_ratio, bool p_from_centre) {
	const bool west = p_handle == VH_W || p_handle == VH_NW || p_handle == VH_SW;
	const bool east = p_handle == VH_E || p_handle == VH_NE || p_handle == VH_SE;
	const bool north = p_handle == VH_N || p_handle == VH_NE || p_handle == VH_NW;
	const bool south = p_handle == VH_S || p_handle == VH_SE || p_handle == VH_SW;
	Vector2 d = p_delta;
	if (p_handle == VH_NONE || p_handle == VH_MOVE) {
		return VisualEdit::drag(p_target, p_handle, d, p_snap, p_threshold);
	}
	const float sx = east ? 1.0f : (west ? -1.0f : 0.0f);
	const float sy = south ? 1.0f : (north ? -1.0f : 0.0f);
	const Rect2 old_rect = p_target.border_rect;
	if (p_keep_ratio && sx != 0 && sy != 0 && old_rect.size.x > 0 && old_rect.size.y > 0) {
		// The corner keeps the box's shape: both sides grow by the larger of the two proportions.
		const float scale_x = (old_rect.size.x + sx * d.x) / old_rect.size.x;
		const float scale_y = (old_rect.size.y + sy * d.y) / old_rect.size.y;
		const float scale = MAX(MAX(scale_x, scale_y), 0.01f);
		d = Vector2(sx * old_rect.size.x * (scale - 1.0f), sy * old_rect.size.y * (scale - 1.0f));
		return VisualEdit::drag(p_target, p_handle, d, nullptr, 0);
	}
	if (!p_from_centre) {
		return VisualEdit::drag(p_target, p_handle, d, p_snap, p_threshold);
	}
	if (!is_positioned(p_target)) {
		return fail("An element in the flow cannot grow from its centre: it is placed by the flow. Use an offset position first.");
	}
	// Each side moves out by the same amount: the box is moved by minus that, then made bigger by twice it.
	const float gx = Math::round(sx * d.x);
	const float gy = Math::round(sy * d.y);
	VisualEditResult moved = VisualEdit::drag(p_target, VH_MOVE, Vector2(-gx, -gy), nullptr, 0);
	if (!moved.ok) {
		return moved;
	}
	VisualTarget t2 = p_target;
	t2.border_rect.position += Vector2(-gx, -gy);
	apply_to_target(t2, moved.properties);
	VisualEditResult size = VisualEdit::drag(t2, VH_SE, Vector2(2.0f * gx, 2.0f * gy), nullptr, 0);
	if (!size.ok) {
		return size;
	}
	VisualEditResult out = moved;
	for (const StyleProperty &p : size.properties) {
		bool replaced = false;
		for (StyleProperty &q : out.properties) {
			if (q.name == p.name) {
				q.value = p.value;
				replaced = true;
			}
		}
		if (!replaced) {
			out.properties.push_back(p);
		}
	}
	out.rect = size.rect;
	return out;
}

// ---- Group resize ----

Rect2 DesignerGeometry::group_bounds(const Vector<DesignerAlignItem> &p_items) {
	Rect2 out;
	bool first = true;
	for (const DesignerAlignItem &it : p_items) {
		out = first ? it.target.border_rect : out.merge(it.target.border_rect);
		first = false;
	}
	return out;
}

VisualTarget DesignerGeometry::group_target(const Vector<DesignerAlignItem> &p_items) {
	VisualTarget t;
	t.border_rect = group_bounds(p_items);
	t.border_box_sizing = true;
	t.position = "static";
	for (const DesignerAlignItem &it : p_items) {
		if (is_positioned(it.target)) {
			t.position = "absolute";
		}
	}
	t.containing_box = Rect2(Point2(-1e6f, -1e6f), Size2(2e6f, 2e6f));
	return t;
}

DesignerGroupResult DesignerGeometry::group_resize(const Vector<DesignerAlignItem> &p_items, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold, bool p_keep_ratio, bool p_from_centre) {
	DesignerGroupResult out;
	if (p_items.is_empty() || p_handle == VH_NONE || p_handle == VH_MOVE) {
		out.error = "Nothing to resize.";
		return out;
	}
	const VisualTarget group = group_target(p_items);
	const VisualEditResult g = drag(group, p_handle, p_delta, p_snap, p_threshold, p_keep_ratio, p_from_centre);
	if (!g.ok) {
		out.error = g.error;
		return out;
	}
	const Rect2 old_bounds = group.border_rect;
	const Rect2 new_bounds = g.rect;
	const float sx = old_bounds.size.x > 0 ? new_bounds.size.x / old_bounds.size.x : 1.0f;
	const float sy = old_bounds.size.y > 0 ? new_bounds.size.y / old_bounds.size.y : 1.0f;
	out.rect = new_bounds;
	out.guides_x = g.guides_x;
	out.guides_y = g.guides_y;
	for (const DesignerAlignItem &it : p_items) {
		const Rect2 old = it.target.border_rect;
		const Point2 pos(Math::round(new_bounds.position.x + (old.position.x - old_bounds.position.x) * sx), Math::round(new_bounds.position.y + (old.position.y - old_bounds.position.y) * sy));
		const Size2 size(MAX(1.0f, Math::round(old.size.x * sx)), MAX(1.0f, Math::round(old.size.y * sy)));
		DesignerGroupResult::PerItem per;
		per.node = it.node;
		per.rect = Rect2(pos, size);
		VisualTarget t = it.target;
		const Vector2 shift = is_positioned(t) ? pos - old.position : Vector2();
		if (Math::abs(shift.x) > 0.01f || Math::abs(shift.y) > 0.01f) {
			const VisualEditResult moved = VisualEdit::drag(t, VH_MOVE, shift, nullptr, 0);
			if (!moved.ok) {
				out.ok = false;
				out.error = moved.error;
				out.items.clear();
				return out;
			}
			per.properties = moved.properties;
			t.border_rect.position += shift;
			apply_to_target(t, moved.properties);
		}
		const Vector2 grow = size - old.size;
		if (Math::abs(grow.x) > 0.01f || Math::abs(grow.y) > 0.01f) {
			const VisualEditResult sized = VisualEdit::drag(t, VH_SE, grow, nullptr, 0);
			if (!sized.ok) {
				out.ok = false;
				out.error = sized.error;
				out.items.clear();
				return out;
			}
			for (const StyleProperty &p : sized.properties) {
				bool replaced = false;
				for (StyleProperty &q : per.properties) {
					if (q.name == p.name) {
						q.value = p.value;
						replaced = true;
					}
				}
				if (!replaced) {
					per.properties.push_back(p);
				}
			}
		}
		if (!per.properties.is_empty()) {
			out.items.push_back(per);
		}
	}
	out.ok = true;
	return out;
}

// ---- Padding and margin bands ----

DesignerBandResult DesignerGeometry::band_drag(const String &p_kind, DesignerSide p_side, const float p_start[4], const Vector2 &p_delta, bool p_mirror, bool p_all, bool p_snap) {
	DesignerBandResult out;
	if (p_kind != "padding" && p_kind != "margin") {
		out.error = "Not a band.";
		return out;
	}
	static const char *const NAMES[4] = { "top", "right", "bottom", "left" };
	const bool padding = p_kind == "padding";
	// Toward the inside grows a padding, toward the outside a margin.
	float along = 0;
	switch (p_side) {
		case BAND_TOP:
			along = p_delta.y;
			break;
		case BAND_BOTTOM:
			along = -p_delta.y;
			break;
		case BAND_LEFT:
			along = p_delta.x;
			break;
		case BAND_RIGHT:
			along = -p_delta.x;
			break;
	}
	if (!padding) {
		along = -along;
	}
	float value = Math::round(p_start[p_side] + along);
	value = MAX(0.0f, value);
	if (p_snap) {
		const float opposite = p_start[(p_side + 2) % 4];
		if (Math::abs(value - opposite) <= 3.0f) {
			value = opposite;
		} else if (value <= 2.0f) {
			value = 0;
		}
	}
	out.value = value;
	const String text = VisualEdit::format_px(value);
	if (p_all) {
		out.properties.push_back({ p_kind, text });
		for (int i = 0; i < 4; i++) {
			out.properties.push_back({ p_kind + "-" + NAMES[i], String() }); // The longhands would override the shorthand.
			out.sides.push_back(DesignerSide(i));
		}
	} else {
		out.properties.push_back({ p_kind + "-" + NAMES[p_side], text });
		out.sides.push_back(p_side);
		if (p_mirror) {
			const int other = (p_side + 2) % 4;
			out.properties.push_back({ p_kind + "-" + NAMES[other], text });
			out.sides.push_back(DesignerSide(other));
		}
	}
	out.ok = true;
	return out;
}

// ---- Gaps ----

Vector<StyleProperty> DesignerGeometry::gap_drag(bool p_column, float p_start, float p_delta, bool p_both, float *r_value) {
	const float value = MAX(0.0f, Math::round(p_start + p_delta));
	if (r_value) {
		*r_value = value;
	}
	Vector<StyleProperty> out;
	if (p_both) {
		out.push_back({ "gap", VisualEdit::format_px(value) });
		out.push_back({ "row-gap", String() });
		out.push_back({ "column-gap", String() });
	} else {
		out.push_back({ p_column ? "column-gap" : "row-gap", VisualEdit::format_px(value) });
	}
	return out;
}

// ---- Gaps ----

Vector<DesignerGapBar> DesignerGeometry::gap_bars(const Vector<Rect2> &p_children, float p_column_gap, float p_row_gap, float p_grab) {
	Vector<DesignerGapBar> out;
	// Rows: the boxes that overlap in y, top to bottom.
	Vector<int> order;
	for (int i = 0; i < p_children.size(); i++) {
		if (p_children[i].size.x >= 0 && p_children[i].size.y >= 0) {
			order.push_back(i);
		}
	}
	struct ByTop {
		const Vector<Rect2> *boxes;
		bool operator()(int p_a, int p_b) const {
			const Rect2 &a = (*boxes)[p_a];
			const Rect2 &b = (*boxes)[p_b];
			return a.position.y == b.position.y ? a.position.x < b.position.x : a.position.y < b.position.y;
		}
	};
	SortArray<int, ByTop> sorter;
	sorter.compare.boxes = &p_children;
	sorter.sort(order.ptrw(), order.size());
	Vector<Vector<int>> rows;
	Vector<Rect2> row_box;
	for (int i : order) {
		const Rect2 &c = p_children[i];
		if (!rows.is_empty() && c.position.y < row_box[row_box.size() - 1].get_end().y - 0.5f) {
			rows.write[rows.size() - 1].push_back(i);
			row_box.write[row_box.size() - 1] = row_box[row_box.size() - 1].merge(c);
		} else {
			Vector<int> row;
			row.push_back(i);
			rows.push_back(row);
			row_box.push_back(c);
		}
	}
	for (int r = 0; r < rows.size(); r++) {
		Vector<int> row = rows[r];
		struct ByLeft {
			const Vector<Rect2> *boxes;
			bool operator()(int p_a, int p_b) const {
				return (*boxes)[p_a].position.x < (*boxes)[p_b].position.x;
			}
		};
		SortArray<int, ByLeft> left_sorter;
		left_sorter.compare.boxes = &p_children;
		left_sorter.sort(row.ptrw(), row.size());
		for (int k = 1; k < row.size(); k++) {
			const Rect2 &a = p_children[row[k - 1]];
			const Rect2 &b = p_children[row[k]];
			const float space = b.position.x - a.get_end().x;
			if (space < -0.5f || Math::abs(space - p_column_gap) > 1.0f) {
				continue;
			}
			const float top = MIN(a.position.y, b.position.y), bottom = MAX(a.get_end().y, b.get_end().y);
			const float w = MAX(space, p_grab);
			DesignerGapBar bar;
			bar.rect = Rect2(a.get_end().x - (w - space) / 2.0f, top, w, bottom - top);
			bar.column = true;
			bar.gap = space;
			out.push_back(bar);
		}
		if (r + 1 < rows.size()) {
			const float space = row_box[r + 1].position.y - row_box[r].get_end().y;
			if (space < -0.5f || Math::abs(space - p_row_gap) > 1.0f) {
				continue;
			}
			const float left = MIN(row_box[r].position.x, row_box[r + 1].position.x), right = MAX(row_box[r].get_end().x, row_box[r + 1].get_end().x);
			const float h = MAX(space, p_grab);
			DesignerGapBar bar;
			bar.rect = Rect2(left, row_box[r].get_end().y - (h - space) / 2.0f, right - left, h);
			bar.column = false;
			bar.gap = space;
			out.push_back(bar);
		}
	}
	return out;
}

// ---- Marquee ----

Vector<int> DesignerGeometry::marquee(const Vector<DesignerItem> &p_items, const Rect2 &p_rect) {
	HashMap<int, int> parent_of;
	for (const DesignerItem &it : p_items) {
		parent_of[it.node] = it.parent;
	}
	Vector<int> inside;
	for (const DesignerItem &it : p_items) {
		if (!it.visible || it.tag == "html" || it.tag == "body" || it.rect.size.x <= 0 || it.rect.size.y <= 0) {
			continue;
		}
		if (p_rect.encloses(it.rect)) {
			inside.push_back(it.node);
		}
	}
	Vector<int> out;
	for (int n : inside) {
		bool covered = false;
		for (int a = parent_of.has(n) ? parent_of[n] : -1; a >= 0 && !covered; a = parent_of.has(a) ? parent_of[a] : -1) {
			covered = inside.has(a);
		}
		if (!covered) {
			out.push_back(n);
		}
	}
	return out;
}

// ---- Dropping ----

DesignerDrop DesignerGeometry::drop_target(const Vector<DesignerItem> &p_items, const Vector<int> &p_dragged, const Point2 &p_point) {
	DesignerDrop out;
	HashMap<int, int> index;
	for (int i = 0; i < p_items.size(); i++) {
		index[p_items[i].node] = i;
	}
	auto depth_of = [&](int p_i) {
		int depth = 0;
		for (int a = p_items[p_i].parent; a >= 0 && depth < 512; a = index.has(a) ? p_items[index[a]].parent : -1) {
			depth++;
		}
		return depth;
	};
	// Whatever is inside a dragged element cannot take it.
	Vector<bool> excluded;
	excluded.resize(p_items.size());
	for (int i = 0; i < p_items.size(); i++) {
		bool ex = false;
		for (int a = p_items[i].node; a >= 0 && !ex; a = index.has(a) ? p_items[index[a]].parent : -1) {
			ex = p_dragged.has(a);
		}
		excluded.write[i] = ex;
	}
	int best = -1, best_depth = -1;
	for (int i = 0; i < p_items.size(); i++) {
		const DesignerItem &it = p_items[i];
		if (excluded[i] || !it.visible || !it.can_contain || !it.rect.has_point(p_point)) {
			continue;
		}
		const int depth = depth_of(i);
		if (depth >= best_depth) {
			best = i;
			best_depth = depth;
		}
	}
	if (best < 0) {
		for (int i = 0; i < p_items.size(); i++) {
			if (p_items[i].tag == "body" && !excluded[i]) {
				best = i;
			}
		}
	}
	if (best < 0) {
		out.error = "There is nothing here to drop into.";
		return out;
	}
	const DesignerItem &container = p_items[best];
	out.parent = container.node;
	out.container = container.rect;
	Vector<int> kids; // Indices of the in-flow children that stay.
	for (int i = 0; i < p_items.size(); i++) {
		if (p_items[i].parent == container.node && !excluded[i] && p_items[i].visible && !p_items[i].out_of_flow()) {
			kids.push_back(i);
		}
	}
	if (kids.is_empty()) {
		out.valid = true;
		out.line = false;
		out.indicator = container.rect;
		return out;
	}
	const bool reverse = container.is_reverse();
	enum Flow {
		FLOW_VERTICAL,
		FLOW_HORIZONTAL,
		FLOW_READING,
	};
	Flow flow = FLOW_VERTICAL;
	if (container.is_flex()) {
		flow = container.is_column_flow() ? FLOW_VERTICAL : (container.wrap ? FLOW_READING : FLOW_HORIZONTAL);
	} else if (container.is_grid()) {
		flow = FLOW_READING;
	} else {
		for (int k : kids) {
			if (p_items[k].display.begins_with("inline")) {
				flow = FLOW_READING;
			}
		}
	}
	auto before = [&](const Rect2 &c) {
		const Point2 centre = c.get_center();
		switch (flow) {
			case FLOW_VERTICAL:
				return reverse ? p_point.y > centre.y : p_point.y < centre.y;
			case FLOW_HORIZONTAL:
				return reverse ? p_point.x > centre.x : p_point.x < centre.x;
			case FLOW_READING:
				break;
		}
		if (c.get_end().y <= p_point.y) {
			return false;
		}
		if (p_point.y < c.position.y) {
			return true;
		}
		return p_point.x < centre.x;
	};
	int at = -1;
	for (int k : kids) {
		if (before(p_items[k].rect)) {
			at = k;
			break;
		}
	}
	out.valid = true;
	out.line = true;
	const float thick = 3.0f;
	if (at >= 0) {
		const Rect2 &c = p_items[at].rect;
		out.before = p_items[at].node;
		if (flow == FLOW_VERTICAL) {
			const float y = reverse ? c.get_end().y : c.position.y;
			out.indicator = Rect2(c.position.x, y - thick / 2.0f, c.size.x, thick);
		} else {
			const float x = reverse ? c.get_end().x : c.position.x;
			out.indicator = Rect2(x - thick / 2.0f, c.position.y, thick, c.size.y);
		}
	} else {
		const Rect2 &c = p_items[kids[kids.size() - 1]].rect;
		out.before = -1;
		if (flow == FLOW_VERTICAL) {
			const float y = reverse ? c.position.y : c.get_end().y;
			out.indicator = Rect2(c.position.x, y - thick / 2.0f, c.size.x, thick);
		} else {
			const float x = reverse ? c.position.x : c.get_end().x;
			out.indicator = Rect2(x - thick / 2.0f, c.position.y, thick, c.size.y);
		}
	}
	return out;
}

// ---- Align and distribute ----

namespace {

bool horizontal_mode(DesignerAlign p_mode) {
	return p_mode == DESIGN_ALIGN_LEFT || p_mode == DESIGN_ALIGN_HCENTER || p_mode == DESIGN_ALIGN_RIGHT;
}

const char *self_value(DesignerAlign p_mode, bool p_flex) {
	switch (p_mode) {
		case DESIGN_ALIGN_LEFT:
		case DESIGN_ALIGN_TOP:
			return p_flex ? "flex-start" : "start";
		case DESIGN_ALIGN_HCENTER:
		case DESIGN_ALIGN_VMIDDLE:
			return "center";
		default:
			return p_flex ? "flex-end" : "end";
	}
}

} // namespace

DesignerAlignResult DesignerGeometry::align(const Vector<DesignerAlignItem> &p_items, DesignerAlign p_mode) {
	DesignerAlignResult out;
	if (p_items.is_empty()) {
		out.error = "Select an element to align.";
		return out;
	}
	Rect2 bounds = p_items[0].target.border_rect;
	for (const DesignerAlignItem &it : p_items) {
		bounds = bounds.merge(it.target.border_rect);
	}
	for (const DesignerAlignItem &it : p_items) {
		DesignerAlignResult::PerItem per;
		per.node = it.node;
		const Rect2 r = it.target.border_rect;
		if (is_positioned(it.target)) {
			// Against the others, or against the block that holds it when it is alone.
			Rect2 ref = bounds;
			if (p_items.size() == 1) {
				ref = it.target.position == "relative" ? it.parent_rect : it.target.containing_box;
			}
			float shift = 0;
			switch (p_mode) {
				case DESIGN_ALIGN_LEFT:
					shift = ref.position.x - r.position.x;
					break;
				case DESIGN_ALIGN_HCENTER:
					shift = ref.get_center().x - r.get_center().x;
					break;
				case DESIGN_ALIGN_RIGHT:
					shift = ref.get_end().x - r.get_end().x;
					break;
				case DESIGN_ALIGN_TOP:
					shift = ref.position.y - r.position.y;
					break;
				case DESIGN_ALIGN_VMIDDLE:
					shift = ref.get_center().y - r.get_center().y;
					break;
				case DESIGN_ALIGN_BOTTOM:
					shift = ref.get_end().y - r.get_end().y;
					break;
			}
			if (Math::abs(shift) < 0.5f) {
				continue;
			}
			const Vector2 delta = horizontal_mode(p_mode) ? Vector2(shift, 0) : Vector2(0, shift);
			const VisualEditResult moved = VisualEdit::drag(it.target, VH_MOVE, delta, nullptr, 0);
			if (!moved.ok) {
				out.error = moved.error;
				return out;
			}
			per.properties = moved.properties;
		} else if (it.parent_display == "flex" || it.parent_display == "inline-flex") {
			const bool column = it.parent_direction.begins_with("column");
			if (horizontal_mode(p_mode) != column) {
				out.error = "The items of a flex container are placed along its main axis by the container: use its alignment buttons (justify-content), or give the item an auto margin.";
				return out;
			}
			per.properties.push_back({ "align-self", self_value(p_mode, true) });
		} else if (it.parent_display == "grid" || it.parent_display == "inline-grid") {
			per.properties.push_back({ horizontal_mode(p_mode) ? "justify-self" : "align-self", self_value(p_mode, false) });
		} else {
			if (!horizontal_mode(p_mode)) {
				out.error = "An element in the flow is placed vertically by the flow: put it in a flex container or a grid, or position it, to align it vertically.";
				return out;
			}
			if (p_mode == DESIGN_ALIGN_LEFT) {
				per.properties.push_back({ "margin-left", "0" });
				per.properties.push_back({ "margin-right", "auto" });
			} else if (p_mode == DESIGN_ALIGN_HCENTER) {
				per.properties.push_back({ "margin-left", "auto" });
				per.properties.push_back({ "margin-right", "auto" });
			} else {
				per.properties.push_back({ "margin-left", "auto" });
				per.properties.push_back({ "margin-right", "0" });
			}
		}
		out.items.push_back(per);
	}
	out.ok = true;
	return out;
}

DesignerAlignResult DesignerGeometry::distribute(const Vector<DesignerAlignItem> &p_items, DesignerDistribute p_mode) {
	DesignerAlignResult out;
	if (p_items.size() < 3) {
		out.error = "Select three or more elements to distribute.";
		return out;
	}
	const bool horizontal = p_mode == DESIGN_DISTRIBUTE_HORIZONTAL;
	// In the order they sit along the axis.
	Vector<int> order;
	for (int i = 0; i < p_items.size(); i++) {
		order.push_back(i);
	}
	struct ByPosition {
		const Vector<DesignerAlignItem> *items;
		bool horizontal = false;
		bool operator()(int p_a, int p_b) const {
			const Rect2 &a = (*items)[p_a].target.border_rect;
			const Rect2 &b = (*items)[p_b].target.border_rect;
			return horizontal ? a.position.x < b.position.x : a.position.y < b.position.y;
		}
	};
	SortArray<int, ByPosition> sorter;
	sorter.compare.items = &p_items;
	sorter.compare.horizontal = horizontal;
	sorter.sort(order.ptrw(), order.size());

	bool all_positioned = true;
	bool same_parent = true;
	for (const DesignerAlignItem &it : p_items) {
		all_positioned = all_positioned && is_positioned(it.target);
		same_parent = same_parent && it.parent_node == p_items[0].parent_node && it.parent_display == p_items[0].parent_display;
	}
	if (all_positioned) {
		const Rect2 first = p_items[order[0]].target.border_rect;
		const Rect2 last = p_items[order[order.size() - 1]].target.border_rect;
		float total = 0;
		for (const DesignerAlignItem &it : p_items) {
			total += horizontal ? it.target.border_rect.size.x : it.target.border_rect.size.y;
		}
		const float span = horizontal ? last.get_end().x - first.position.x : last.get_end().y - first.position.y;
		const float gap = (span - total) / (p_items.size() - 1);
		float cursor = horizontal ? first.position.x : first.position.y;
		for (int k : order) {
			const DesignerAlignItem &it = p_items[k];
			const float at = horizontal ? it.target.border_rect.position.x : it.target.border_rect.position.y;
			const float shift = cursor - at;
			cursor += (horizontal ? it.target.border_rect.size.x : it.target.border_rect.size.y) + gap;
			if (Math::abs(shift) < 0.5f) {
				continue;
			}
			const VisualEditResult moved = VisualEdit::drag(it.target, VH_MOVE, horizontal ? Vector2(shift, 0) : Vector2(0, shift), nullptr, 0);
			if (!moved.ok) {
				out.error = moved.error;
				return out;
			}
			DesignerAlignResult::PerItem per;
			per.node = it.node;
			per.properties = moved.properties;
			out.items.push_back(per);
		}
		out.ok = true;
		return out;
	}
	const String display = p_items[0].parent_display;
	const bool flex = display == "flex" || display == "inline-flex";
	const bool grid = display == "grid" || display == "inline-grid";
	if (same_parent && (flex || grid)) {
		const bool column_flow = flex && p_items[0].parent_direction.begins_with("column");
		if (flex && horizontal == column_flow) {
			out.error = "The items of this flex container are spread along the other direction: use its gap there.";
			return out;
		}
		// The gap the container would need to put them as far apart as they are on average.
		float sum = 0;
		for (int k = 1; k < order.size(); k++) {
			const Rect2 &a = p_items[order[k - 1]].target.border_rect;
			const Rect2 &b = p_items[order[k]].target.border_rect;
			sum += horizontal ? b.position.x - a.get_end().x : b.position.y - a.get_end().y;
		}
		const float gap = MAX(0.0f, Math::round(sum / (order.size() - 1)));
		out.container_node = p_items[0].parent_node;
		out.container_properties.push_back({ horizontal ? "column-gap" : "row-gap", VisualEdit::format_px(gap) });
		out.ok = true;
		return out;
	}
	out.error = "Only positioned elements, or the items of one flex or grid container, can be spread evenly.";
	return out;
}

Vector<StyleProperty> DesignerGeometry::container_alignment(bool p_grid, bool p_column_flow, int p_cell_x, int p_cell_y) {
	static const char *const FLEX[3] = { "flex-start", "center", "flex-end" };
	static const char *const GRID[3] = { "start", "center", "end" };
	const char *const *v = p_grid ? GRID : FLEX;
	const int x = CLAMP(p_cell_x, 0, 2), y = CLAMP(p_cell_y, 0, 2);
	Vector<StyleProperty> out;
	if (p_grid) {
		out.push_back({ "justify-items", v[x] });
		out.push_back({ "align-items", v[y] });
	} else if (p_column_flow) {
		out.push_back({ "justify-content", v[y] });
		out.push_back({ "align-items", v[x] });
	} else {
		out.push_back({ "justify-content", v[x] });
		out.push_back({ "align-items", v[y] });
	}
	return out;
}

namespace {

int place_of(const String &p_value, bool p_normal_is_start) {
	if (p_value == "flex-start" || p_value == "start" || p_value == "left" || (p_normal_is_start && (p_value == "normal" || p_value.is_empty()))) {
		return 0;
	}
	if (p_value == "center") {
		return 1;
	}
	if (p_value == "flex-end" || p_value == "end" || p_value == "right") {
		return 2;
	}
	return -1;
}

} // namespace

Vector2i DesignerGeometry::container_cell(bool p_grid, bool p_column_flow, const String &p_justify, const String &p_align) {
	if (p_grid) {
		const int x = place_of(p_justify, false), y = place_of(p_align, false);
		return x < 0 || y < 0 ? Vector2i(-1, -1) : Vector2i(x, y);
	}
	const int main = place_of(p_justify, true), cross = place_of(p_align, false);
	if (main < 0 || cross < 0) {
		return Vector2i(-1, -1);
	}
	return p_column_flow ? Vector2i(cross, main) : Vector2i(main, cross);
}

// ---- Layout presets ----

String DesignerGeometry::layout_preset_name(int p_preset) {
	static const char *const NAMES[LP_COUNT] = {
		"Top Left", "Top Centre", "Top Right", "Top Wide",
		"Centre Left", "Centre", "Centre Right", "Middle Wide",
		"Bottom Left", "Bottom Centre", "Bottom Right", "Bottom Wide",
		"Left Tall", "Centre Tall", "Right Tall", "Fill Parent"
	};
	return p_preset >= 0 && p_preset < LP_COUNT ? String(NAMES[p_preset]) : String();
}

namespace {

// One axis of a positioned element: the near and far offsets ("" for none). Centring is both at 0 with auto margins and, for a size
// left auto, fit-content: `left: 50%` with a translate would cap a shrink-to-fit element at half its parent.
struct PinnedAxis {
	String near_side;
	String far_side;
};

PinnedAxis pinned_axis(int p_axis) {
	PinnedAxis a;
	switch (p_axis) {
		case LA_START: {
			a.near_side = "0";
		} break;
		case LA_CENTER: {
			a.near_side = "0";
			a.far_side = "0";
		} break;
		case LA_END: {
			a.far_side = "0";
		} break;
		default: {
			a.near_side = "0";
			a.far_side = "0";
		} break;
	}
	return a;
}

String flex_align(int p_axis) {
	static const char *const V[4] = { "flex-start", "center", "flex-end", "stretch" };
	return V[CLAMP(p_axis, 0, 3)];
}

String grid_align(int p_axis) {
	static const char *const V[4] = { "start", "center", "end", "stretch" };
	return V[CLAMP(p_axis, 0, 3)];
}

} // namespace

LayoutPresetResult DesignerGeometry::layout_preset(int p_preset, const LayoutPresetContext &p_context) {
	LayoutPresetResult r;
	const int h = CLAMP(p_preset, 0, LP_COUNT - 1) & 3;
	const int v = CLAMP(p_preset, 0, LP_COUNT - 1) >> 2;
	if (p_context.kind == LayoutPresetContext::GRID_ITEM) {
		r.properties.push_back({ "justify-self", grid_align(h) });
		r.properties.push_back({ "align-self", grid_align(v) });
		return r;
	}
	if (p_context.kind == LayoutPresetContext::FLEX_ITEM) {
		const int main_axis = p_context.column ? v : h;
		const int cross_axis = p_context.column ? h : v;
		const String start_margin = p_context.column ? "margin-top" : "margin-left";
		const String end_margin = p_context.column ? "margin-bottom" : "margin-right";
		// Auto margins take the free space along the main axis: the one after the item keeps it at the start.
		r.properties.push_back({ start_margin, main_axis == LA_CENTER || main_axis == LA_END ? "auto" : "" });
		r.properties.push_back({ end_margin, main_axis == LA_CENTER || main_axis == LA_START ? "auto" : "" });
		r.properties.push_back({ "flex-grow", main_axis == LA_STRETCH ? "1" : "" });
		r.properties.push_back({ "align-self", flex_align(cross_axis) });
		return r;
	}
	// Positioned: absolutely placed inside the parent.
	if (p_context.position != "absolute" && p_context.position != "fixed") {
		r.properties.push_back({ "position", "absolute" });
		r.needs_positioned_parent = true;
	}
	const PinnedAxis x = pinned_axis(h), y = pinned_axis(v);
	const bool fill = h == LA_STRETCH && v == LA_STRETCH;
	static const char *const SIDES[4] = { "top", "right", "bottom", "left" };
	const String values[4] = { y.near_side, x.far_side, y.far_side, x.near_side };
	if (fill) {
		r.properties.push_back({ "inset", "0" });
		for (const char *side : SIDES) {
			r.properties.push_back({ side, "" });
		}
	} else if (p_context.inset_declared) {
		String list;
		for (int i = 0; i < 4; i++) {
			list += (i ? " " : "") + (values[i].is_empty() ? String("auto") : values[i]);
		}
		r.properties.push_back({ "inset", list });
		for (const char *side : SIDES) {
			r.properties.push_back({ side, "" });
		}
	} else {
		for (int i = 0; i < 4; i++) {
			r.properties.push_back({ SIDES[i], values[i] });
		}
	}
	r.properties.push_back({ "translate", "" }); // What an earlier centring wrote.
	// Margins: auto ones centre on an axis; on any other a margin the cascade has as auto is taken away. Sizes: a stretch takes the
	// size away, a centre gives an auto size fit-content (an explicit one stays), and any other pin takes a fit-content away.
	const struct {
		int axis;
		const char *margin_near;
		const char *margin_far;
		int index_near;
		int index_far;
		const char *size;
		const String &declared;
	} axes[2] = {
		{ h, "margin-left", "margin-right", 3, 1, "width", p_context.width },
		{ v, "margin-top", "margin-bottom", 0, 2, "height", p_context.height },
	};
	for (int i = 0; i < 2; i++) {
		const auto &a = axes[i];
		const String declared = a.declared.strip_edges();
		if (a.axis == LA_CENTER) {
			r.properties.push_back({ a.margin_near, "auto" });
			r.properties.push_back({ a.margin_far, "auto" });
			if (declared.is_empty() || declared == "auto" || declared == "fit-content") {
				r.properties.push_back({ a.size, "fit-content" });
			}
			continue;
		}
		if (p_context.margin_auto[a.index_near]) {
			r.properties.push_back({ a.margin_near, "" });
		}
		if (p_context.margin_auto[a.index_far]) {
			r.properties.push_back({ a.margin_far, "" });
		}
		if (a.axis == LA_STRETCH || declared == "fit-content") {
			r.properties.push_back({ a.size, "" });
		}
	}
	return r;
}

Vector<StyleProperty> DesignerGeometry::container_preset(ContainerPreset p_preset, int p_columns, bool p_was_grid, bool p_was_column) {
	Vector<StyleProperty> out;
	switch (p_preset) {
		case CP_ROW: {
			out.push_back({ "display", "flex" });
			out.push_back({ "flex-direction", "" });
			out.push_back({ "grid-template-columns", "" });
		} break;
		case CP_COLUMN: {
			out.push_back({ "display", "flex" });
			out.push_back({ "flex-direction", "column" });
			out.push_back({ "grid-template-columns", "" });
		} break;
		case CP_CENTRED: {
			out.push_back({ "display", p_was_grid ? "grid" : "flex" });
			for (const StyleProperty &p : container_alignment(p_was_grid, !p_was_grid && p_was_column, 1, 1)) {
				out.push_back(p);
			}
		} break;
		case CP_GRID: {
			out.push_back({ "display", "grid" });
			out.push_back({ "flex-direction", "" });
			out.push_back({ "grid-template-columns", vformat("repeat(%d, 1fr)", MAX(1, p_columns)) });
		} break;
	}
	return out;
}

} // namespace HtmlUI
