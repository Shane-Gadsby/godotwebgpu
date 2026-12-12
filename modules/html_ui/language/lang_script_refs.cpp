/**************************************************************************/
/*  lang_script_refs.cpp                                                  */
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


#include "lang_script_refs.h"

namespace HtmlUI {

namespace {

bool is_ident_start(char32_t p_char) {
	return (p_char >= 'a' && p_char <= 'z') || (p_char >= 'A' && p_char <= 'Z') || p_char == '_' || p_char > 127;
}

bool is_ident_char(char32_t p_char) {
	return is_ident_start(p_char) || (p_char >= '0' && p_char <= '9');
}

} // namespace

Vector<LangRange> lang_find_script_name_uses(const String &p_text, const String &p_name) {
	Vector<LangRange> out;
	const int n = p_text.length();
	const int name_length = p_name.length();
	if (name_length == 0 || n < name_length) {
		return out;
	}
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '#') {
			while (i < n && p_text[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			// A string: triple quoted runs to the next triple, the others to the closing quote or the end of the line.
			const bool triple = i + 2 < n && p_text[i + 1] == c && p_text[i + 2] == c;
			const bool raw = i > 0 && p_text[i - 1] == 'r';
			i += triple ? 3 : 1;
			while (i < n) {
				if (p_text[i] == '\\' && !raw) {
					i += 2;
					continue;
				}
				if (p_text[i] == c && (!triple || (i + 2 < n && p_text[i + 1] == c && p_text[i + 2] == c))) {
					i += triple ? 3 : 1;
					break;
				}
				if (!triple && p_text[i] == '\n') {
					break;
				}
				i++;
			}
			continue;
		}
		if (c == '$' || (c == '%' && i + 1 < n && is_ident_start(p_text[i + 1]) && (i == 0 || !(is_ident_char(p_text[i - 1]) || p_text[i - 1] == ')' || p_text[i - 1] == ']' || p_text[i - 1] == ' ')))) {
			// A node path: letters, digits, `_`, `/` and `%`.
			i++;
			while (i < n && (is_ident_char(p_text[i]) || p_text[i] == '/' || p_text[i] == '%')) {
				i++;
			}
			continue;
		}
		if (!is_ident_start(c)) {
			i++;
			continue;
		}
		const int begin = i;
		while (i < n && is_ident_char(p_text[i])) {
			i++;
		}
		if (i - begin != name_length || p_text.substr(begin, name_length) != p_name) {
			continue;
		}
		// After a `.`: a member of something else, unless that something is `self`.
		int before = begin - 1;
		while (before >= 0 && (p_text[before] == ' ' || p_text[before] == '\t')) {
			before--;
		}
		if (before >= 0 && p_text[before] == '.') {
			int word_end = before;
			while (word_end > 0 && (p_text[word_end - 1] == ' ' || p_text[word_end - 1] == '\t')) {
				word_end--;
			}
			int word_begin = word_end;
			while (word_begin > 0 && is_ident_char(p_text[word_begin - 1])) {
				word_begin--;
			}
			if (p_text.substr(word_begin, word_end - word_begin) != "self") {
				continue;
			}
		}
		out.push_back(LangRange(begin, i));
	}
	return out;
}

} // namespace HtmlUI
