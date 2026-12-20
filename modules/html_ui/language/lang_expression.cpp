/**************************************************************************/
/*  lang_expression.cpp                                                   */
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

#include "lang_expression.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/resource_uid.h"
#include "core/os/rw_lock.h"

namespace HtmlUI {

namespace {

bool ident_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c > 127;
}

bool ident_char(char32_t c) {
	return ident_start(c) || (c >= '0' && c <= '9');
}

bool is_digit(char32_t c) {
	return c >= '0' && c <= '9';
}

} // namespace

bool LangExpression::is_keyword(const String &p_word) {
	static const char *words[] = { "true", "false", "null", "in", "and", "or", "not", "if", "else", "self", "PI", "TAU", "INF", "NAN", nullptr };
	for (int i = 0; words[i]; i++) {
		if (p_word == words[i]) {
			return true;
		}
	}
	return false;
}

void LangExpression::tokenize(const String &p_text, int p_base, Vector<LangExprToken> &r_tokens) {
	const int n = p_text.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
			i++;
			continue;
		}
		LangExprToken t;
		t.begin = i;
		if (ident_start(c)) {
			while (i < n && ident_char(p_text[i])) {
				i++;
			}
			t.text = p_text.substr(t.begin, i - t.begin);
			t.kind = is_keyword(t.text) ? TOKEN_EXPR_KEYWORD : TOKEN_EXPR_IDENT;
		} else if (is_digit(c) || (c == '.' && i + 1 < n && is_digit(p_text[i + 1]) && (r_tokens.is_empty() || (r_tokens[r_tokens.size() - 1].kind != TOKEN_EXPR_IDENT && r_tokens[r_tokens.size() - 1].text != "]" && r_tokens[r_tokens.size() - 1].text != ")")))) {
			i++;
			while (i < n && (is_digit(p_text[i]) || p_text[i] == '.' || p_text[i] == '_' || ((p_text[i] == 'e' || p_text[i] == 'E') && i + 1 < n) || ((p_text[i] == '+' || p_text[i] == '-') && (p_text[i - 1] == 'e' || p_text[i - 1] == 'E')) || (p_text[i] == 'x' && i == t.begin + 1) || (i > t.begin + 1 && p_text[t.begin + 1] == 'x' && ((p_text[i] >= 'a' && p_text[i] <= 'f') || (p_text[i] >= 'A' && p_text[i] <= 'F'))))) {
				i++;
			}
			t.text = p_text.substr(t.begin, i - t.begin);
			t.kind = TOKEN_EXPR_NUMBER;
		} else if (c == '"' || c == '\'') {
			i++;
			while (i < n && p_text[i] != c) {
				if (p_text[i] == '\\') {
					i++;
				}
				i++;
			}
			i = MIN(i + 1, n);
			t.text = p_text.substr(t.begin, i - t.begin);
			t.kind = TOKEN_EXPR_STRING;
		} else if (c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}' || c == ',' || c == '.' || c == ':' || c == ';' || c == '?') {
			i++;
			t.text = p_text.substr(t.begin, 1);
			t.kind = TOKEN_EXPR_PUNCT;
		} else {
			i++;
			// Two character operators.
			if (i < n) {
				const char32_t d = p_text[i];
				if ((d == '=' && (c == '=' || c == '!' || c == '<' || c == '>' || c == '+' || c == '-' || c == '*' || c == '/' || c == '%')) || (d == c && (c == '&' || c == '|' || c == '<' || c == '>' || c == '*'))) {
					i++;
				}
			}
			t.text = p_text.substr(t.begin, i - t.begin);
			t.kind = TOKEN_EXPR_OPERATOR;
		}
		t.end = i;
		t.begin += p_base;
		t.end += p_base;
		r_tokens.push_back(t);
	}
}

void LangExpression::find_interpolations(const String &p_text, int p_begin, int p_end, Vector<LangInterpolation> &r_out) {
	const int n = MIN(p_end, p_text.length());
	int i = p_begin;
	while (i < n) {
		if (i + 1 < n && p_text[i] == '{' && p_text[i + 1] == '{') {
			LangInterpolation in;
			in.open = LangRange(i, i + 2);
			int j = i + 2;
			int depth = 0;
			int close = -1;
			while (j < n) {
				const char32_t c = p_text[j];
				if (c == '"' || c == '\'') {
					j++;
					while (j < n && p_text[j] != c) {
						if (p_text[j] == '\\') {
							j++;
						}
						j++;
					}
				} else if (c == '{') {
					depth++;
				} else if (c == '}') {
					if (depth > 0) {
						depth--;
					} else if (j + 1 < n && p_text[j + 1] == '}') {
						close = j;
						break;
					}
				}
				j++;
			}
			if (close < 0) {
				in.inner = LangRange(i + 2, n);
				in.is_empty = p_text.substr(i + 2, n - i - 2).strip_edges().is_empty();
				r_out.push_back(in);
				return;
			}
			in.inner = LangRange(i + 2, close);
			in.close = LangRange(close, close + 2);
			in.is_empty = p_text.substr(i + 2, close - i - 2).strip_edges().is_empty();
			r_out.push_back(in);
			i = close + 2;
			continue;
		}
		i++;
	}
}

namespace {
RWLock autoload_lock;
bool autoloads_set = false; // set by the language server; otherwise ProjectSettings answers
HashMap<String, String> project_autoloads;
} // namespace

void LangExpression::set_project_autoloads(const HashMap<String, String> &p_autoloads) {
	RWLockWrite lock(autoload_lock);
	project_autoloads = p_autoloads;
	autoloads_set = true;
}

HashMap<String, String> LangExpression::get_autoloads() {
	{
		RWLockRead lock(autoload_lock);
		if (autoloads_set) {
			HashMap<String, String> copy(project_autoloads);
			return copy;
		}
	}
	HashMap<String, String> out;
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings) {
		return out;
	}
	for (const KeyValue<StringName, ProjectSettings::AutoloadInfo> &E : settings->get_autoload_list()) {
		String path = E.value.path;
		if (path.begins_with("uid://")) {
			const String resolved = ResourceUID::uid_to_path(path);
			if (!resolved.is_empty()) {
				path = resolved;
			}
		}
		out[String(E.key)] = path;
	}
	return out;
}

String LangExpression::get_autoload_path(const String &p_name) {
	{
		RWLockRead lock(autoload_lock);
		if (autoloads_set) {
			const String *path = project_autoloads.getptr(p_name);
			return path ? *path : String();
		}
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings || !settings->has_autoload(StringName(p_name))) {
		return String();
	}
	String path = settings->get_autoload(StringName(p_name)).path;
	if (path.begins_with("uid://")) {
		const String resolved = ResourceUID::uid_to_path(path);
		if (!resolved.is_empty()) {
			path = resolved;
		}
	}
	return path;
}

bool LangExpression::is_global_name(const String &p_name) {
	if (p_name.is_empty() || p_name.begins_with("$")) {
		return false;
	}
	{
		RWLockRead lock(autoload_lock);
		if (autoloads_set && project_autoloads.has(p_name)) {
			return true;
		}
	}
	const StringName name(p_name);
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_autoload(name)) {
		return true;
	}
	return Engine::get_singleton() && Engine::get_singleton()->has_singleton(name);
}

int LangExpression::handler_method_token(const Vector<LangExprToken> &p_tokens) {
	if (p_tokens.is_empty()) {
		return -1;
	}
	const int last = p_tokens.size() - 1;
	int method = last;
	if (p_tokens[last].kind == TOKEN_EXPR_PUNCT && p_tokens[last].text == ")") {
		// The call is the last top-level group: its `(` follows the method.
		method = -1;
		int depth = 0;
		for (int i = last; i >= 0; i--) {
			const LangExprToken &t = p_tokens[i];
			if (t.kind != TOKEN_EXPR_PUNCT) {
				continue;
			}
			if (t.text == ")" || t.text == "]" || t.text == "}") {
				depth++;
			} else if (t.text == "(" || t.text == "[" || t.text == "{") {
				depth--;
				if (depth == 0) {
					method = t.text == "(" ? i - 1 : -1;
					break;
				}
			}
		}
	}
	if (method < 0 || p_tokens[method].kind != TOKEN_EXPR_IDENT) {
		return -1;
	}
	return method;
}

void LangExpression::find_roots(const Vector<LangExprToken> &p_tokens, Vector<int> &r_roots) {
	for (int i = 0; i < p_tokens.size(); i++) {
		if (p_tokens[i].kind != TOKEN_EXPR_IDENT) {
			continue;
		}
		if (i > 0 && p_tokens[i - 1].kind == TOKEN_EXPR_PUNCT && p_tokens[i - 1].text == ".") {
			continue;
		}
		r_roots.push_back(i);
	}
}

int LangExpression::path_through(const Vector<LangExprToken> &p_tokens, int p_index, const String &p_source, LangRange &r_range, String &r_path) {
	if (p_index < 0 || p_index >= p_tokens.size() || p_tokens[p_index].kind != TOKEN_EXPR_IDENT) {
		return -1;
	}
	int i = p_index;
	// Walk left: `ident`, then while the token before is `.` and the one before that closes a path part (ident, `]` or `)`).
	while (i >= 2 && p_tokens[i - 1].kind == TOKEN_EXPR_PUNCT && p_tokens[i - 1].text == ".") {
		int k = i - 2;
		if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && (p_tokens[k].text == "]" || p_tokens[k].text == ")")) {
			// Skip back over the bracket group.
			const String close = p_tokens[k].text;
			const String open = close == "]" ? "[" : "(";
			int depth = 0;
			for (; k >= 0; k--) {
				if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == close) {
					depth++;
				} else if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == open) {
					depth--;
					if (depth == 0) {
						break;
					}
				}
			}
			if (k < 0) {
				break;
			}
			// What the group is attached to: the identifier before the bracket.
			k--;
			while (k >= 0 && p_tokens[k].kind == TOKEN_EXPR_PUNCT && (p_tokens[k].text == "]" || p_tokens[k].text == ")")) {
				// Several groups in a row: a[0][1].
				const String c2 = p_tokens[k].text;
				const String o2 = c2 == "]" ? "[" : "(";
				int d2 = 0;
				for (; k >= 0; k--) {
					if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == c2) {
						d2++;
					} else if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == o2) {
						d2--;
						if (d2 == 0) {
							break;
						}
					}
				}
				k--;
			}
			if (k < 0 || p_tokens[k].kind != TOKEN_EXPR_IDENT) {
				break;
			}
			i = k;
		} else if (p_tokens[k].kind == TOKEN_EXPR_IDENT) {
			i = k;
		} else {
			break;
		}
	}
	r_range = LangRange(p_tokens[i].begin, p_tokens[p_index].end);
	r_path = p_source.substr(r_range.begin, r_range.end - r_range.begin);
	return i;
}

} // namespace HtmlUI
