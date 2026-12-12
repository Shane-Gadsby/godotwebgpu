/**************************************************************************/
/*  lang_script.cpp                                                       */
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

#include "lang_script.h"

#include "lang_text.h"

#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

bool is_word_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c > 127;
}

bool is_word(char32_t c) {
	return is_word_start(c) || (c >= '0' && c <= '9');
}

// Reads the word at p_at (word characters), returns its end.
int word_end(const String &p_text, int p_at, int p_end) {
	int i = p_at;
	while (i < p_end && is_word(p_text[i])) {
		i++;
	}
	return i;
}

int skip_blanks(const String &p_text, int p_at, int p_end) {
	while (p_at < p_end && (p_text[p_at] == ' ' || p_text[p_at] == '\t')) {
		p_at++;
	}
	return p_at;
}

// A quoted string argument right after p_at (`("x"`): its text, with the position after the quote; empty when there is none.
bool read_call_string(const String &p_text, int p_at, String &r_value) {
	const int n = p_text.length();
	int i = skip_blanks(p_text, p_at, n);
	if (i >= n || p_text[i] != '(') {
		return false;
	}
	i = skip_blanks(p_text, i + 1, n);
	if (i >= n || (p_text[i] != '"' && p_text[i] != '\'')) {
		return false;
	}
	const char32_t q = p_text[i];
	const int begin = i + 1;
	int j = begin;
	while (j < n && p_text[j] != q && p_text[j] != '\n') {
		j++;
	}
	if (j >= n || p_text[j] != q) {
		return false;
	}
	r_value = p_text.substr(begin, j - begin);
	return !r_value.is_empty();
}

void add_unique(Vector<String> &r_list, const String &p_value) {
	for (const String &s : r_list) {
		if (s == p_value) {
			return;
		}
	}
	r_list.push_back(p_value);
}

bool is_name_char(char32_t c) {
	return is_word(c) || c == '-';
}

// Every word of every one-line string literal (not comments, which are not code).
void _scan_string_words(const String &p_text, Vector<String> &r_words) {
	const int n = p_text.length();
	HashSet<String> seen;
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '#') {
			while (i < n && p_text[i] != '\n') {
				i++;
			}
		} else if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < n && p_text[j] != c && p_text[j] != '\n') {
				j += (p_text[j] == '\\' && j + 1 < n) ? 2 : 1;
			}
			int k = i + 1;
			while (k < j && k < n) {
				if (is_name_char(p_text[k])) {
					int e = k;
					while (e < j && is_name_char(p_text[e])) {
						e++;
					}
					const String word = p_text.substr(k, e - k);
					if (!seen.has(word)) {
						seen.insert(word);
						r_words.push_back(word);
					}
					k = e;
				} else {
					k++;
				}
			}
			i = MAX(j, i) + 1;
		} else {
			i++;
		}
	}
	r_words.sort();
}

} // namespace

void lang_scan_script(const String &p_text, LangScriptInfo &r_info) {
	const LineIndex lines(p_text);
	const int line_count = lines.get_line_count();
	for (int line = 0; line < line_count; line++) {
		const int start = lines.get_line_start(line);
		const int end = lines.get_line_end(line, p_text);
		const int next_start = line + 1 < line_count ? lines.get_line_start(line + 1) : p_text.length();
		int i = start;
		if (i >= end || p_text[i] == ' ' || p_text[i] == '\t' || p_text[i] == '#') {
			continue; // Indented, blank or a comment: not top level.
		}
		bool is_static = false;
		bool is_exported = false;
		// Annotations: `@export var x`, `@export_range(0, 1) var x`, `@onready var y`.
		while (i < end && p_text[i] == '@') {
			const int name_end = word_end(p_text, i + 1, end);
			const String annotation = p_text.substr(i + 1, name_end - i - 1);
			is_exported = is_exported || annotation.begins_with("export");
			i = name_end;
			if (i < end && p_text[i] == '(') {
				int depth = 0;
				for (; i < end; i++) {
					if (p_text[i] == '(') {
						depth++;
					} else if (p_text[i] == ')') {
						depth--;
						if (depth == 0) {
							i++;
							break;
						}
					}
				}
			}
			i = skip_blanks(p_text, i, end);
		}
		int word_b = i;
		int word_e = word_end(p_text, word_b, end);
		String word = p_text.substr(word_b, word_e - word_b);
		if (word == "static") {
			is_static = true;
			word_b = skip_blanks(p_text, word_e, end);
			word_e = word_end(p_text, word_b, end);
			word = p_text.substr(word_b, word_e - word_b);
		}
		LangScriptItem item;
		if (word == "func") {
			item.kind = LangScriptItem::FUNC;
		} else if (word == "var") {
			item.kind = LangScriptItem::VAR;
		} else if (word == "const") {
			item.kind = LangScriptItem::CONST;
		} else if (word == "signal") {
			item.kind = LangScriptItem::SIGNAL;
		} else if (word == "enum") {
			item.kind = LangScriptItem::ENUM;
		} else {
			continue;
		}
		const int name_b = skip_blanks(p_text, word_e, end);
		const int name_e = word_end(p_text, name_b, end);
		if (name_e == name_b || !is_word_start(p_text[name_b])) {
			continue; // An anonymous enum, or text that is not a declaration.
		}
		item.name = p_text.substr(name_b, name_e - name_b);
		item.name_range = LangRange(name_b, name_e);
		item.range = LangRange(start, next_start);
		item.is_static = is_static;
		item.is_exported = is_exported;
		if (item.kind == LangScriptItem::FUNC || item.kind == LangScriptItem::SIGNAL) {
			const int open = skip_blanks(p_text, name_e, end);
			if (open < end && p_text[open] == '(') {
				int depth = 0;
				int close = -1;
				for (int k = open; k < end; k++) {
					if (p_text[k] == '(') {
						depth++;
					} else if (p_text[k] == ')') {
						depth--;
						if (depth == 0) {
							close = k;
							break;
						}
					}
				}
				if (close > open) {
					item.detail = p_text.substr(open + 1, close - open - 1).strip_edges();
				}
			}
		} else if (item.kind == LangScriptItem::VAR || item.kind == LangScriptItem::CONST) {
			const int rest = skip_blanks(p_text, name_e, end);
			if (rest < end) {
				String tail = p_text.substr(rest, end - rest).strip_edges();
				// `: int = 3`, `:= 3`, `= 3`.
				if (tail.begins_with(":") || tail.begins_with("=")) {
					const int hash = tail.find(" #");
					if (hash >= 0) {
						tail = tail.substr(0, hash).strip_edges();
					}
					item.detail = tail;
				}
			}
		}
		r_info.items.push_back(item);
	}

	// Attributes the script reads.
	const int n = p_text.length();
	static const char *calls[] = { "get_attribute", "has_attribute", nullptr };
	for (int c = 0; calls[c]; c++) {
		const String call = calls[c];
		int at = 0;
		while ((at = p_text.find(call, at)) >= 0) {
			String value;
			if (read_call_string(p_text, at + call.length(), value)) {
				add_unique(r_info.attribute_reads, value);
			}
			at += call.length();
		}
	}
	int at = 0;
	while ((at = p_text.find("name ==", at)) >= 0) {
		int i = skip_blanks(p_text, at + 7, n);
		if ((at == 0 || !is_word(p_text[at - 1])) && i < n && (p_text[i] == '"' || p_text[i] == '\'')) {
			const char32_t q = p_text[i];
			int j = i + 1;
			while (j < n && p_text[j] != q && p_text[j] != '\n') {
				j++;
			}
			if (j < n && p_text[j] == q && j > i + 1) {
				add_unique(r_info.attribute_reads, p_text.substr(i + 1, j - i - 1));
			}
		}
		at += 7;
	}
	r_info.attribute_reads.sort();
	_scan_string_words(p_text, r_info.string_words);
}

} // namespace HtmlUI
