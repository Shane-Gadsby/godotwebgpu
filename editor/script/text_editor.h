/**************************************************************************/
/*  text_editor.h                                                         */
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

#include "editor/script/script_editor_base.h"

class PopupMenu;

class TextEditor : public TextEditorBase {
	GDCLASS(TextEditor, TextEditorBase);

	static ScriptEditorBase *create_editor(const Ref<Resource> &p_resource);
	static void add_text_command_items(PopupMenu *p_menu);

	static inline EditMenus *edit_menus = nullptr;

	enum {
		EDIT_REFORMAT_CODE = BASE_ENUM_COUNT, // HTML UI: Reformat Code (task 283).
		EDIT_TOGGLE_COMMENT, // HTML UI: the language service's comment toggle and match jump (task 307), for the files that have them.
		EDIT_JUMP_TO_MATCH,
	};

protected:
	class EditMenusTEB : public EditMenus {
		GDCLASS(EditMenusTEB, EditMenus);

	public:
		virtual bool handles(ScriptEditorBase *p_seb) override { return Object::cast_to<TextEditor>(p_seb); }

		void _update_reformat_item();

		EditMenusTEB(DocumentEditorContainer *p_document_editor_container);
	};

	virtual void _validate_script() override;
	virtual bool _edit_option(int p_op) override;
	virtual void _make_context_menu(bool p_selection, bool p_foldable, const Vector2 &p_position = Vector2(0, 0), bool p_show = true) override;

public:
	virtual void apply_code() override;

	// A language service that lays out its own text files (the HTML and CSS formatter) gives the text edit a Callable, taking a
	// bool (report errors), as the meta "reformat_code". That is what Edit > Reformat Code and formatting on save run.
	bool can_reformat_code() const;
	void reformat_code(bool p_report_errors);
	// The same for the metas "toggle_comment" and "jump_to_match" (Callables without arguments).
	bool has_text_command(const StringName &p_meta) const;
	void run_text_command(const StringName &p_meta);

	virtual EditMenusBase *create_edit_menu(DocumentEditorContainer *p_document_editor_container) override { return memnew(EditMenusTEB(p_document_editor_container)); }

	static void register_editor();

	TextEditor();
};
