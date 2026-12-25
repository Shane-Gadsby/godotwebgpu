/**************************************************************************/
/*  html_source_editor.h                                                  */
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

#include "editor/script/text_editor.h"

class HtmlCodeEditor;
class InputEvent;

// The HTML Source dock's editor for one file (task 404): the script editor's own text tab (TextEditor), outside a
// DocumentEditorContainer, with the HTML and CSS code editor on its CodeEdit. It brings the find and replace bar, Go to Line, zoom,
// the line commands, bookmarks, the Edit, Search and Go To menus and the text editor settings. The dock keeps one per file it has
// shown, so each file has its own undo history, caret and scroll.
class HtmlSourceEditor : public TextEditor {
	GDCLASS(HtmlSourceEditor, TextEditor);

	HtmlCodeEditor *html_editor = nullptr;

protected:
	// The script editor's context menu offers folding only for the line under the mouse; the Source view keeps all three entries.
	virtual void _make_context_menu(bool p_selection, bool p_foldable, const Vector2 &p_position = Vector2(0, 0), bool p_show = true) override;

public:
	// Whether the script editor is there to borrow from: a screen made by a unit test has no editor around it.
	static bool is_available();

	void setup(const String &p_path);
	CodeEdit *get_code_edit() const;
	HtmlCodeEditor *get_html_code_editor() const { return html_editor; }

	// The menus of the dock act on the editor of the file shown.
	void take_menus(EditMenusBase *p_menus);
	// Runs the menu entry whose shortcut a key is, for a key pressed in the code. True when one did.
	bool handle_shortcut(const Ref<InputEvent> &p_event, EditMenusBase *p_menus);
};
