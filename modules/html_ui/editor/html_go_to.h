/**************************************************************************/
/*  html_go_to.h                                                          */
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

#include "../language/lang_structure.h"

#include "core/object/ref_counted.h"
#include "scene/gui/dialogs.h"
#include "scene/main/node.h"

class FilterLineEdit;
class Label;
class Tree;

// Go to symbol for the project's HTML and CSS (task 285; modules/html_ui/DESIGN.md, "Structure, breadcrumbs and go to symbol"): a
// fuzzy search over the classes, ids, custom properties, keyframes, font families, components, handlers and members the project
// index knows, and over every style rule, and a jump to the declaration. Rider's Go to Symbol (Ctrl+Alt+Shift+N) is the model.
class HtmlGoToDialog : public ConfirmationDialog {
	GDCLASS(HtmlGoToDialog, ConfirmationDialog);

	static constexpr int MAX_RESULTS = 200;

	FilterLineEdit *search = nullptr;
	Tree *tree = nullptr;
	Label *status = nullptr;

public:
	enum Mode {
		MODE_SYMBOLS,
		MODE_FILES,
	};

private:
	Mode mode = MODE_SYMBOLS;
	Vector<HtmlUI::LangGotoEntry> entries; // Of the mode on show.
	Vector<HtmlUI::LangGotoEntry> symbol_entries;
	Vector<HtmlUI::LangGotoEntry> file_entries;
	uint64_t symbols_generation = UINT64_MAX;
	uint64_t files_generation = UINT64_MAX;
	Vector<int> shown; // Indices into entries, per tree item.

	void _refresh_entries();
	void _update_list();
	void _text_changed(const String &p_text);
	void _item_activated();
	void _confirmed();
	void _index_changed();
	void _sync_active_buffer();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void popup_symbols();
	void popup_files();
	Mode get_mode() const { return mode; }
	// For scripted drives and the tests.
	void set_query(const String &p_query);
	int get_shown_count() const { return shown.size(); }
	const HtmlUI::LangGotoEntry &get_shown_entry(int p_index) const { return entries[shown[p_index]]; }
	Dictionary get_shown(int p_index) const; // display, kind, file, line, column: for scripted drives.
	int get_entry_count() const { return entries.size(); }
	Tree *get_tree_control() const { return tree; }
	String get_status() const;
	void select_shown(int p_index);
	void confirm();

	HtmlGoToDialog();
};

class HtmlGoTo {
public:
	// Shortcut, command palette entry and the dialog, once, when the editor starts.
	static void register_with_editor();
	static HtmlGoToDialog *get_dialog(bool p_create);
	static void show_symbols();
	static void show_files();
	// Opens a file at a place in the script editor, selecting p_length characters there (0: only the caret).
	static void open_place(const String &p_file, int p_line, int p_column, int p_length);
};
