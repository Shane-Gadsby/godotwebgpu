/**************************************************************************/
/*  lang_editing.h                                                        */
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

#include "../editor/source_edit.h"
#include "lang_document.h"

// Editing helpers on top of the language service (task 274): bracket and tag matching, fold ranges, comment toggling and the
// smart typing rules (closing tags, quotes, brackets, Enter). All of it is pure text in, edits out, so the unit tests drive it
// without a window; editor/html_code_editor.* applies the edits to a CodeEdit. Offsets are code points, as everywhere in language/.

namespace HtmlUI {

// ---- Matching ----

enum LangMatchKind : uint8_t {
	MATCH_NONE,
	MATCH_BRACKET, // ( ) [ ] { } of CSS and of expressions, and {{ }}
	MATCH_TAG, // the names of a start tag and its end tag
};

struct LangMatch {
	LangMatchKind kind = MATCH_NONE;
	LangRange from; // What the caret touches.
	LangRange to; // Its partner; invalid when there is none (an unmatched bracket).

	bool is_matched() const { return to.is_valid(); }
};

// What the caret at p_offset is next to: a bracket (before it, or after it) or a tag name, with the partner. The document must be
// of the text the offset belongs to.
LangMatch lang_find_match(const LangDocument &p_doc, int p_offset);

// ---- Folding ----

enum LangFoldKind : uint8_t {
	FOLD_ELEMENT,
	FOLD_BLOCK, // a CSS { } block: a rule, an at-rule, @keyframes
	FOLD_COMMENT,
};

// Whole lines, both included: folding hides start_line + 1 through end_line.
struct LangFoldRange {
	int start_line = 0;
	int end_line = 0;
	LangFoldKind kind = FOLD_ELEMENT;
};

// Every element with an end tag, CSS block and multi-line comment that spans lines, sorted by start line then widest first.
Vector<LangFoldRange> lang_fold_ranges(const LangDocument &p_doc);

// ---- Comments ----

// Toggles comments over the lines the selection touches (a caret alone is its line): `<!-- -->` in HTML, `/* */` in CSS (a .css
// file, <style>, style=""), chosen by where the first non-blank line starts. All the lines commented: uncomment them; a selection
// inside one multi-line comment: remove that comment's delimiters; otherwise comment each line. Nothing in a <script>.
Vector<SourceEdit> lang_toggle_comment(const LangDocument &p_doc, int p_selection_begin, int p_selection_end);

// Where an offset goes when edits (all against the original text) are applied. An insert exactly at the offset moves it when
// p_after_inserts is set.
int lang_map_offset(const Vector<SourceEdit> &p_edits, int p_offset, bool p_after_inserts);

// ---- Typing ----

// The result of a key, as edits against the text before it plus where the caret (or the selection) ends up in the new text.
struct LangTyped {
	bool handled = false; // false: let the editor insert the character itself (no pairing).
	Vector<SourceEdit> edits;
	int caret = -1;
	int selection_begin = -1; // >= 0: select [selection_begin, caret) afterwards (surrounding a selection).
};

// p_char typed with [p_selection_begin, p_selection_end) selected (equal: a caret), in a text p_doc was made from. p_pair is the
// user's "auto brace complete" setting: with it off, only the overtyping of a closer is handled. Handles ( [ { ) ] } " ' > / =.
LangTyped lang_type_char(const LangDocument &p_doc, int p_selection_begin, int p_selection_end, char32_t p_char, bool p_pair = true);

// Enter at p_offset. Handled (indenting one level after a start tag, and the three line form between <x> and </x>) or not.
// p_indent_unit is one level ("\t" or spaces).
LangTyped lang_enter(const LangDocument &p_doc, int p_offset, const String &p_indent_unit);

} // namespace HtmlUI
