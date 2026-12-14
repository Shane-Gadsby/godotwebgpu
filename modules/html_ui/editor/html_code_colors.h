/**************************************************************************/
/*  html_code_colors.h                                                    */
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

#include "../language/lang_colors.h"
#include "../style/stylesheet_variables.h"

#include "scene/gui/named_color_source.h"
#include "scene/main/node.h"

class CodeEdit;
class ColorPicker;
class HtmlCodeEditor;
class PopupPanel;

// Colours in the code of an .html or .css text (task 276; modules/html_ui/DESIGN.md, "Colours in the code"): a swatch at the end of
// each line for every colour value on it, a swatch in a gutter for the first, an underline under a text colour that is too close to
// its background, and a colour picker that writes the picked colour back in the notation it replaces. A child of the HtmlCodeEditor
// of a CodeEdit; it reads the editor's document (never analyses again) and listens for `document_changed`.
//
// The swatches are at the end of the line because a TextEdit cannot make room inside a line. A colour that is a var() shows what
// the cascade says the variable is (the project's variables from EditorStylesheetColors, the document's own as the language
// service saw them, and `--theme-*` from the project theme), and picking from it writes a plain colour, or `var(--name)` when a
// variable of the picker's "Stylesheet variables" section is chosen.
class HtmlCodeColors : public Node {
	GDCLASS(HtmlCodeColors, Node);

	struct Hit {
		Rect2 rect;
		int span = -1;
	};

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;
	int gutter = -1;

	// What the swatches are made from: the document, the variables it sees, and the colours found.
	Ref<HtmlUI::LangDocument> document;
	HtmlUI::StylesheetVariableIndex index;
	String index_signature;
	uint64_t project_generation = 1;
	Vector<HtmlUI::LangColorSpan> spans;
	Vector<int> span_lines; // 0-based line and column of each span's start, in the document's text.
	Vector<int> span_columns;
	Vector<HtmlUI::LangDiagnostic> problems;
	Vector<int> problem_lines;
	Vector<int> problem_columns;
	// The style sheets the page links, as the project index had them when the contrast was last worked out: the warnings are made again
	// when one of them is analysed anew (a linked sheet edited or saved).
	Vector<Ref<HtmlUI::LangDocument>> linked_documents;
	Vector<String> linked_paths;
	String hover_tooltip; // What this class put in the CodeEdit's tooltip, so it only ever clears its own.

	// Where the swatches were drawn last, for the clicks.
	Vector<Hit> hits;

	// The picker and the colour it is editing.
	PopupPanel *popup = nullptr;
	ColorPicker *picker = nullptr;
	bool picking = false;
	bool pick_setting_up = false;
	int pick_line = 0;
	int pick_column = 0;
	String pick_original; // The colour as it was written when the picker opened: the notation to write back in.
	String pick_current; // What is written there now.
	String pick_variable; // A variable of the picker's list was chosen.
	// A pick on a var() swatch writes into the variable's declaration (task 310), the way a design token is meant to be changed; the
	// swatch's own var() stays. Shift+click (or a variable chosen in the picker's list) replaces the use instead.
	struct PickTarget {
		bool valid = false;
		bool own = false; // The declaration is in this editor's text.
		String file;
		String name; // The variable, "--brand".
		int offset = 0; // Of the value in the file, in code points.
		int line = 0; // ... and where that is in this editor, when it is its own.
		int column = 0;
		String original; // The value as the picker opened on it: the notation to write in.
		String current; // What is written there now.
	};
	PickTarget pick_target;
	bool _find_pick_target(const HtmlUI::LangColorSpan &p_span, PickTarget &r_target) const;
	void _write_variable(const Color &p_color);

	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _document_changed();
	void _project_variables_changed();
	void _index_changed();
	void _rebuild();
	void _rebuild_later();
	uint64_t rebuild_usec = 0; // What the last rebuild took.
	bool rebuild_pending = false;
	void _rebuild_index(const Ref<HtmlUI::LangDocument> &p_document);
	void _update_gutter();
	bool _span_is_shown(int p_span) const;
	int _first_span_of_line(int p_line) const;
	Rect2 _char_rect(int p_line, int p_column) const;
	void _layout_swatches();
	void _draw_overlay();
	void _draw_gutter(int p_line, int p_gutter, const Rect2 &p_region);
	void _draw_swatch(const Rect2 &p_rect, const Color &p_color, bool p_warning);
	void _gui_input(const Ref<InputEvent> &p_event);
	void _gutter_clicked(int p_line, int p_gutter);
	void _ensure_popup();
	void _popup_hidden();
	void _color_named_picked(const String &p_name, const Ref<NamedColorSource> &p_source, const Dictionary &p_entry);
	void _color_changed(const Color &p_color);
	int _get_color_count() const;
	String _get_color_text(int p_span) const;
	bool _open_picker_bind(int p_span);
	String _tooltip_for_span(int p_span) const;
	// Where a pick on this var() writes, for the tooltip: "--brand in theme.css, line 3"; empty when it writes over the use.
	String _declaration_for_span(int p_span) const;
	int _problem_for_span(int p_span) const;

	friend class HtmlCodeEditor;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Makes the colours of a CodeEdit's editor (a no-op when it has them).
	static HtmlCodeColors *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlCodeColors *get_for(const CodeEdit *p_edit);

	// The colours the document has and the contrast problems among them, as last found.
	const Vector<HtmlUI::LangColorSpan> &get_colors() const { return spans; }
	const Vector<HtmlUI::LangDiagnostic> &get_contrast_problems() const { return problems; }
	// The tooltip this class has put on the CodeEdit (a swatch's colour, a contrast problem), "" when none: the hover documentation stands aside for it.
	const String &get_hover_tooltip() const { return hover_tooltip; }
	// The colour at the caret position of the text (0-based line and column), -1 for none.
	int find_color_at(int p_line, int p_column) const;
	// The swatch rectangles of the last frame in the CodeEdit's coordinates (inline swatches, then the gutter ones), for tests and the looks.
	Rect2 get_swatch_rect(int p_span) const;
	Rect2 get_gutter_swatch_rect(int p_line) const;

	// Opens the picker on a colour (what a click on its swatch does): p_anchor is where the popup goes, in the CodeEdit's coordinates.
	// A var() colour edits the variable's declaration unless p_replace_use (Shift+click): then the var() itself is replaced.
	bool open_picker(int p_span, const Rect2 &p_anchor = Rect2(), bool p_replace_use = false);
	bool is_picking() const { return picking; }
	// What the picker does when a colour is chosen in it; p_variable is a variable of its list (or empty).
	void apply_picked_color(const Color &p_color, const String &p_variable = String());
	void close_picker();
	ColorPicker *get_picker() const { return picker; }

	HtmlCodeColors();
};
