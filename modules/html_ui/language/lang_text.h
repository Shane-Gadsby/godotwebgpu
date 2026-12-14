/**************************************************************************/
/*  lang_text.h                                                           */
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

#include "lang_types.h"

namespace HtmlUI {

// Lines of a text and offsets, columns in code points (what the engine's SourceSpan counts). A lone "\n", "\r\n" and a lone "\r"
// each end a line; the line terminator belongs to the line it ends. The LSP counts columns in UTF-16 units: utf16_column() and
// offset_from_utf16() convert, which differs only for characters outside the basic multilingual plane (emoji).
class LineIndex {
	Vector<int> starts; // Offset of each line's first character.
	int length = 0;

public:
	LineIndex() {}
	explicit LineIndex(const String &p_text);

	int get_line_count() const { return starts.size(); }
	int get_length() const { return length; }
	// Offset of the first character of a line (clamped to the text).
	int get_line_start(int p_line) const;
	// Offset one past the last character of the line without its terminator.
	int get_line_end(int p_line, const String &p_text) const;
	LangPosition position_at(int p_offset) const;
	// Clamps: a column past the end of the line is the end of the line, a line past the end is the end of the text.
	int offset_at(const LangPosition &p_position, const String &p_text) const;
	int offset_at(int p_line, int p_column, const String &p_text) const { return offset_at(LangPosition{ p_line, p_column }, p_text); }

	static int utf16_column(const String &p_text, int p_line_start, int p_offset);
	int offset_from_utf16(const String &p_text, int p_line, int p_utf16_column) const;
};

// Small helpers the passes share.
bool lang_is_space(char32_t p_c);
// p_begin and p_end moved in past the white space at either end.
LangRange lang_trim_range(const String &p_text, int p_begin, int p_end);

} // namespace HtmlUI
