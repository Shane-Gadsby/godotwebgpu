/**************************************************************************/
/*  lang_script_tokens.cpp                                                */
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

#include "lang_script_tokens.h"

#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

bool is_script_blank(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\r' || p_c == '\n' || p_c == '\f';
}

bool is_script_digit(char32_t p_c) {
	return p_c >= '0' && p_c <= '9';
}

bool is_script_word_start(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || p_c == '_' || p_c == '$' || p_c > 127;
}

bool is_script_word_char(char32_t p_c) {
	return is_script_word_start(p_c) || is_script_digit(p_c);
}

bool is_script_punct(char32_t p_c) {
	switch (p_c) {
		case '{':
		case '}':
		case '(':
		case ')':
		case '[':
		case ']':
		case ';':
		case ',':
		case '.':
		case ':':
		case '?':
		case '+':
		case '-':
		case '*':
		case '/':
		case '%':
		case '=':
		case '<':
		case '>':
		case '!':
		case '&':
		case '|':
		case '^':
		case '~':
			return true;
		default:
			return false;
	}
}

const HashSet<String> &javascript_keywords() {
	static HashSet<String> words;
	if (words.is_empty()) {
		const char *list[] = { "as", "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete", "do", "else", "export", "extends", "false", "finally", "for", "from", "function", "get", "if", "import", "in", "instanceof", "let", "new", "null", "of", "return", "set", "static", "super", "switch", "this", "throw", "true", "try", "typeof", "undefined", "var", "void", "while", "with", "yield" };
		for (const char *w : list) {
			words.insert(w);
		}
	}
	return words;
}

bool is_json_keyword(const String &p_word) {
	return p_word == "true" || p_word == "false" || p_word == "null";
}

} // namespace

LangScriptDialect lang_script_dialect_for_type(const String &p_type) {
	const String type = p_type.strip_edges().to_lower();
	if (type.is_empty() || type == "module" || type.contains("javascript") || type.contains("ecmascript")) {
		return SCRIPT_JAVASCRIPT;
	}
	if (type.contains("json") || type == "importmap" || type == "speculationrules") {
		return SCRIPT_JSON;
	}
	return SCRIPT_PLAIN;
}

Vector<LangScriptToken> lang_tokenize_script(const String &p_text, int p_begin, int p_end, LangScriptDialect p_dialect) {
	Vector<LangScriptToken> out;
	const int end = MIN(p_end, p_text.length());
	if (p_dialect == SCRIPT_PLAIN) {
		int b = p_begin;
		int e = end;
		while (b < e && is_script_blank(p_text[b])) {
			b++;
		}
		while (e > b && is_script_blank(p_text[e - 1])) {
			e--;
		}
		if (e > b) {
			out.push_back({ b, e, TOKEN_SCRIPT_TEXT });
		}
		return out;
	}

	int plain_begin = -1; // The start of the plain run in progress (words and blank space between the tokens below).
	int plain_end = -1; // One past its last character that is not blank space.
	const auto flush_plain = [&]() {
		if (plain_begin >= 0 && plain_end > plain_begin) {
			out.push_back({ plain_begin, plain_end, TOKEN_SCRIPT_TEXT });
		}
		plain_begin = -1;
		plain_end = -1;
	};
	const auto token = [&](int p_from, int p_to, LangTokenKind p_kind) {
		flush_plain();
		out.push_back({ p_from, p_to, p_kind });
	};

	int i = p_begin;
	while (i < end) {
		const char32_t c = p_text[i];
		if (is_script_blank(c)) {
			i++;
			continue;
		}
		if (c == '/' && i + 1 < end && p_text[i + 1] == '/') {
			int j = i + 2;
			while (j < end && p_text[j] != '\n') {
				j++;
			}
			while (j > i && is_script_blank(p_text[j - 1])) {
				j--;
			}
			token(i, j, TOKEN_SCRIPT_COMMENT);
			i = j;
			continue;
		}
		if (c == '/' && i + 1 < end && p_text[i + 1] == '*') {
			int j = i + 2;
			while (j < end && !(p_text[j] == '*' && j + 1 < end && p_text[j + 1] == '/')) {
				j++;
			}
			j = MIN(j + 2, end);
			token(i, j, TOKEN_SCRIPT_COMMENT);
			i = j;
			continue;
		}
		if (c == '"' || c == '\'' || c == '`') {
			int j = i + 1;
			while (j < end && p_text[j] != c && (c == '`' || p_text[j] != '\n')) {
				j += p_text[j] == '\\' ? 2 : 1;
			}
			j = MIN(j, end);
			if (j < end && p_text[j] == c) {
				j++;
			}
			token(i, j, TOKEN_SCRIPT_STRING);
			i = j;
			continue;
		}
		if (is_script_digit(c) || (c == '.' && i + 1 < end && is_script_digit(p_text[i + 1]))) {
			int j = i + 1;
			while (j < end && (is_script_word_char(p_text[j]) || p_text[j] == '.' || ((p_text[j] == '+' || p_text[j] == '-') && (p_text[j - 1] == 'e' || p_text[j - 1] == 'E') && !(j - 1 > i && (p_text[i + 1] == 'x' || p_text[i + 1] == 'X'))))) {
				j++;
			}
			token(i, j, TOKEN_SCRIPT_NUMBER);
			i = j;
			continue;
		}
		if (is_script_word_start(c)) {
			int j = i + 1;
			while (j < end && is_script_word_char(p_text[j])) {
				j++;
			}
			const String word = p_text.substr(i, j - i);
			const bool keyword = p_dialect == SCRIPT_JSON ? is_json_keyword(word) : javascript_keywords().has(word);
			if (keyword) {
				token(i, j, TOKEN_SCRIPT_KEYWORD);
			} else {
				if (plain_begin < 0) {
					plain_begin = i;
				}
				plain_end = j;
			}
			i = j;
			continue;
		}
		if (is_script_punct(c)) {
			int j = i + 1;
			// Brackets and separators stand alone, so a `)` after a `;` is not run into it; operators are read together.
			const bool operator_run = !(c == '{' || c == '}' || c == '(' || c == ')' || c == '[' || c == ']' || c == ';' || c == ',' || c == '.' || c == ':');
			while (operator_run && j < end && is_script_punct(p_text[j]) && !(p_text[j] == '{' || p_text[j] == '}' || p_text[j] == '(' || p_text[j] == ')' || p_text[j] == '[' || p_text[j] == ']' || p_text[j] == ';' || p_text[j] == ',' || p_text[j] == '.' || p_text[j] == ':') && !(p_text[j] == '/' && j + 1 < end && (p_text[j + 1] == '/' || p_text[j + 1] == '*'))) {
				j++;
			}
			token(i, j, TOKEN_SCRIPT_PUNCT);
			i = j;
			continue;
		}
		// Anything else (a stray character, a backslash): plain.
		if (plain_begin < 0) {
			plain_begin = i;
		}
		plain_end = i + 1;
		i++;
	}
	flush_plain();
	return out;
}

} // namespace HtmlUI
