/**************************************************************************/
/*  html_outline.h                                                        */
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

#include "../language/lang_document.h"

#include "editor/script/script_editor_base.h"

class CodeEdit;
class HtmlCodeEditor;

// The structure of an .html or .css file in the script editor's outline panel, where a script lists its functions (task 285;
// modules/html_ui/DESIGN.md, "Structure, breadcrumbs and go to symbol"): the element tree of a page (`div#main.card`, components,
// <style> and <script>), the rules of a style sheet with their nested rules and @media, @layer, @keyframes and @font-face groups.
// It is a child of the CodeEdit, like HtmlCodeColors, and reads the HtmlCodeEditor's document (`LangDocument::get_outline()`):
// nothing is parsed again. The panel asks for rows only when the outline's shape changed, so typing inside a line costs it nothing.
class HtmlOutlineProvider : public DocumentOutlineProvider {
	GDCLASS(HtmlOutlineProvider, DocumentOutlineProvider);

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;
	int caret_entry = -1;

	// The signature of the last document's outline, which is immutable, so it is made once per document.
	mutable ObjectID signature_document;
	mutable uint32_t signature = 0;

	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _document_changed();
	void _caret_changed();
	void _update_caret();

protected:
	static void _bind_methods() {}

public:
	// Makes the provider for a CodeEdit (a no-op when it has one).
	static HtmlOutlineProvider *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlOutlineProvider *get_for(const CodeEdit *p_edit);

	// The icon of an outline item's kind, an editor theme icon name.
	static StringName get_icon_name(HtmlUI::LangOutlineKind p_kind);
	static String get_kind_name(HtmlUI::LangOutlineKind p_kind);

	virtual bool is_outline_active() const override;
	virtual String get_outline_placeholder() const override { return TTR("Filter Structure"); }
	virtual uint32_t get_outline_signature() const override;
	virtual void get_outline_rows(const String &p_filter, Vector<Row> &r_rows) const override;
	virtual int get_outline_caret_entry() const override { return caret_entry; }
	virtual void go_to_outline_entry(int p_entry) override;

	HtmlOutlineProvider();
};
