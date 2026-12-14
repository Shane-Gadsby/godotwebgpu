/**************************************************************************/
/*  lang_text.cpp                                                         */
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

#include "lang_text.h"

namespace HtmlUI {

LineIndex::LineIndex(const String &p_text) {
	length = p_text.length();
	starts.push_back(0);
	for (int i = 0; i < length; i++) {
		const char32_t c = p_text[i];
		if (c == '\n') {
			starts.push_back(i + 1);
		} else if (c == '\r') {
			if (i + 1 < length && p_text[i + 1] == '\n') {
				i++;
			}
			starts.push_back(i + 1);
		}
	}
}

int LineIndex::get_line_start(int p_line) const {
	if (starts.is_empty()) {
		return 0;
	}
	return starts[CLAMP(p_line, 0, starts.size() - 1)];
}

int LineIndex::get_line_end(int p_line, const String &p_text) const {
	if (starts.is_empty()) {
		return 0;
	}
	p_line = CLAMP(p_line, 0, starts.size() - 1);
	int end = p_line + 1 < starts.size() ? starts[p_line + 1] : length;
	while (end > starts[p_line] && (p_text[end - 1] == '\n' || p_text[end - 1] == '\r')) {
		end--;
	}
	return end;
}

LangPosition LineIndex::position_at(int p_offset) const {
	p_offset = CLAMP(p_offset, 0, length);
	int lo = 0;
	int hi = starts.size() - 1;
	while (lo < hi) {
		const int mid = (lo + hi + 1) / 2;
		if (starts[mid] <= p_offset) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	return LangPosition{ lo, p_offset - starts[lo] };
}

int LineIndex::offset_at(const LangPosition &p_position, const String &p_text) const {
	if (starts.is_empty()) {
		return 0;
	}
	if (p_position.line >= starts.size()) {
		return length;
	}
	const int line = MAX(0, p_position.line);
	return MIN(starts[line] + MAX(0, p_position.column), get_line_end(line, p_text));
}

int LineIndex::utf16_column(const String &p_text, int p_line_start, int p_offset) {
	int column = 0;
	for (int i = p_line_start; i < p_offset && i < p_text.length(); i++) {
		column += p_text[i] > 0xFFFF ? 2 : 1;
	}
	return column;
}

int LineIndex::offset_from_utf16(const String &p_text, int p_line, int p_utf16_column) const {
	if (p_line >= starts.size()) {
		return length;
	}
	const int start = get_line_start(p_line);
	const int end = get_line_end(p_line, p_text);
	int column = 0;
	int i = start;
	while (i < end && column < p_utf16_column) {
		column += p_text[i] > 0xFFFF ? 2 : 1;
		i++;
	}
	return i;
}

} // namespace HtmlUI
