/**************************************************************************/
/*  html_ui_tokens_pane.h                                                 */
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

#include "design_tokens.h"

#include "core/variant/dictionary.h"
#include "scene/gui/box_container.h"

class ColorPickerButton;
class GridContainer;
class Label;

// The Tokens tab of the UI main screen (task 649): the design-token sheet as a form, like the Theme editor. The custom properties that :root and
// the theme variants of the page's sheets declare (editor/design_tokens.h), grouped as colours, sizes and numbers, fonts and other, each with a
// colour picker, a number field with its unit, or a text field. The pane writes nothing itself: an edit says
//
//   token_edited(file, selector, name, value)
//
// and the screen patches that one value into the file (one undo step), which redraws the page. set_sheets() after a reload keeps the controls
// that are there when only values changed, so a field that is being typed in is not rebuilt under the user.
class HtmlUITokensPane : public VBoxContainer {
	GDCLASS(HtmlUITokensPane, VBoxContainer);

public:
	struct Sheet {
		String file;
		String text;
	};

private:
	struct Row {
		String file;
		HtmlUI::DesignToken token;
		Control *editor = nullptr; // A ColorPickerButton, a SpinBox or a LineEdit.
	};

	Label *summary = nullptr;
	VBoxContainer *list = nullptr;
	Vector<Row> rows;
	String structure; // What the controls were built for: file, selector, name and kind of every token.
	bool updating = false;

	void _build(const Vector<Sheet> &p_sheets, const Vector<Vector<HtmlUI::DesignToken>> &p_tokens);
	void _import_pressed();
	void _edited(int p_row, const String &p_value);
	void _color_changed(const Color &p_color, int p_row);
	void _number_changed(double p_value, int p_row);
	void _text_submitted(const String &p_text, int p_row);
	void _text_focus_exited(int p_row);

protected:
	static void _bind_methods();

public:
	void set_sheets(const Vector<Sheet> &p_sheets);
	int get_token_count() const { return rows.size(); }
	// The tokens as the pane shows them (name, kind, selector, file, value, editor class), for the windowed test.
	Array describe() const;
	// What the user does with the editor of a token: a picker changing colour, a number typed, a text submitted.
	bool test_edit(const String &p_selector, const String &p_name, const Variant &p_value);

	HtmlUITokensPane();
};
