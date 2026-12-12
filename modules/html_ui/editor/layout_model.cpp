/**************************************************************************/
/*  layout_model.cpp                                                      */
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

#include "layout_model.h"

namespace HtmlUI {

String LayoutModel::format_number(float p_value) {
	const double v = Math::round(double(p_value) * 100.0) / 100.0;
	if (Math::abs(v) < 0.005) {
		return "0";
	}
	String s = String::num(v, 2);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

String LayoutModel::format_size(float p_value) {
	return format_number(p_value) + "px";
}

// ---- Grid ----

LayoutTracks LayoutModel::parse_tracks(const String &p_text) {
	LayoutTracks out;
	const String text = p_text.strip_edges();
	if (text.is_empty() || text == "none") {
		return out;
	}
	Vector<String> pending;
	int i = 0;
	const int n = text.length();
	while (i < n) {
		const char32_t c = text[i];
		if (c == ' ' || c == '\t' || c == '\n') {
			i++;
			continue;
		}
		if (c == '[') {
			const int close = text.find_char(']', i);
			if (close < 0) {
				return LayoutTracks();
			}
			const Vector<String> names = text.substr(i + 1, close - i - 1).split(" ", false);
			for (const String &name : names) {
				pending.push_back(name);
			}
			i = close + 1;
			continue;
		}
		int end = i;
		while (end < n && text[end] != ' ' && text[end] != '\t' && text[end] != '\n') {
			end++;
		}
		const String token = text.substr(i, end - i);
		i = end;
		if (token == "subgrid") {
			out.subgrid = true;
			continue;
		}
		out.names.push_back(pending);
		pending.clear();
		out.sizes.push_back(token.to_float());
	}
	out.names.push_back(pending);
	out.valid = out.subgrid || !out.sizes.is_empty();
	return out;
}

Vector<LayoutGridArea> LayoutModel::parse_areas(const String &p_text) {
	Vector<LayoutGridArea> out;
	const String text = p_text.strip_edges();
	if (text.is_empty() || text == "none") {
		return out;
	}
	int row = 0;
	int i = 0;
	while (i < text.length()) {
		const int open = text.find_char('"', i);
		if (open < 0) {
			break;
		}
		const int close = text.find_char('"', open + 1);
		if (close < 0) {
			break;
		}
		const Vector<String> cells = text.substr(open + 1, close - open - 1).split(" ", false);
		for (int column = 0; column < cells.size(); column++) {
			if (cells[column] == ".") {
				continue;
			}
			int found = -1;
			for (int a = 0; a < out.size(); a++) {
				if (out[a].name == cells[column]) {
					found = a;
				}
			}
			if (found < 0) {
				LayoutGridArea area;
				area.name = cells[column];
				area.row_start = row + 1;
				area.row_end = row + 2;
				area.column_start = column + 1;
				area.column_end = column + 2;
				out.push_back(area);
			} else {
				LayoutGridArea &area = out.write[found];
				area.row_start = MIN(area.row_start, row + 1);
				area.row_end = MAX(area.row_end, row + 2);
				area.column_start = MIN(area.column_start, column + 1);
				area.column_end = MAX(area.column_end, column + 2);
			}
		}
		row++;
		i = close + 1;
	}
	return out;
}

// Where the first track starts, for justify-content / align-content values that put the tracks in the middle or at the end.
static float _distribution_offset(const String &p_value, float p_free) {
	if (p_free <= 0) {
		return 0;
	}
	if (p_value == "center") {
		return p_free / 2;
	}
	if (p_value == "end" || p_value == "flex-end" || p_value == "right") {
		return p_free;
	}
	return 0;
}

// The tracks and lines of one axis, from `p_origin`.
static void _grid_axis(const LayoutTracks &p_tracks, float p_origin, float p_gap, Vector<LayoutGridTrack> &r_tracks, Vector<LayoutGridLine> &r_lines, Vector<Vector<float>> &r_gaps) {
	const int n = p_tracks.sizes.size();
	float pos = p_origin;
	for (int i = 0; i < n; i++) {
		LayoutGridTrack t;
		t.start = pos;
		t.end = pos + p_tracks.sizes[i];
		r_tracks.push_back(t);
		pos = t.end + (i + 1 < n ? p_gap : 0);
	}
	for (int i = 0; i <= n; i++) {
		LayoutGridLine line;
		line.number = i + 1;
		line.negative = line.number - (n + 1) - 1;
		line.before = i == 0 ? p_origin : r_tracks[i - 1].end;
		line.after = i == n ? (n == 0 ? p_origin : r_tracks[n - 1].end) : r_tracks[i].start;
		if (i < p_tracks.names.size()) {
			line.names = p_tracks.names[i];
		}
		r_lines.push_back(line);
		if (i > 0 && i < n && line.after - line.before > 0.01f) {
			Vector<float> g;
			g.push_back(line.before);
			g.push_back(line.after);
			r_gaps.push_back(g);
		}
	}
}

LayoutGridGeometry LayoutModel::grid_geometry(const Rect2 &p_content, const String &p_columns, const String &p_rows, const String &p_areas, float p_column_gap, float p_row_gap, const String &p_justify, const String &p_align) {
	LayoutGridGeometry out;
	const LayoutTracks columns = parse_tracks(p_columns);
	const LayoutTracks rows = parse_tracks(p_rows);
	out.content = p_content;
	if (!columns.valid && !rows.valid) {
		return out;
	}
	out.valid = true;
	float total_x = 0, total_y = 0;
	for (int i = 0; i < columns.sizes.size(); i++) {
		total_x += columns.sizes[i] + (i > 0 ? p_column_gap : 0);
	}
	for (int i = 0; i < rows.sizes.size(); i++) {
		total_y += rows.sizes[i] + (i > 0 ? p_row_gap : 0);
	}
	const float origin_x = p_content.position.x + _distribution_offset(p_justify, p_content.size.x - total_x);
	const float origin_y = p_content.position.y + _distribution_offset(p_align, p_content.size.y - total_y);
	Vector<Vector<float>> column_gaps, row_gaps;
	_grid_axis(columns, origin_x, p_column_gap, out.columns, out.column_lines, column_gaps);
	_grid_axis(rows, origin_y, p_row_gap, out.rows, out.row_lines, row_gaps);
	const float top = out.rows.is_empty() ? origin_y : out.rows[0].start;
	const float bottom = out.rows.is_empty() ? origin_y : out.rows[out.rows.size() - 1].end;
	const float left = out.columns.is_empty() ? origin_x : out.columns[0].start;
	const float right = out.columns.is_empty() ? origin_x : out.columns[out.columns.size() - 1].end;
	out.tracks = Rect2(left, top, right - left, bottom - top);
	for (const Vector<float> &g : column_gaps) {
		out.gaps.push_back(Rect2(g[0], top, g[1] - g[0], bottom - top));
	}
	for (const Vector<float> &g : row_gaps) {
		out.gaps.push_back(Rect2(left, g[0], right - left, g[1] - g[0]));
	}
	// Areas: their rects, and the name-start / name-end lines they imply.
	const Vector<LayoutGridArea> areas = parse_areas(p_areas);
	for (const LayoutGridArea &area : areas) {
		if (area.column_end - 2 >= out.columns.size() || area.row_end - 2 >= out.rows.size()) {
			continue; // An area the tracks do not reach.
		}
		LayoutGridAreaRect r;
		r.name = area.name;
		const float x0 = out.columns[area.column_start - 1].start;
		const float x1 = out.columns[area.column_end - 2].end;
		const float y0 = out.rows[area.row_start - 1].start;
		const float y1 = out.rows[area.row_end - 2].end;
		r.rect = Rect2(x0, y0, x1 - x0, y1 - y0);
		out.areas.push_back(r);
		auto add_name = [](LayoutGridLine &p_line, const String &p_name) {
			if (!p_line.names.has(p_name)) {
				p_line.names.push_back(p_name);
			}
		};
		add_name(out.column_lines.write[area.column_start - 1], area.name + "-start");
		add_name(out.column_lines.write[area.column_end - 1], area.name + "-end");
		add_name(out.row_lines.write[area.row_start - 1], area.name + "-start");
		add_name(out.row_lines.write[area.row_end - 1], area.name + "-end");
	}
	return out;
}

String LayoutModel::line_label(const LayoutGridLine &p_line, int p_mode, bool p_negative) {
	if (p_mode == 0) {
		return String();
	}
	if (p_mode == 2 && !p_line.names.is_empty()) {
		String text;
		for (const String &name : p_line.names) {
			text += (text.is_empty() ? "" : "\n") + name; // One above the other, as the dev tools stack them.
		}
		return text;
	}
	return itos(p_negative ? p_line.negative : p_line.number);
}

// ---- Flex ----

namespace {

struct Axes {
	int main;
	int cross;
	Rect2 make(float p_main_start, float p_main_end, float p_cross_start, float p_cross_end) const {
		Vector2 pos, size;
		pos[main] = p_main_start;
		size[main] = p_main_end - p_main_start;
		pos[cross] = p_cross_start;
		size[cross] = p_cross_end - p_cross_start;
		return Rect2(pos, size);
	}
	float start(const Rect2 &p_rect, int p_axis) const { return p_rect.position[p_axis]; }
	float end(const Rect2 &p_rect, int p_axis) const { return p_rect.position[p_axis] + p_rect.size[p_axis]; }
};

struct SortItemsByMain {
	const Vector<Rect2> *boxes = nullptr;
	int axis = 0;
	bool operator()(int p_a, int p_b) const { return (*boxes)[p_a].position[axis] < (*boxes)[p_b].position[axis]; }
};

struct SortLinesByStart {
	bool operator()(const Vector2 &p_a, const Vector2 &p_b) const { return p_a.x < p_b.x; }
};

} // namespace

LayoutFlexGeometry LayoutModel::flex_geometry(const Rect2 &p_content, const String &p_direction, const String &p_wrap, const String &p_justify, const Vector<LayoutFlexItem> &p_items) {
	LayoutFlexGeometry out;
	out.content = p_content;
	out.column = p_direction.begins_with("column");
	out.valid = true;
	Axes ax;
	ax.main = out.column ? 1 : 0;
	ax.cross = 1 - ax.main;
	const bool reverse = p_direction.ends_with("-reverse");
	const bool wrap_reverse = p_wrap == "wrap-reverse";
	const bool wraps = p_wrap == "wrap" || wrap_reverse;

	Vector<Rect2> margin_boxes;
	for (const LayoutFlexItem &item : p_items) {
		out.items.push_back(item.border);
		margin_boxes.push_back(item.border.grow_individual(item.margin[3], item.margin[0], item.margin[1], item.margin[2]));
	}
	if (p_items.is_empty()) {
		return out;
	}

	// The lines: items grouped by where they sit across the container.
	Vector<Vector<int>> lines;
	float line_start = 0, line_end = 0;
	for (int i = 0; i < margin_boxes.size(); i++) {
		const float cs = ax.start(margin_boxes[i], ax.cross);
		const float ce = ax.end(margin_boxes[i], ax.cross);
		bool new_line = lines.is_empty();
		if (wraps && !new_line) {
			new_line = wrap_reverse ? ce <= line_start + 0.5f : cs >= line_end - 0.5f;
		}
		if (new_line) {
			lines.push_back(Vector<int>());
			line_start = cs;
			line_end = ce;
		}
		lines.write[lines.size() - 1].push_back(i);
		line_start = MIN(line_start, cs);
		line_end = MAX(line_end, ce);
	}

	const float main_start = ax.start(p_content, ax.main);
	const float main_end = ax.end(p_content, ax.main);
	const bool lead_logical = p_justify == "center" || p_justify == "end" || p_justify == "flex-end" || p_justify == "right" || p_justify == "space-around" || p_justify == "space-evenly";
	const bool trail_logical = p_justify == "center" || p_justify == "space-around" || p_justify == "space-evenly";
	const bool lead = reverse ? trail_logical : lead_logical;
	const bool trail = reverse ? lead_logical : trail_logical;

	Vector<Vector2> extents; // The cross extent of each line.
	for (const Vector<int> &line : lines) {
		float cs = 1e30f, ce = -1e30f;
		Vector<int> order = line;
		for (int idx : line) {
			cs = MIN(cs, ax.start(margin_boxes[idx], ax.cross));
			ce = MAX(ce, ax.end(margin_boxes[idx], ax.cross));
		}
		if (!wraps) {
			cs = ax.start(p_content, ax.cross);
			ce = ax.end(p_content, ax.cross);
		}
		extents.push_back(Vector2(cs, ce));
		out.lines.push_back(ax.make(main_start, main_end, cs, ce));
		// The space between the items on the line, and before and after them.
		SortItemsByMain by_main;
		by_main.boxes = &margin_boxes;
		by_main.axis = ax.main;
		order.sort_custom<SortItemsByMain>(by_main);
		float cursor = main_start;
		for (int k = 0; k < order.size(); k++) {
			const Rect2 &box = margin_boxes[order[k]];
			const float s = ax.start(box, ax.main);
			if (s - cursor > 0.5f && (k > 0 || lead)) {
				out.spaces.push_back(ax.make(cursor, s, cs, ce));
			}
			cursor = MAX(cursor, ax.end(box, ax.main));
		}
		if (main_end - cursor > 0.5f && trail) {
			out.spaces.push_back(ax.make(cursor, main_end, cs, ce));
		}
	}
	// Between lines.
	Vector<Vector2> sorted = extents;
	sorted.sort_custom<SortLinesByStart>();
	for (int i = 0; i + 1 < sorted.size(); i++) {
		const float a = sorted[i].y;
		const float b = sorted[i + 1].x;
		if (b - a > 0.5f) {
			out.spaces.push_back(ax.make(main_start, main_end, a, b));
		}
		const float mid = (a + b) / 2;
		out.separators.push_back(ax.make(main_start, main_end, mid, mid));
	}
	return out;
}

// ---- Box model ----

static bool _is_plain_number(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	bool digits = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c >= '0' && c <= '9') {
			digits = true;
		} else if (!((c == '-' || c == '+') && i == 0) && c != '.') {
			return false;
		}
	}
	return digits;
}

static bool _is_length_with_unit(const String &p_text, float &r_number) {
	static const char *UNITS[] = { "px", "em", "rem", "%", "vw", "vh", "vmin", "vmax", "ch", "ex", "lh", "cm", "mm", "in", "pt", "pc", "q", "svw", "svh", "lvw", "lvh", "dvw", "dvh", "cqw", "cqh", "cqi", "cqb", "cap", "ic", "rlh", nullptr };
	int split = p_text.length();
	while (split > 0) {
		const char32_t c = p_text[split - 1];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '%') {
			split--;
		} else {
			break;
		}
	}
	if (split == 0 || split == p_text.length()) {
		return false;
	}
	const String number = p_text.substr(0, split);
	if (!_is_plain_number(number)) {
		return false;
	}
	const String unit = p_text.substr(split).to_lower();
	for (int i = 0; UNITS[i]; i++) {
		if (unit == UNITS[i]) {
			r_number = number.to_float();
			return true;
		}
	}
	return false;
}

static bool _is_function_value(const String &p_text) {
	static const char *FUNCTIONS[] = { "calc(", "min(", "max(", "clamp(", "var(", "env(", "round(", "mod(", "rem(", nullptr };
	bool known = false;
	for (int i = 0; FUNCTIONS[i]; i++) {
		known = known || p_text.to_lower().begins_with(FUNCTIONS[i]);
	}
	if (!known || !p_text.ends_with(")")) {
		return false;
	}
	int depth = 0;
	for (int i = 0; i < p_text.length(); i++) {
		if (p_text[i] == '(') {
			depth++;
		} else if (p_text[i] == ')') {
			depth--;
			if (depth < 0 || (depth == 0 && i != p_text.length() - 1)) {
				return false;
			}
		}
	}
	return depth == 0;
}

LayoutBoxEdit LayoutModel::box_edit(const String &p_property, const String &p_text, const LayoutBoxContext &p_context) {
	LayoutBoxEdit out;
	const String text = p_text.strip_edges();
	const bool is_margin = p_property.begins_with("margin-");
	const bool is_border = p_property.begins_with("border-") && p_property.ends_with("-width");
	const bool is_padding = p_property.begins_with("padding-");
	const bool is_size = p_property == "width" || p_property == "height";
	if (!is_margin && !is_border && !is_padding && !is_size) {
		out.error = vformat("%s is not a box model property.", p_property);
		return out;
	}
	if (text.is_empty() || text == "-" || text == "–") {
		out.ok = true;
		out.properties.push_back({ p_property, String() });
		return out;
	}
	String value;
	float number = 0;
	const bool plain = _is_plain_number(text);
	if (plain || _is_length_with_unit(text, number)) {
		if (plain) {
			number = text.to_float();
		}
		if (number < 0 && !is_margin) {
			out.error = "A negative value is not allowed here.";
			return out;
		}
		const bool px = plain || text.to_lower().ends_with("px");
		if (is_size && p_context.border_box_sizing && px) {
			// The field shows the content box; the property names the border box.
			const int a = p_property == "width" ? 3 : 0;
			const int b = p_property == "width" ? 1 : 2;
			number += p_context.padding[a] + p_context.padding[b] + p_context.border[a] + p_context.border[b];
			value = VisualEdit::format_px(number);
		} else {
			value = plain ? VisualEdit::format_px(number) : text;
		}
	} else if (_is_function_value(text)) {
		value = text;
	} else {
		const String lower = text.to_lower();
		bool ok = lower == "inherit" || lower == "initial" || lower == "unset" || lower == "revert";
		ok = ok || ((is_margin || is_size) && lower == "auto");
		ok = ok || (is_size && (lower == "fit-content" || lower == "min-content" || lower == "max-content" || lower == "stretch"));
		ok = ok || (is_border && (lower == "thin" || lower == "medium" || lower == "thick"));
		if (!ok) {
			out.error = vformat("\"%s\" is not a value for %s.", text, p_property);
			return out;
		}
		value = lower;
	}
	out.ok = true;
	out.properties.push_back({ p_property, value });
	if (is_border) {
		const int side = p_property == "border-top-width" ? 0 : (p_property == "border-right-width" ? 1 : (p_property == "border-bottom-width" ? 2 : 3));
		const String style = p_context.border_style[side];
		const bool has_width = value != "0" && value != "0px";
		if (has_width && (style == "none" || style == "hidden")) {
			static const char *NAMES[] = { "border-top-style", "border-right-style", "border-bottom-style", "border-left-style" };
			out.properties.push_back({ NAMES[side], "solid" });
		}
	}
	return out;
}

} // namespace HtmlUI
