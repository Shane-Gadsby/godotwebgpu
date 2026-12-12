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
	MATCH_QUOTE, // the two quotes of a string or of an attribute value
};

struct LangMatch {
	LangMatchKind kind = MATCH_NONE;
	LangRange from; // What the caret touches.
	LangRange to; // Its partner; invalid when there is none (an unmatched bracket).

	bool is_matched() const { return to.is_valid(); }
};

// What the caret at p_offset is next to: a bracket (before it, or after it), a quote of a string or of an attribute value, or a tag
// name, with the partner (an unterminated string has none). The document must be of the text the offset belongs to.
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

// The ranges of a document that is one or more edits behind the text, in the text's own lines. p_line_map says which line of the
// document each line of the text shows (-1: a line typed since), as HtmlCodeEditor::get_document_line() does; an empty map is the
// same lines. A range is kept while both its first and its last line are still there in order, so a line typed above shifts it and
// a line typed inside it makes it longer; one that lost an end is dropped (the new analysis brings it back). A line split in two shows
// its document line twice: p_blank_lines (a flag per line of the text, may be empty) says which of the two is the empty one, so the
// range stays on the one that has the code.
Vector<LangFoldRange> lang_shift_fold_ranges(const Vector<LangFoldRange> &p_ranges, const Vector<int> &p_line_map, const Vector<bool> &p_blank_lines = Vector<bool>());

// ---- Comments ----

// Toggles comments over the lines the selection touches (a caret alone is its line): `<!-- -->` in HTML, `/* */` in CSS (a .css
// file, <style>, style=""), chosen by where the first non-blank line starts. All the lines commented: uncomment them; a selection
// inside one multi-line comment: remove that comment's delimiters; otherwise comment each line. Nothing in a <script>.
// Comments do not nest, so a comment already inside a line being commented keeps its close from ending the new one early: its
// `*/` is written `*\/` (`-->` is `--&gt;`) and written back when the line is uncommented. A multi-line comment that the selection
// enters or leaves in the middle is left as it is: only the code on the lines around it is commented, and a comment of several
// lines the selection holds whole is taken off as one.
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

// ---- Tag pairs ----

// A character a tag name is made of.
bool lang_is_tag_name_char(char32_t p_char);

// p_replacement typed over [p_selection_begin, p_selection_end) (a deletion when it is empty) inside the name of a start tag or of
// its end tag: handled, with the same name given to the other tag of the pair, as one set of edits. Not handled when the range is not
// inside a name, the element has no end tag, the replacement holds anything but name characters, or the name would be empty.
LangTyped lang_replace_in_tag_name(const LangDocument &p_doc, int p_selection_begin, int p_selection_end, const String &p_replacement);

// Enter at p_offset. Handled (indenting one level after a start tag, and the three line form between <x> and </x>) or not.
// p_indent_unit is one level ("\t" or spaces).
LangTyped lang_enter(const LangDocument &p_doc, int p_offset, const String &p_indent_unit);

} // namespace HtmlUI
