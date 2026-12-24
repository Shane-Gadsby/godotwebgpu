/**************************************************************************/
/*  tokens_import_dialog.h                                                */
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

#include "tokens_import.h"

#include "scene/gui/dialogs.h"

class CheckBox;
class EditorFileDialog;
class LineEdit;
class TextEdit;

// Project > Tools > Import Design Tokens..., the Tokens tab's button and the command palette (task 659): token files into a style sheet,
// with what would change listed before anything is written. The files, the sheet and the selector are remembered for the project, so
// bringing in a new export is opening the dialog and pressing Import. With the UI screen there, the write is one undo step.
class HtmlUITokensImportDialog : public ConfirmationDialog {
	GDCLASS(HtmlUITokensImportDialog, ConfirmationDialog);

	LineEdit *files = nullptr;
	LineEdit *sheet = nullptr;
	LineEdit *selector = nullptr;
	CheckBox *numbers = nullptr;
	TextEdit *preview = nullptr;
	EditorFileDialog *files_dialog = nullptr;
	EditorFileDialog *sheet_dialog = nullptr;

	HtmlUI::TokenImportResult result;
	bool selector_typed = false;

	PackedStringArray _file_list() const;
	Vector<HtmlUI::TokenImportSource> _read_sources(String *r_error) const;
	String _sheet_text() const;
	void _files_chosen(const PackedStringArray &p_files);
	void _sheet_chosen(const String &p_file);
	void _selector_edited(const String &p_text);
	void _refresh();
	void _browse_files();
	void _browse_sheet();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void ok_pressed() override;

public:
	// The dialog, made, filled with what was used last and shown.
	static void show_dialog();

	// For the windowed test: what choosing in the dialog does, what it lists, and pressing Import.
	void test_choose(const PackedStringArray &p_files, const String &p_sheet);
	String test_preview() const;
	void test_import() { ok_pressed(); }

	HtmlUITokensImportDialog();
};
