/**************************************************************************/
/*  html_ui_layout_pane.h                                                 */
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

#include "layout_model.h"

#include "scene/gui/box_container.h"
#include "scene/gui/control.h"

class CheckBox;
class Label;
class OptionButton;
class ScrollContainer;
class HtmlUIBoxModel;

// What the overlay draws for the grid and flex containers the user switched on in the Layout pane, over the preview in its own
// coordinates, as the browsers' dev tools do it: a grid's lines (numbered, or named), its gutters hatched, its track sizes, its areas
// named, the lines extended across the page; a flex container's outline, its items, its lines and the space between them.
class HtmlUILayoutOverlay : public Control {
	GDCLASS(HtmlUILayoutOverlay, Control);

public:
	struct Settings {
		int line_labels = 1; // 0 hidden, 1 numbers, 2 names.
		bool track_sizes = false;
		bool area_names = false;
		bool extend_lines = false;
	};
	struct Grid {
		int node = -1;
		Color color;
		HtmlUI::LayoutGridGeometry geometry;
	};
	struct Flex {
		int node = -1;
		Color color;
		HtmlUI::LayoutFlexGeometry geometry;
	};

private:
	Vector<Grid> grids;
	Vector<Flex> flexes;
	Settings settings;
	float zoom = 1.0;

	struct DrawnLabel {
		Rect2 rect;
		String text;
	};
	Vector<DrawnLabel> labels; // What the last draw wrote, for the tests.

	void _hatch(const Rect2 &p_rect, const Color &p_color) const;
	void _pill(const Point2 &p_at, const String &p_text, const Color &p_color, int p_anchor);
	void _draw_grid(const Grid &p_grid);
	void _draw_flex(const Flex &p_flex);

protected:
	void _notification(int p_what);

public:
	void set_overlays(const Vector<Grid> &p_grids, const Vector<Flex> &p_flexes);
	void set_settings(const Settings &p_settings);
	void set_zoom(float p_zoom);
	const Settings &get_settings() const { return settings; }
	const Vector<Grid> &get_grids() const { return grids; }
	const Vector<Flex> &get_flexes() const { return flexes; }

	// One line per overlay and label, for the tests: `grid <node>`, `flex <node>`, and `label <text>` per label drawn.
	Vector<String> describe() const;
	// The text of every label the last draw wrote.
	Vector<String> get_label_texts() const;
	// The flexing arrows of every flex overlay (a tick and an arrow per item that grew or shrank from its base size).
	int get_arrow_count() const;

	// The geometry of a grid or flex container of a view, read off its computed style and boxes (html_ui_layout_edit.cpp).
	static HtmlUI::LayoutGridGeometry read_grid(Object *p_view, Object *p_element);
	static HtmlUI::LayoutFlexGeometry read_flex(Object *p_element);

	HtmlUILayoutOverlay();
};

// The Layout pane of the UI main screen, as the browsers' dev tools have it: the box model with editable values, the grid overlay
// settings, and a checkbox per grid and flex container of the page that draws its overlay over the preview.
//
//   overlays_changed()                    a container was switched on or off, or a setting changed
//   reveal_requested(node: int)           the button beside a container was pressed: select it
//   box_edit(property: String, text: String)   a value of the box model was typed
class HtmlUILayoutPane : public VBoxContainer {
	GDCLASS(HtmlUILayoutPane, VBoxContainer);

public:
	struct Entry {
		int node = -1;
		String label;
		bool grid = true;
		CheckBox *check = nullptr;
	};

private:
	ScrollContainer *scroll = nullptr;
	HtmlUIBoxModel *box_model = nullptr;
	Label *box_title = nullptr;
	OptionButton *line_labels = nullptr;
	CheckBox *track_sizes = nullptr;
	CheckBox *area_names = nullptr;
	CheckBox *extend_lines = nullptr;
	Control *grid_list = nullptr;
	Control *flex_list = nullptr;
	Label *grid_empty = nullptr;
	Label *flex_empty = nullptr;

	Vector<Entry> entries;
	Vector<Label *> headings;
	HashSet<int> grid_on;
	HashSet<int> flex_on;
	bool loading = false;

	void _settings_changed();
	void _toggled(bool p_on, int p_index);
	void _reveal(int p_index);
	void _load_settings();
	void _save_settings() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static Color color_for_node(int p_node);

	HtmlUIBoxModel *get_box_model() const { return box_model; }
	// The containers of the page, in document order: [{node, label, kind: "grid" | "flex"}]. A container that was on stays on.
	void set_containers(const Array &p_containers);
	HtmlUILayoutOverlay::Settings get_settings() const;
	bool is_on(int p_node) const { return grid_on.has(p_node) || flex_on.has(p_node); }
	Vector<int> get_on_grids() const;
	Vector<int> get_on_flex() const;
	void set_on(int p_node, bool p_on);

	// What the pane lists, one line per container, for the tests: `grid|flex <node> <label> on|off`.
	Vector<String> describe_entries() const;
	// The user ticks a container's box, changes a setting, presses the button beside a container.
	bool test_toggle(int p_node, bool p_on);
	void test_set_settings(int p_line_labels, bool p_track_sizes, bool p_area_names, bool p_extend_lines);
	bool test_reveal(int p_node);

	HtmlUILayoutPane();
};
