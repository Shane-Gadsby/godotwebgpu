/**************************************************************************/
/*  html_code_navigation.h                                                */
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

#include "scene/main/node.h"

class CodeEdit;
class HtmlCodeEditor;
class InputEvent;
class PopupMenu;

// Go to declaration, find usages and rename in the code editor of an .html or .css text (task 281; modules/html_ui/DESIGN.md,
// "Navigation"). A child of the HtmlCodeEditor's CodeEdit, like HtmlCodeColors. It owns the keys (Ctrl+B and Ctrl+click go to the
// declaration, Alt+F7 lists the usages, Shift+F6 and F2 rename), the underline under a name while Ctrl is held over one that has
// somewhere to go, and the chooser of several declarations; what it finds and shows is language/lang_navigation.* and
// editor/html_navigation.*.
class HtmlCodeNavigation : public Node {
	GDCLASS(HtmlCodeNavigation, Node);

	HtmlCodeEditor *owner = nullptr; // Null for a script's or scene's text edit (task 315): see attach_script().
	CodeEdit *edit = nullptr;
	String script_path; // Without an owner: the file of the text edit.
	String script_text;
	Ref<HtmlUI::LangDocument> script_document; // The text analysed, made again only when it changed.
	PopupMenu *chooser = nullptr;
	Vector<HtmlUI::LangPlace> chooser_places;

	// The name under the pointer while Ctrl is held, as columns of a line.
	bool hover_active = false;
	int hover_line = -1;
	int hover_begin = 0;
	int hover_end = 0;

	static void _script_editor_changed(const Variant &p_script);
	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _set_commands(bool p_on);
	bool _is_ready() const;
	String _path() const;
	Ref<HtmlUI::LangDocument> _get_script_document();
	bool _rename_tag_pair(int p_line, int p_column);
	// What the menus run (the metas of the text edit): the same commands, saying so when there is no name at the caret.
	void _menu_go_to_declaration();
	void _menu_find_usages();
	void _menu_rename();
	void _no_name_here();
	void _gui_input(const Ref<InputEvent> &p_event);
	void _draw_overlay();
	bool _handle_key(const Ref<class InputEventKey> &p_key);
	bool _resolve_target(int p_line, int p_column, HtmlUI::LangTarget &r_target, bool p_current);
	void _set_hover(bool p_active, int p_line = -1, int p_begin = 0, int p_end = 0);
	void _update_hover(const Point2 &p_position);
	void _open(const HtmlUI::LangPlace &p_place);
	void _show_chooser(const Vector<HtmlUI::LangPlace> &p_places, int p_line, int p_column);
	void _chooser_pressed(int p_index);
	Rect2 _char_rect(int p_line, int p_column) const;
	void _publish_buffer();

protected:
	static void _bind_methods();

public:
	static HtmlCodeNavigation *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlCodeNavigation *get_for(const CodeEdit *p_edit);
	// The navigation of a script's or a scene's text edit (.gd, .gdb, .tscn, .tres): the names its strings hold (query_selector(".card"))
	// and the functions and variables a page names. Nothing is taken from the script editor's own keys unless there is such a name at
	// the caret. Called again with the same edit it only updates the path.
	static HtmlCodeNavigation *attach_script(CodeEdit *p_edit, const String &p_path);
	// Attaches to every script and scene text the script editor shows (it tells when its current editor changes). Once at start-up.
	static void watch_script_editors();
	// Registers the shortcuts, once when the editor starts.
	static void register_shortcuts();

	// The commands the keys run, at the caret (line and column -1) or at a position. They return whether there was a name there.
	bool go_to_declaration(int p_line = -1, int p_column = -1);
	bool find_usages(int p_line = -1, int p_column = -1);
	bool rename(int p_line = -1, int p_column = -1);

	// For scripts that drive the editor (the windowed test and the looks of the task).
	String get_file_path() const;
	bool is_hover_active() const { return hover_active; }
	String get_hover_text() const;
	Rect2 get_hover_rect() const;
	PopupMenu *get_chooser() const { return chooser; }
	bool is_choosing() const;
	int get_chooser_count() const { return chooser_places.size(); }
	void choose(int p_index) { _chooser_pressed(p_index); }
	void update_hover_at(const Point2 &p_position) { _update_hover(p_position); }

	HtmlCodeNavigation();
};
