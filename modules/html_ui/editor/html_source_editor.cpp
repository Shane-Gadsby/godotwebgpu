/**************************************************************************/
/*  html_source_editor.cpp                                                */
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

#include "html_source_editor.h"

#include "html_code_editor.h"

#include "core/input/input_event.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/resources/text_file.h"

bool HtmlSourceEditor::is_available() {
	return EditorSettings::get_singleton() && ScriptEditor::get_singleton();
}

void HtmlSourceEditor::setup(const String &p_path) {
	// The script editor's text tab is made for a resource. The Source view reads and writes its files itself, so this one only stands in.
	Ref<TextFile> stand_in;
	stand_in.instantiate();
	set_edited_resource(stand_in);

	html_editor = HtmlCodeEditor::attach(get_code_edit(), p_path, false);
	// The only highlighter the preview can follow: with plain text the HTML and CSS editor is off, so it is not offered.
	highlighters.clear();
	Ref<HtmlCodeHighlighter> highlighter;
	highlighter.instantiate();
	add_syntax_highlighter(highlighter);
	set_syntax_highlighter(highlighter);
	enable_editor();
}

void HtmlSourceEditor::_make_context_menu(bool p_selection, bool p_foldable, const Vector2 &p_position, bool p_show) {
	TextEditor::_make_context_menu(p_selection, p_foldable, p_position, false);
	context_menu->add_separator();
	if (!p_foldable) {
		context_menu->add_shortcut(ED_GET_SHORTCUT("script_text_editor/toggle_fold_line"), EDIT_TOGGLE_FOLD_LINE);
		context_menu->set_item_disabled(-1, true);
	}
	context_menu->add_shortcut(ED_GET_SHORTCUT("script_text_editor/fold_all_lines"), EDIT_FOLD_ALL_LINES);
	context_menu->add_shortcut(ED_GET_SHORTCUT("script_text_editor/unfold_all_lines"), EDIT_UNFOLD_ALL_LINES);
	if (p_show) {
		_show_context_menu(p_position);
	}
}

CodeEdit *HtmlSourceEditor::get_code_edit() const {
	return code_editor->get_text_editor();
}

void HtmlSourceEditor::take_menus(EditMenusBase *p_menus) {
	p_menus->set_standalone_editor(get_instance_id());
	// A MenuButton answers its shortcuts from anywhere in the window while it shows: a Ctrl+Z on the page would undo the Source view's
	// text. handle_shortcut() runs them for the keys pressed in the code, and only those.
	for (int i = 0; i < p_menus->get_child_count(); i++) {
		MenuButton *button = Object::cast_to<MenuButton>(p_menus->get_child(i));
		if (button) {
			button->set_disable_shortcuts(true);
		}
	}
}

bool HtmlSourceEditor::handle_shortcut(const Ref<InputEvent> &p_event, EditMenusBase *p_menus) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || !p_menus) {
		return false;
	}
	// The CodeEdit's own keys are its own (the HTML and CSS editor handles a paste into a tag name, which the menu entry would skip).
	for (const char *action : { "ui_undo", "ui_redo", "ui_cut", "ui_copy", "ui_paste", "ui_text_select_all" }) {
		if (key->is_action(action, true)) {
			return false;
		}
	}
	return p_menus->activate_shortcut(p_event);
}
