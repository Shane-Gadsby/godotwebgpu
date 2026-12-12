/**************************************************************************/
/*  text_editor.cpp                                                       */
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

#include "text_editor.h"

#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"

void TextEditor::_validate_script() {
	TextEditorBase::_validate_script();

	Ref<JSON> json_file = edited_res;
	if (json_file.is_valid()) {
		CodeEdit *te = code_editor->get_text_editor();

		te->set_line_background_color(code_editor->get_error_pos().x, Color(0, 0, 0, 0));
		code_editor->set_error("");

		if (json_file->parse(te->get_text(), true) != OK) {
			code_editor->set_error(json_file->get_error_message().replace("[", "[lb]"));
			code_editor->set_error_pos(json_file->get_error_line(), 0);
			te->set_line_background_color(code_editor->get_error_pos().x, EDITOR_GET("text_editor/theme/highlighting/mark_color"));
		}
	}
}

TextEditor::EditMenusTEB::EditMenusTEB(DocumentEditorContainer *p_document_editor_container) :
		EditMenus(p_document_editor_container) {
	edit_menu->get_popup()->add_separator();
	edit_menu->get_popup()->add_shortcut(ED_GET_SHORTCUT("script_text_editor/reformat_code"), EDIT_REFORMAT_CODE);
	add_text_command_items(edit_menu->get_popup());
	edit_menu->connect("about_to_popup", callable_mp(this, &EditMenusTEB::_update_reformat_item));
}

void TextEditor::EditMenusTEB::_update_reformat_item() {
	const TextEditor *editor = Object::cast_to<TextEditor>(_get_active_editor());
	PopupMenu *popup = edit_menu->get_popup();
	popup->set_item_disabled(popup->get_item_index(EDIT_REFORMAT_CODE), !editor || !editor->can_reformat_code());
	popup->set_item_disabled(popup->get_item_index(EDIT_TOGGLE_COMMENT), !editor || !editor->has_text_command(SNAME("toggle_comment")));
	popup->set_item_disabled(popup->get_item_index(EDIT_JUMP_TO_MATCH), !editor || !editor->has_text_command(SNAME("jump_to_match")));
}

// Toggle Comment and Jump to Matching Bracket or Tag: only what a language service gives the text edit as commands (HTML and CSS).
// The shortcuts are the ones the key handler of that service listens for, so a key never runs a command twice.
void TextEditor::add_text_command_items(PopupMenu *p_menu) {
	const auto add = [&](const String &p_shortcut, const String &p_label, int p_id) {
		if (EditorSettings::get_singleton()->has_shortcut(p_shortcut)) {
			p_menu->add_shortcut(ED_GET_SHORTCUT(p_shortcut), p_id);
		} else {
			p_menu->add_item(p_label, p_id);
		}
	};
	add("script_text_editor/toggle_comment", TTR("Toggle Comment"), EDIT_TOGGLE_COMMENT);
	add("html_ui/jump_to_matching", TTR("Jump to Matching Bracket or Tag"), EDIT_JUMP_TO_MATCH);
}

bool TextEditor::has_text_command(const StringName &p_meta) const {
	const Variant command = code_editor->get_text_editor()->get_meta(p_meta, Variant());
	return command.get_type() == Variant::CALLABLE && Callable(command).is_valid();
}

void TextEditor::run_text_command(const StringName &p_meta) {
	if (has_text_command(p_meta)) {
		Callable(code_editor->get_text_editor()->get_meta(p_meta)).call();
	}
}

void TextEditor::_make_context_menu(bool p_selection, bool p_foldable, const Vector2 &p_position, bool p_show) {
	TextEditorBase::_make_context_menu(p_selection, p_foldable, p_position, false);
	if (has_text_command(SNAME("toggle_comment"))) {
		context_menu->add_separator();
		context_menu->add_shortcut(ED_GET_SHORTCUT("script_text_editor/toggle_comment"), EDIT_TOGGLE_COMMENT);
		if (has_text_command(SNAME("jump_to_match")) && EditorSettings::get_singleton()->has_shortcut("html_ui/jump_to_matching")) {
			context_menu->add_shortcut(ED_GET_SHORTCUT("html_ui/jump_to_matching"), EDIT_JUMP_TO_MATCH);
		}
	}
	if (can_reformat_code()) {
		context_menu->add_shortcut(ED_GET_SHORTCUT("script_text_editor/reformat_code"), EDIT_REFORMAT_CODE);
	}
	if (p_show) {
		_show_context_menu(p_position);
	}
}

bool TextEditor::can_reformat_code() const {
	const Variant formatter = code_editor->get_text_editor()->get_meta(SNAME("reformat_code"), Variant());
	return formatter.get_type() == Variant::CALLABLE && Callable(formatter).is_valid();
}

void TextEditor::reformat_code(bool p_report_errors) {
	if (can_reformat_code()) {
		Callable(code_editor->get_text_editor()->get_meta(SNAME("reformat_code"))).call(p_report_errors);
	} else if (p_report_errors) {
		EditorToaster::get_singleton()->popup_str(TTR("This file has no formatter."), EditorToaster::SEVERITY_WARNING);
	}
}

bool TextEditor::_edit_option(int p_op) {
	if (p_op == EDIT_REFORMAT_CODE) {
		reformat_code(true);
		return true;
	}
	if (p_op == EDIT_TOGGLE_COMMENT) {
		run_text_command(SNAME("toggle_comment"));
		return true;
	}
	if (p_op == EDIT_JUMP_TO_MATCH) {
		run_text_command(SNAME("jump_to_match"));
		return true;
	}
	return TextEditorBase::_edit_option(p_op);
}

void TextEditor::apply_code() {
	Ref<TextFile> text_file = edited_res;
	if (text_file.is_valid()) {
		text_file->set_text(code_editor->get_text_editor()->get_text());
	}

	Ref<JSON> json_file = edited_res;
	if (json_file.is_valid()) {
		json_file->parse(code_editor->get_text_editor()->get_text(), true);
	}
	code_editor->get_text_editor()->get_syntax_highlighter()->update_cache();
}

ScriptEditorBase *TextEditor::create_editor(const Ref<Resource> &p_resource) {
	if (Object::cast_to<TextFile>(*p_resource) || Object::cast_to<JSON>(*p_resource)) {
		return memnew(TextEditor);
	}
	return nullptr;
}

void TextEditor::register_editor() {
	ScriptEditor::register_create_script_editor_function(create_editor);
}

TextEditor::TextEditor() {
	add_child(code_editor);
}
