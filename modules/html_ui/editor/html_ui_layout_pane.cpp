/**************************************************************************/
/*  html_ui_layout_pane.cpp                                               */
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

#include "html_ui_layout_pane.h"

#include "html_ui_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"

using namespace HtmlUI;

// ---- Overlay ----

// The colours the overlays take, by element: the same element always gets the same one.
static const Color OVERLAY_COLORS[] = {
	Color(0.91, 0.5, 0.5),
	Color(0.5, 0.13, 0.82),
	Color(0.12, 0.59, 0.78),
	Color(0.12, 0.63, 0.35),
	Color(0.9, 0.58, 0.12),
	Color(0.78, 0.24, 0.59),
	Color(0.31, 0.43, 0.9),
	Color(0.55, 0.55, 0.1),
};
static const int OVERLAY_COLOR_COUNT = sizeof(OVERLAY_COLORS) / sizeof(OVERLAY_COLORS[0]);

Color HtmlUILayoutPane::color_for_node(int p_node) {
	return OVERLAY_COLORS[Math::abs(p_node) % OVERLAY_COLOR_COUNT];
}

void HtmlUILayoutOverlay::_hatch(const Rect2 &p_rect, const Color &p_color) const {
	const float px = 1.0f / zoom;
	const float spacing = 5.0f * px;
	const float w = p_rect.size.x, h = p_rect.size.y;
	if (w <= 0 || h <= 0) {
		return;
	}
	for (float k = -h; k < w; k += spacing) {
		const float t0 = MAX(0.0f, -k);
		const float t1 = MIN(h, w - k);
		if (t1 > t0) {
			const_cast<HtmlUILayoutOverlay *>(this)->draw_line(p_rect.position + Point2(k + t0, t0), p_rect.position + Point2(k + t1, t1), p_color, px);
		}
	}
}

// anchor: 0 centred on p_at.x with its top at p_at.y, 1 ending at p_at.x and centred on p_at.y, 2 starting at p_at.x and centred on
// p_at.y, 3 centred on p_at, 4 centred on p_at.x with its bottom at p_at.y.
void HtmlUILayoutOverlay::_pill(const Point2 &p_at, const String &p_text, const Color &p_color, int p_anchor) {
	if (p_text.is_empty()) {
		return;
	}
	const float px = 1.0f / zoom;
	Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
	if (font.is_null()) {
		return;
	}
	const float size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts)) * px * 0.85f;
	const Vector<String> text_lines = p_text.split("\n");
	float widest = 0;
	for (const String &l : text_lines) {
		widest = MAX(widest, font->get_string_size(l, HORIZONTAL_ALIGNMENT_LEFT, -1, size).x);
	}
	const float line_height = font->get_height(size);
	const Size2 box = Size2(widest, line_height * text_lines.size()) + Size2(6 * px, 2 * px);
	Point2 pos = p_at;
	switch (p_anchor) {
		case 0:
			pos.x -= box.x / 2;
			break;
		case 1:
			pos.x -= box.x;
			pos.y -= box.y / 2;
			break;
		case 2:
			pos.y -= box.y / 2;
			break;
		case 3:
			pos -= box / 2;
			break;
		default:
			pos.x -= box.x / 2;
			pos.y -= box.y;
			break;
	}
	draw_rect(Rect2(pos, box), Color(p_color.r, p_color.g, p_color.b, 0.95));
	const float luminance = p_color.r * 0.3f + p_color.g * 0.59f + p_color.b * 0.11f;
	for (int i = 0; i < text_lines.size(); i++) {
		const float w = font->get_string_size(text_lines[i], HORIZONTAL_ALIGNMENT_LEFT, -1, size).x;
		draw_string(font, pos + Point2(3 * px + (widest - w) / 2, 1 * px + i * line_height + font->get_ascent(size)), text_lines[i], HORIZONTAL_ALIGNMENT_LEFT, -1, size, luminance > 0.62f ? Color(0.1, 0.1, 0.12) : Color(1, 1, 1));
	}
	DrawnLabel l;
	l.rect = Rect2(pos, box);
	l.text = p_text;
	labels.push_back(l);
}

void HtmlUILayoutOverlay::_draw_grid(const Grid &p_grid) {
	const LayoutGridGeometry &g = p_grid.geometry;
	if (!g.valid) {
		return;
	}
	const float px = 1.0f / zoom;
	const Color line = Color(p_grid.color.r, p_grid.color.g, p_grid.color.b, 0.9);
	const Color fill = Color(p_grid.color.r, p_grid.color.g, p_grid.color.b, 0.12);
	const Color hatch = Color(p_grid.color.r, p_grid.color.g, p_grid.color.b, 0.45);
	const Rect2 tr = g.tracks;
	draw_rect(g.content, line, false, px);
	for (const Rect2 &gap : g.gaps) {
		draw_rect(gap, fill);
		_hatch(gap, hatch);
	}
	const Size2 extent = get_size();
	const float y0 = settings.extend_lines ? 0.0f : tr.position.y;
	const float y1 = settings.extend_lines ? MAX(extent.y, tr.get_end().y) : tr.get_end().y;
	const float x0 = settings.extend_lines ? 0.0f : tr.position.x;
	const float x1 = settings.extend_lines ? MAX(extent.x, tr.get_end().x) : tr.get_end().x;
	for (const LayoutGridLine &l : g.column_lines) {
		draw_line(Point2(l.before, y0), Point2(l.before, y1), line, px);
		if (Math::abs(l.after - l.before) > 0.01f) {
			draw_line(Point2(l.after, y0), Point2(l.after, y1), line, px);
		}
	}
	for (const LayoutGridLine &l : g.row_lines) {
		draw_line(Point2(x0, l.before), Point2(x1, l.before), line, px);
		if (Math::abs(l.after - l.before) > 0.01f) {
			draw_line(Point2(x0, l.after), Point2(x1, l.after), line, px);
		}
	}
	if (settings.area_names) {
		for (const LayoutGridAreaRect &a : g.areas) {
			draw_rect(a.rect, Color(p_grid.color.r, p_grid.color.g, p_grid.color.b, 0.75), false, 1.5f * px);
			_pill(a.rect.position + Point2(3 * px, 3 * px + 6 * px), a.name, p_grid.color, 2);
		}
	}
	if (settings.track_sizes) {
		for (const LayoutGridTrack &t : g.columns) {
			_pill(Point2((t.start + t.end) / 2, tr.position.y - 2 * px), t.label.is_empty() ? LayoutModel::format_size(t.end - t.start) : t.label, p_grid.color, 4);
		}
		for (const LayoutGridTrack &t : g.rows) {
			_pill(Point2(tr.position.x - 3 * px, (t.start + t.end) / 2), t.label.is_empty() ? LayoutModel::format_size(t.end - t.start) : t.label, p_grid.color, 1);
		}
	}
	if (settings.line_labels > 0) {
		const bool numbers = settings.line_labels == 1;
		const int n_columns = g.column_lines.size();
		for (int i = 0; i < n_columns; i++) {
			const LayoutGridLine &l = g.column_lines[i];
			const float x = i == n_columns - 1 ? l.before : l.after;
			_pill(Point2(x, tr.position.y + 2 * px), LayoutModel::line_label(l, settings.line_labels, false), p_grid.color, 0);
			if (numbers) {
				_pill(Point2(x, tr.get_end().y - 2 * px), LayoutModel::line_label(l, 1, true), p_grid.color, 4);
			}
		}
		const int n_rows = g.row_lines.size();
		for (int i = 0; i < n_rows; i++) {
			const LayoutGridLine &l = g.row_lines[i];
			const float y = i == n_rows - 1 ? l.before : l.after;
			_pill(Point2(tr.position.x + 2 * px, y), LayoutModel::line_label(l, settings.line_labels, false), p_grid.color, 2);
			if (numbers) {
				_pill(Point2(tr.get_end().x - 2 * px, y), LayoutModel::line_label(l, 1, true), p_grid.color, 1);
			}
		}
	}
}

void HtmlUILayoutOverlay::_draw_flex(const Flex &p_flex) {
	const LayoutFlexGeometry &g = p_flex.geometry;
	if (!g.valid) {
		return;
	}
	const float px = 1.0f / zoom;
	const Color line = Color(p_flex.color.r, p_flex.color.g, p_flex.color.b, 0.9);
	const Color fill = Color(p_flex.color.r, p_flex.color.g, p_flex.color.b, 0.1);
	const Color hatch = Color(p_flex.color.r, p_flex.color.g, p_flex.color.b, 0.45);
	auto dashed_rect = [&](const Rect2 &p_rect, float p_dash) {
		const Point2 a = p_rect.position, b = p_rect.get_end();
		draw_dashed_line(a, Point2(b.x, a.y), line, px, p_dash, false);
		draw_dashed_line(Point2(b.x, a.y), b, line, px, p_dash, false);
		draw_dashed_line(b, Point2(a.x, b.y), line, px, p_dash, false);
		draw_dashed_line(Point2(a.x, b.y), a, line, px, p_dash, false);
	};
	for (const Rect2 &s : g.spaces) {
		draw_rect(s, fill);
		_hatch(s, hatch);
	}
	dashed_rect(g.content, 4 * px);
	if (g.lines.size() > 1) {
		for (const Rect2 &l : g.lines) {
			dashed_rect(l, 3 * px);
		}
	}
	for (const Rect2 &s : g.separators) {
		draw_dashed_line(s.position, s.get_end(), line, px, 4 * px, false);
	}
	for (const Rect2 &item : g.items) {
		draw_rect(item, Color(p_flex.color.r, p_flex.color.g, p_flex.color.b, 0.07));
		dashed_rect(item, 2 * px);
	}
	// What flexing did to each item: a tick where the base size ended and an arrow to where the used size does, pointing the way it
	// grew or shrank, as the dev tools do.
	const Color arrow_color = Color(p_flex.color.r, p_flex.color.g, p_flex.color.b, 1.0);
	for (const LayoutFlexArrow &a : g.arrows) {
		const Vector2 dir = (a.to - a.from).normalized();
		const Vector2 normal = Vector2(-dir.y, dir.x);
		const float head = MIN(6 * px, (a.to - a.from).length() * 0.5f);
		draw_line(a.from - normal * 4 * px, a.from + normal * 4 * px, arrow_color, 1.5f * px);
		draw_line(a.from, a.to, arrow_color, 1.5f * px);
		Vector<Vector2> points;
		points.push_back(a.to);
		points.push_back(a.to - dir * head + normal * head * 0.6f);
		points.push_back(a.to - dir * head - normal * head * 0.6f);
		draw_colored_polygon(points, arrow_color);
	}
}

void HtmlUILayoutOverlay::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	labels.clear();
	for (const Flex &f : flexes) {
		_draw_flex(f);
	}
	for (const Grid &g : grids) {
		_draw_grid(g);
	}
}

void HtmlUILayoutOverlay::set_overlays(const Vector<Grid> &p_grids, const Vector<Flex> &p_flexes) {
	grids = p_grids;
	flexes = p_flexes;
	queue_redraw();
}

void HtmlUILayoutOverlay::set_settings(const Settings &p_settings) {
	settings = p_settings;
	queue_redraw();
}

void HtmlUILayoutOverlay::set_zoom(float p_zoom) {
	zoom = MAX(p_zoom, 0.01f);
	queue_redraw();
}

Vector<String> HtmlUILayoutOverlay::describe() const {
	Vector<String> out;
	for (const Grid &g : grids) {
		out.push_back(vformat("grid %d", g.node));
	}
	for (const Flex &f : flexes) {
		out.push_back(vformat("flex %d", f.node));
	}
	return out;
}

Vector<String> HtmlUILayoutOverlay::get_label_texts() const {
	Vector<String> out;
	for (const DrawnLabel &l : labels) {
		out.push_back(l.text);
	}
	return out;
}

int HtmlUILayoutOverlay::get_arrow_count() const {
	int n = 0;
	for (const Flex &f : flexes) {
		n += f.geometry.arrows.size();
	}
	return n;
}

HtmlUILayoutOverlay::HtmlUILayoutOverlay() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
}

// ---- Pane ----

void HtmlUILayoutPane::_bind_methods() {
	ADD_SIGNAL(MethodInfo("overlays_changed"));
	ADD_SIGNAL(MethodInfo("reveal_requested", PropertyInfo(Variant::INT, "node")));
}

void HtmlUILayoutPane::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED || p_what == NOTIFICATION_ENTER_TREE) {
		for (Label *l : headings) {
			l->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("bold"), EditorStringName(EditorFonts)));
		}
	}
}

void HtmlUILayoutPane::_load_settings() {
	if (!EditorSettings::get_singleton()) {
		return;
	}
	loading = true;
	const Dictionary d = EditorSettings::get_singleton()->get_project_metadata("html_ui", "layout_overlay_settings", Dictionary());
	line_labels->select(CLAMP(int(d.get("line_labels", 1)), 0, 2));
	track_sizes->set_pressed(bool(d.get("track_sizes", false)));
	area_names->set_pressed(bool(d.get("area_names", false)));
	extend_lines->set_pressed(bool(d.get("extend_lines", false)));
	loading = false;
}

void HtmlUILayoutPane::_save_settings() const {
	if (!EditorSettings::get_singleton()) {
		return;
	}
	Dictionary d;
	d["line_labels"] = line_labels->get_selected();
	d["track_sizes"] = track_sizes->is_pressed();
	d["area_names"] = area_names->is_pressed();
	d["extend_lines"] = extend_lines->is_pressed();
	EditorSettings::get_singleton()->set_project_metadata("html_ui", "layout_overlay_settings", d);
}

HtmlUILayoutOverlay::Settings HtmlUILayoutPane::get_settings() const {
	HtmlUILayoutOverlay::Settings s;
	s.line_labels = line_labels->get_selected();
	s.track_sizes = track_sizes->is_pressed();
	s.area_names = area_names->is_pressed();
	s.extend_lines = extend_lines->is_pressed();
	return s;
}

void HtmlUILayoutPane::_settings_changed() {
	if (loading) {
		return;
	}
	_save_settings();
	emit_signal("overlays_changed");
}

void HtmlUILayoutPane::_toggled(bool p_on, int p_index) {
	if (p_index < 0 || p_index >= entries.size()) {
		return;
	}
	const Entry &e = entries[p_index];
	HashSet<int> &on = e.grid ? grid_on : flex_on;
	if (p_on) {
		on.insert(e.node);
	} else {
		on.erase(e.node);
	}
	emit_signal("overlays_changed");
}

void HtmlUILayoutPane::_reveal(int p_index) {
	if (p_index >= 0 && p_index < entries.size()) {
		emit_signal("reveal_requested", entries[p_index].node);
	}
}

void HtmlUILayoutPane::set_containers(const Array &p_containers) {
	// The same list again (every reload asks): the rows stay, which also keeps the check box that is being clicked alive.
	if (p_containers.size() == entries.size()) {
		bool same = true;
		for (int i = 0; i < entries.size() && same; i++) {
			const Dictionary d = p_containers[i];
			same = int(d.get("node", -1)) == entries[i].node && String(d.get("label", String())) == entries[i].label && (String(d.get("kind", "grid")) == "grid") == entries[i].grid;
		}
		if (same) {
			return;
		}
	}
	for (Entry &e : entries) {
		if (e.check && e.check->get_parent()) {
			Node *row = e.check->get_parent();
			row->get_parent()->remove_child(row);
			row->queue_free();
		}
	}
	entries.clear();
	HashSet<int> grids_seen, flex_seen;
	for (int i = 0; i < p_containers.size(); i++) {
		const Dictionary d = p_containers[i];
		Entry e;
		e.node = d.get("node", -1);
		e.label = d.get("label", String());
		e.grid = String(d.get("kind", "grid")) == "grid";
		(e.grid ? grids_seen : flex_seen).insert(e.node);
		entries.push_back(e);
	}
	// A container that is no longer one is off.
	Vector<int> gone;
	for (const int n : grid_on) {
		if (!grids_seen.has(n)) {
			gone.push_back(n);
		}
	}
	for (int n : gone) {
		grid_on.erase(n);
	}
	gone.clear();
	for (const int n : flex_on) {
		if (!flex_seen.has(n)) {
			gone.push_back(n);
		}
	}
	for (int n : gone) {
		flex_on.erase(n);
	}
	for (int i = 0; i < entries.size(); i++) {
		Entry &e = entries.write[i];
		HBoxContainer *row = memnew(HBoxContainer);
		e.check = memnew(CheckBox);
		e.check->set_text(e.label);
		e.check->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		e.check->set_clip_text(true);
		e.check->set_tooltip_text(vformat(TTR("Draw the %s overlay of this container over the preview."), e.grid ? TTR("grid") : TTR("flexbox")));
		e.check->set_pressed_no_signal((e.grid ? grid_on : flex_on).has(e.node));
		e.check->connect(SceneStringName(toggled), callable_mp(this, &HtmlUILayoutPane::_toggled).bind(i));
		row->add_child(e.check);
		ColorRect *swatch = memnew(ColorRect);
		swatch->set_custom_minimum_size(Size2(14, 14) * EDSCALE);
		swatch->set_color(color_for_node(e.node));
		swatch->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
		row->add_child(swatch);
		Button *reveal = memnew(Button);
		reveal->set_flat(true);
		reveal->set_text(TTR("Select"));
		reveal->set_tooltip_text(TTR("Select this element."));
		reveal->connect(SceneStringName(pressed), callable_mp(this, &HtmlUILayoutPane::_reveal).bind(i));
		row->add_child(reveal);
		(e.grid ? grid_list : flex_list)->add_child(row);
	}
	bool any_grid = false, any_flex = false;
	for (const Entry &e : entries) {
		any_grid = any_grid || e.grid;
		any_flex = any_flex || !e.grid;
	}
	grid_empty->set_visible(!any_grid);
	flex_empty->set_visible(!any_flex);
}

Vector<int> HtmlUILayoutPane::get_on_grids() const {
	Vector<int> out;
	for (const Entry &e : entries) {
		if (e.grid && grid_on.has(e.node)) {
			out.push_back(e.node);
		}
	}
	return out;
}

Vector<int> HtmlUILayoutPane::get_on_flex() const {
	Vector<int> out;
	for (const Entry &e : entries) {
		if (!e.grid && flex_on.has(e.node)) {
			out.push_back(e.node);
		}
	}
	return out;
}

void HtmlUILayoutPane::set_on(int p_node, bool p_on) {
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].node == p_node && entries[i].check) {
			entries[i].check->set_pressed(p_on);
		}
	}
}

Vector<String> HtmlUILayoutPane::describe_entries() const {
	Vector<String> out;
	for (const Entry &e : entries) {
		out.push_back(vformat("%s %d %s %s", e.grid ? "grid" : "flex", e.node, e.label, (e.grid ? grid_on : flex_on).has(e.node) ? "on" : "off"));
	}
	return out;
}

bool HtmlUILayoutPane::test_toggle(int p_node, bool p_on) {
	for (const Entry &e : entries) {
		if (e.node == p_node && e.check) {
			e.check->set_pressed(p_on);
			return true;
		}
	}
	return false;
}

void HtmlUILayoutPane::test_set_settings(int p_line_labels, bool p_track_sizes, bool p_area_names, bool p_extend_lines) {
	line_labels->select(p_line_labels);
	track_sizes->set_pressed_no_signal(p_track_sizes);
	area_names->set_pressed_no_signal(p_area_names);
	extend_lines->set_pressed_no_signal(p_extend_lines);
	_settings_changed();
}

bool HtmlUILayoutPane::test_reveal(int p_node) {
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].node == p_node) {
			_reveal(i);
			return true;
		}
	}
	return false;
}

HtmlUILayoutPane::HtmlUILayoutPane() {
	scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	add_child(scroll);
	VBoxContainer *body = memnew(VBoxContainer);
	body->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(body);

	auto heading = [&](const String &p_text) {
		Label *l = memnew(Label);
		l->set_text(p_text);
		headings.push_back(l);
		body->add_child(l);
		return l;
	};

	box_title = heading(TTR("Box model"));
	box_model = memnew(HtmlUIBoxModel);
	box_model->set_editable(true);
	body->add_child(box_model);

	heading(TTR("Grid overlay settings"));
	line_labels = memnew(OptionButton);
	line_labels->add_item(TTR("Hide line labels"), 0);
	line_labels->add_item(TTR("Show line numbers"), 1);
	line_labels->add_item(TTR("Show line names"), 2);
	line_labels->select(1);
	line_labels->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUILayoutPane::_settings_changed).unbind(1));
	body->add_child(line_labels);
	track_sizes = memnew(CheckBox);
	track_sizes->set_text(TTR("Show track sizes"));
	body->add_child(track_sizes);
	area_names = memnew(CheckBox);
	area_names->set_text(TTR("Show area names"));
	body->add_child(area_names);
	extend_lines = memnew(CheckBox);
	extend_lines->set_text(TTR("Extend grid lines"));
	body->add_child(extend_lines);
	for (CheckBox *c : { track_sizes, area_names, extend_lines }) {
		c->connect(SceneStringName(toggled), callable_mp(this, &HtmlUILayoutPane::_settings_changed).unbind(1));
	}

	heading(TTR("Grid overlays"));
	grid_list = memnew(VBoxContainer);
	body->add_child(grid_list);
	grid_empty = memnew(Label);
	grid_empty->set_text(TTR("No grid containers on this page."));
	grid_empty->set_modulate(Color(1, 1, 1, 0.6));
	body->add_child(grid_empty);

	heading(TTR("Flexbox overlays"));
	flex_list = memnew(VBoxContainer);
	body->add_child(flex_list);
	flex_empty = memnew(Label);
	flex_empty->set_text(TTR("No flex containers on this page."));
	flex_empty->set_modulate(Color(1, 1, 1, 0.6));
	body->add_child(flex_empty);

	_load_settings();
}
