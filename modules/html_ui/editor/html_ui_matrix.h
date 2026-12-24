/**************************************************************************/
/*  html_ui_matrix.h                                                      */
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

#ifdef TOOLS_ENABLED

#include "scene/gui/box_container.h"

class CheckBox;
class HFlowContainer;
class HtmlUIEditor;
class HtmlUIMatrixOverlay;
class HtmlView;
class Label;
class MenuButton;
class OptionButton;
class PopupMenu;
class ScrollContainer;

// What one cell of the preview matrix is: a size, and what differs from the page as the single preview shows it.
struct HtmlUIMatrixCase {
	enum State {
		STATE_NORMAL,
		STATE_HOVER,
		STATE_FOCUS,
		STATE_ACTIVE,
		STATE_DISABLED,
	};
	enum Cutout {
		CUTOUT_NONE,
		CUTOUT_TV, // a title-safe zone of 5% on every side
		CUTOUT_NOTCH_PORTRAIT,
		CUTOUT_NOTCH_LANDSCAPE,
	};
	enum Pseudo {
		PSEUDO_NONE,
		PSEUDO_LONG, // every string 40% longer, accented
		PSEUDO_BIDI, // right to left, with fake bidi text
	};

	String title; // empty: the size
	int width = 1280;
	int height = 720;
	int color_scheme = 0; // HtmlView::ColorScheme
	bool high_contrast = false;
	bool reduced_motion = false;
	float text_scale = 1.0f;
	String variant; // the theme variant ([data-theme="..."])
	String locale; // empty: the project's
	int pseudo = PSEUDO_NONE;
	int state = STATE_NORMAL; // forced on the selected element
	int input = -1; // HtmlInputDevice::Device, -1 the real one
	int family = 0; // HtmlInputDevice::Family
	int cutout = CUTOUT_NONE;

	Dictionary to_dictionary() const;
	static HtmlUIMatrixCase from_dictionary(const Dictionary &p_data);
	String describe() const; // what differs, in words: "dark, 200% text"
};

// The UI screen's preview matrix (task 657): the page in a grid of live HtmlViews, one per case (size, theme, language, text scale,
// state of the selected element, input device). The page is the one the single preview shows: every edit reloads every cell, and a
// click in any cell selects the element in all of them and in the editor. Only the cells on screen are live; the others are paused and
// reloaded when scrolled to.
class HtmlUIMatrix : public VBoxContainer {
	GDCLASS(HtmlUIMatrix, VBoxContainer);

public:
	static const int MAX_CELLS = 12;

private:
	struct Cell {
		HtmlUIMatrixCase setup;
		VBoxContainer *box = nullptr;
		Label *title = nullptr;
		Label *overflow_label = nullptr;
		MenuButton *menu = nullptr;
		Control *holder = nullptr;
		Control *stage = nullptr;
		HtmlView *view = nullptr;
		HtmlUIMatrixOverlay *overlay = nullptr;
		String domain;
		bool stale = true;
		bool paused = false;
		int loads = 0;
		float zoom = 1.0f;
	};

	HtmlUIEditor *editor = nullptr;
	LocalVector<Cell *> cells;
	OptionButton *preset_option = nullptr;
	OptionButton *size_option = nullptr;
	MenuButton *add_button = nullptr;
	CheckBox *overflow_check = nullptr;
	Label *hint = nullptr;
	ScrollContainer *scroll = nullptr;
	HFlowContainer *grid = nullptr;
	Vector<String> project_locales;
	bool restored = false;
	int next_domain = 0;
	int revealed_node = -1;

	void _notification(int p_what);
	Cell *_make_cell(const HtmlUIMatrixCase &p_setup);
	void _free_cell(Cell *p_cell);
	void _clear_cells();
	void _apply_setup(Cell *p_cell); // everything that is not the page's text
	void _apply_locale(Cell *p_cell);
	void _layout_cell(Cell *p_cell);
	void _reload_cell(Cell *p_cell);
	void _apply_selection(Cell *p_cell);
	void _refresh_overflow(Cell *p_cell);
	void _update_visibility();
	void _fill_cell_menu(PopupMenu *p_menu, int p_cell);
	void _cell_menu_pressed(int p_id, int p_cell);
	void _fill_add_menu();
	void _add_menu_pressed(int p_id);
	void _preset_selected(int p_index);
	void _size_selected(int p_index);
	void _overflow_toggled(bool p_on);
	int _index_of(const Cell *p_cell) const;
	void _save();
	void _restore();
	void _load_project_locales();
	Vector<HtmlUIMatrixCase> _preset(const String &p_name);

public:
	// The editor's page changed (an edit, another file): the cells reload, those on screen first and one a frame.
	void mark_stale();
	void selection_changed();
	// The matrix was switched on or off.
	void set_active(bool p_active);

	// The names of the presets, in the menu's order.
	static Vector<String> get_preset_names();
	bool apply_preset(const String &p_name);
	bool add_case(const HtmlUIMatrixCase &p_case);
	void remove_case(int p_cell);
	void set_case(int p_cell, const HtmlUIMatrixCase &p_case);
	int get_case_count() const { return cells.size(); }

	// An element of the page was clicked in a cell: the point is in that page's coordinates.
	void pick(HtmlUIMatrixOverlay *p_from, const Vector2 &p_point, bool p_menu, const Point2 &p_screen_position);
	// A double click leaves the matrix, with the single preview at that cell's size.
	void open_cell(HtmlUIMatrixOverlay *p_from);

	// For the windowed test (tests/editor_commands): every cell and what is in it; reload_all() does the pending work now.
	Array get_report() const;
	void reload_all();

	HtmlUIMatrix(HtmlUIEditor *p_editor);
	~HtmlUIMatrix();
};

// Over one cell: the selected element's box, the boxes whose text does not fit, the TV's safe zone or the phone's notch. It takes the
// mouse, so the page under it keeps the states it is forced into.
class HtmlUIMatrixOverlay : public Control {
	GDCLASS(HtmlUIMatrixOverlay, Control);

	friend class HtmlUIMatrix;

	HtmlUIMatrix *matrix = nullptr;
	HtmlView *view = nullptr;
	Vector<Rect2> selected;
	Vector<Rect2> overflows;
	int cutout = 0;
	float zoom = 1.0f;

	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	HtmlUIMatrixOverlay();
};

#endif // TOOLS_ENABLED
