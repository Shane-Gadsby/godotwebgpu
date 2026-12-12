/**************************************************************************/
/*  html_navigation.h                                                     */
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

#include "../language/lang_navigation.h"
#include "../language/lang_problems.h"

#include "core/templates/hash_map.h"
#include "editor/docks/editor_dock.h"
#include "scene/gui/dialogs.h"

class Button;
class CodeEdit;
class Label;
class LineEdit;
class Tree;
class TreeItem;

// What go to declaration, find usages and rename do in the editor (task 281; modules/html_ui/DESIGN.md, "Navigation"): the steps
// around language/lang_navigation.* that need the editor (the unsaved buffers, opening a file at a place, the results panel and the
// rename dialog). HtmlCodeNavigation turns a caret or a click into these calls.
class HtmlNavigation {
public:
	// Puts the editor's unsaved .html/.css/.gd/.tscn buffers into the language service, so a result never reads a stale file.
	static void sync_buffers();
	static Ref<HtmlUI::ProjectIndexSnapshot> get_snapshot();

	// Opens a file at a place and selects the name (a file is opened at the top; a scene is opened as a scene).
	static void open_place(const HtmlUI::LangPlace &p_place);
	static void notify(const String &p_message, bool p_warning = false);

	// Every declaration and use of what a target names (for a path, every file that names the file).
	static Vector<HtmlUI::LangPlace> collect_usages(const HtmlUI::ProjectIndexSnapshot &p_snapshot, const HtmlUI::LangTarget &p_target);
	static String describe_target(const HtmlUI::LangTarget &p_target);
	static String describe_name(HtmlUI::LangSymbolKind p_kind, const String &p_name);

	static class HtmlUsagesPanel *get_usages_panel(bool p_create);
	static class HtmlRenameDialog *get_rename_dialog(bool p_create);
	static void show_usages(const HtmlUI::LangTarget &p_target);
	static void start_rename(const HtmlUI::LangTarget &p_target);
	// An element that is not a component: its start tag and its end tag are renamed as one.
	static void start_tag_pair_rename(const String &p_path, const HtmlUI::LangTagPair &p_pair);

	// The edits of a quick fix that writes to other files (a method in a script, a rule in a style sheet): each file is checked to hold
	// the text the index has, then written (an open buffer takes it as one undo step). The first file is opened at the new text.
	static bool apply_file_edits(const Vector<HtmlUI::LangFileEdit> &p_edits, String &r_report);

	// Writes the checked sites of a plan, one file at a time (an unsaved buffer takes its edits as one undo step; any other file is
	// written and the editor told). All the files are checked first: nothing is written when one has changed since the plan was made.
	static bool apply_rename(const HtmlUI::LangRenamePlan &p_plan, const Vector<bool> &p_included, String &r_report);
};

// The usages of a name, grouped by file, in the editor's bottom panels beside Find in Files. A click opens the place.
class HtmlUsagesPanel : public EditorDock {
	GDCLASS(HtmlUsagesPanel, EditorDock);

	Label *heading_label = nullptr;
	Label *count_label = nullptr;
	Button *rename_button = nullptr;
	Button *refresh_button = nullptr;
	Tree *tree = nullptr;

	HtmlUI::LangTarget target;
	Vector<HtmlUI::LangPlace> places;
	Color accent_color;
	Color declaration_color;
	Color font_color;

	void _fill();
	void _selected();
	void _rename_pressed();
	void _refresh_pressed();
	void _draw_row(Object *p_item, const Rect2 &p_rect);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void show_target(const HtmlUI::LangTarget &p_target, const Vector<HtmlUI::LangPlace> &p_places);
	const HtmlUI::LangTarget &get_target() const { return target; }
	int get_place_count() const { return places.size(); }
	Tree *get_tree_control() const { return tree; }
	String get_heading() const;
	String get_count_text() const;
	void select_place(int p_index); // For scripted drives: the same as a click on the row.

	HtmlUsagesPanel();
};

// Rename with a preview: the new name, every change grouped by file with the line before and after, a check box on each, and the
// reason when the name is refused.
class HtmlRenameDialog : public ConfirmationDialog {
	GDCLASS(HtmlRenameDialog, ConfirmationDialog);

	Label *summary_label = nullptr;
	LineEdit *name_edit = nullptr;
	Label *error_label = nullptr;
	Tree *tree = nullptr;
	HtmlUI::LangSymbolKind kind = HtmlUI::SYMBOL_CLASS;
	String old_name;
	HtmlUI::LangRenamePlan plan;
	bool pair_mode = false; // A tag pair: the plan comes from the document and the pair, not from a name in the project.
	String pair_path;
	HtmlUI::LangTagPair pair;
	Vector<TreeItem *> site_items; // Per plan site.
	bool filling = false;
	Color removed_color;
	Color added_color;
	Color font_color;

	void _replan();
	void _name_changed(const String &p_text);
	void _item_edited();
	void _update_buttons();
	Vector<bool> _included() const;
	void _confirmed();
	void _draw_row(Object *p_item, const Rect2 &p_rect);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void popup_for(HtmlUI::LangSymbolKind p_kind, const String &p_name);
	void popup_for_tag_pair(const String &p_path, const HtmlUI::LangTagPair &p_pair);
	const HtmlUI::LangRenamePlan &get_plan() const { return plan; }
	void set_new_name(const String &p_name); // For scripted drives.
	String get_new_name() const;
	String get_error() const;
	int get_site_count() const { return plan.sites.size(); }
	int get_checked_count() const;
	Tree *get_tree_control() const { return tree; }
	String get_summary() const;
	void confirm(); // For scripted drives: the same as pressing Rename.

	HtmlRenameDialog();
};
