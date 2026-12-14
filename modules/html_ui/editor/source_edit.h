/**************************************************************************/
/*  source_edit.h                                                         */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Text edits and the line/indentation helpers the source patchers share. Engine-independent (no scene or editor
// types), so the unit tests drive it directly. Positions are indices into the String (code points), the same
// unit as the SourceSpan values the parsers record.

namespace HtmlUI {

struct SourceEdit {
	int begin = 0; // Replaces [begin, end) of the original text with `replacement`; begin == end inserts.
	int end = 0;
	String replacement;

	SourceEdit() {}
	SourceEdit(int p_begin, int p_end, const String &p_replacement) :
			begin(p_begin), end(p_end), replacement(p_replacement) {}
};

namespace SourceText {

// Applies edits that all refer to the ORIGINAL text. They may be given in any order; edits at the same position keep
// their given order. Overlapping or out-of-range edits fail (an error is printed and the source is returned
// unchanged).
String apply_edits(const String &p_source, const Vector<SourceEdit> &p_edits);
// The edits that undo `p_edits` when applied to apply_edits(p_source, p_edits).
Vector<SourceEdit> invert_edits(const String &p_source, const Vector<SourceEdit> &p_edits);
Vector<SourceEdit> offset_edits(const Vector<SourceEdit> &p_edits, int p_delta);
void append_edits(Vector<SourceEdit> &r_to, const Vector<SourceEdit> &p_from);

// "\r\n" when the first line break of the text is one, else "\n".
String detect_eol(const String &p_source);
// Indentation unit: the whitespace of the first indented line ("\t", "  ", "    "), "\t" when there is none.
String detect_indent_unit(const String &p_source);

bool is_space(char32_t p_c); // HTML/CSS whitespace: space, tab, \n, \r, \f.
int line_start(const String &p_source, int p_pos); // Index of the first character of the line holding p_pos.
int line_content_end(const String &p_source, int p_pos); // Index of the line break that ends p_pos's line (or the length).
int next_line_start(const String &p_source, int p_pos); // First character after the line break ending p_pos's line.
String line_indent(const String &p_source, int p_pos); // Leading whitespace of the line holding p_pos.
bool only_space_before_on_line(const String &p_source, int p_pos);
bool only_space_after_on_line(const String &p_source, int p_pos); // And a line break or the end follows.
// [p_begin, p_end) shrunk so it neither starts nor ends with whitespace.
void trim_range(const String &p_source, int &r_begin, int &r_end);
// Re-indents a multi-line snippet: strips p_old_indent from the start of every line after the first (where present) and
// prefixes p_new_indent.
String reindent_following_lines(const String &p_text, const String &p_old_indent, const String &p_new_indent);

} // namespace SourceText

} // namespace HtmlUI
