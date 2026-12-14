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

namespace {

// A literal's text from its first character to the end of its brackets, across lines, as far as p_limit characters.
String read_balanced(const String &p_text, int p_begin, int p_limit) {
	const int n = p_text.length();
	int depth = 0;
	int i = p_begin;
	const int stop = MIN(n, p_begin + p_limit);
	while (i < stop) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < stop && p_text[j] != c && p_text[j] != '\n') {
				j += (p_text[j] == '\\') ? 2 : 1;
			}
			i = j + 1;
			continue;
		}
		if (c == '#') {
			while (i < stop && p_text[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
		} else if (c == '\n' && depth <= 0) {
			break;
		}
		i++;
	}
	return p_text.substr(p_begin, MIN(i, n) - p_begin).strip_edges();
}

// The pieces of p_text between the commas that are not inside brackets or strings.
Vector<String> split_top_level(const String &p_text, char32_t p_separator) {
	Vector<String> out;
	int depth = 0;
	int begin = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < p_text.length() && p_text[j] != c) {
				j += (p_text[j] == '\\') ? 2 : 1;
			}
			i = j;
		} else if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
		} else if (c == p_separator && depth == 0) {
			out.push_back(p_text.substr(begin, i - begin).strip_edges());
			begin = i + 1;
		}
	}
	const String last = p_text.substr(begin).strip_edges();
	if (!last.is_empty()) {
		out.push_back(last);
	}
	return out;
}

// The text inside the brackets of a literal that starts at p_literal[0].
String literal_inner(const String &p_literal) {
	const int close = p_literal.length() - 1;
	if (close < 1) {
		return String();
	}
	const char32_t last = p_literal[close];
	return (last == '}' || last == ']') ? p_literal.substr(1, close - 1) : p_literal.substr(1);
}

// The keys of a dictionary literal: `{"name": 1, hp = 2}`.
Vector<String> dictionary_keys(const String &p_literal) {
	Vector<String> keys;
	for (const String &entry : split_top_level(literal_inner(p_literal), ',')) {
		int split = -1;
		int depth = 0;
		for (int i = 0; i < entry.length() && split < 0; i++) {
			const char32_t c = entry[i];
			if (c == '"' || c == '\'') {
				int j = i + 1;
				while (j < entry.length() && entry[j] != c) {
					j += (entry[j] == '\\') ? 2 : 1;
				}
				i = j;
			} else if (c == '(' || c == '[' || c == '{') {
				depth++;
			} else if (c == ')' || c == ']' || c == '}') {
				depth--;
			} else if ((c == ':' || c == '=') && depth == 0) {
				split = i;
			}
		}
		if (split <= 0) {
			continue;
		}
		String key = entry.substr(0, split).strip_edges();
		if (key.length() >= 2 && (key[0] == '"' || key[0] == '\'') && key[key.length() - 1] == key[0]) {
			key = key.substr(1, key.length() - 2);
		}
		bool plain = !key.is_empty() && is_word_start(key[0]);
		for (int i = 1; i < key.length() && plain; i++) {
			plain = is_word(key[i]);
		}
		if (plain && !keys.has(key)) {
			keys.push_back(key);
		}
	}
	return keys;
}

// The type of a value written as p_expression: "int", "Array[Item]", "Vector2", "Dictionary" (with its keys in r_keys), "" when the
// text does not say. A guess from the text, as `:=` is: the index never runs the script.
String infer_expression_type(const String &p_expression, Vector<String> &r_keys, Vector<String> &r_element_keys) {
	const String e = p_expression.strip_edges();
	if (e.is_empty()) {
		return String();
	}
	const char32_t c = e[0];
	if (c == '{') {
		r_keys = dictionary_keys(e);
		return "Dictionary";
	}
	if (c == '[') {
		const Vector<String> elements = split_top_level(literal_inner(e), ',');
		if (elements.is_empty()) {
			return "Array";
		}
		Vector<String> keys;
		Vector<String> unused;
		const String element = infer_expression_type(elements[0], keys, unused);
		r_element_keys = keys;
		return element.is_empty() ? String("Array") : "Array[" + element + "]";
	}
	if (c == '"' || c == '\'' || ((c == '&' || c == '^' || c == 'r') && e.length() > 1 && (e[1] == '"' || e[1] == '\''))) {
		return "String";
	}
	if ((c >= '0' && c <= '9') || ((c == '-' || c == '.') && e.length() > 1 && ((e[1] >= '0' && e[1] <= '9') || e[1] == '.'))) {
		if (e.begins_with("0x") || e.begins_with("0b")) {
			return "int";
		}
		return (e.contains(".") || e.contains("e")) ? "float" : "int";
	}
	if (e == "true" || e == "false") {
		return "bool";
	}
	if (!is_word_start(c)) {
		return String();
	}
	const int name_end = word_end(e, 0, e.length());
	const String name = e.substr(0, name_end);
	if (name_end < e.length() && e[name_end] == '(') {
		// `Vector2(1, 2)`, `float(x)`, `Item(...)`: the constructor of a type. A lower case name is a type only when it is a built-in's.
		return name;
	}
	if (e.substr(name_end).begins_with(".new(")) {
		return name;
	}
	if (name_end < e.length() && e[name_end] == '.' && name.length() > 0 && name[0] >= 'A' && name[0] <= 'Z') {
		// `Vector2.ZERO`, `Color.RED`: a constant of a type; whether the type has it is the resolver's to say.
		const int member_end = word_end(e, name_end + 1, e.length());
		if (member_end == e.length()) {
			return "const:" + name;
		}
	}
	return String();
}

// A declared type as written (`: Array[Item]`), without spaces; "" for Variant.
String normalise_declared_type(const String &p_text) {
	String t = p_text.strip_edges();
	if (t.begins_with(":")) {
		t = t.substr(1).strip_edges();
	}
	const int eq = t.find("=");
	if (eq >= 0) {
		t = t.substr(0, eq).strip_edges();
	}
	t = t.replace(" ", "");
	if (t == "Variant") {
		return String();
	}
	return t;
}

// Reads the declaration on the line p_start..p_end (an annotation, `static`, then func/var/const/signal/enum); false when it is not one.
bool parse_declaration(const String &p_text, int p_start, int p_indent_end, int p_end, int p_next_start, LangScriptItem &r_item) {
	int i = p_indent_end;
	bool is_static = false;
	bool is_exported = false;
	// Annotations: `@export var x`, `@export_range(0, 1) var x`, `@onready var y`.
	while (i < p_end && p_text[i] == '@') {
		const int name_end = word_end(p_text, i + 1, p_end);
		const String annotation = p_text.substr(i + 1, name_end - i - 1);
		is_exported = is_exported || annotation.begins_with("export");
		i = name_end;
		if (i < p_end && p_text[i] == '(') {
			int depth = 0;
			for (; i < p_end; i++) {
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
		i = skip_blanks(p_text, i, p_end);
	}
	int word_b = i;
	int word_e = word_end(p_text, word_b, p_end);
	String word = p_text.substr(word_b, word_e - word_b);
	if (word == "static") {
		is_static = true;
		word_b = skip_blanks(p_text, word_e, p_end);
		word_e = word_end(p_text, word_b, p_end);
		word = p_text.substr(word_b, word_e - word_b);
	}
	LangScriptItem item;
	if (word == "func") {
		item.kind = LangScriptItem::FUNC;
	} else if (word == "var") {
		item.kind = LangScriptItem::VAR;
	} else if (word == "const") {
		item.kind = LangScriptItem::CONSTANT;
	} else if (word == "signal") {
		item.kind = LangScriptItem::SIGNAL;
	} else if (word == "enum") {
		item.kind = LangScriptItem::ENUM;
	} else {
		return false;
	}
	const int name_b = skip_blanks(p_text, word_e, p_end);
	const int name_e = word_end(p_text, name_b, p_end);
	if (name_e == name_b || !is_word_start(p_text[name_b])) {
		return false; // An anonymous enum, or text that is not a declaration.
	}
	item.name = p_text.substr(name_b, name_e - name_b);
	item.name_range = LangRange(name_b, name_e);
	item.range = LangRange(p_start, p_next_start);
	item.is_static = is_static;
	item.is_exported = is_exported;
	if (item.kind == LangScriptItem::FUNC || item.kind == LangScriptItem::SIGNAL) {
		const int open = skip_blanks(p_text, name_e, p_end);
		if (open < p_end && p_text[open] == '(') {
			int depth = 0;
			int close = -1;
			for (int k = open; k < p_end; k++) {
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
				// `-> Item`: the type a call has.
				const int arrow = p_text.find("->", close);
				if (item.kind == LangScriptItem::FUNC && arrow >= 0 && arrow < p_end) {
					int t_end = p_end;
					while (t_end > arrow + 2 && (p_text[t_end - 1] == ':' || p_text[t_end - 1] == '{' || p_text[t_end - 1] == ' ' || p_text[t_end - 1] == '\t' || p_text[t_end - 1] == '\r')) {
						t_end--;
					}
					item.type = p_text.substr(arrow + 2, t_end - arrow - 2).strip_edges().replace(" ", "");
					if (item.type == "void" || item.type == "Variant") {
						item.type = String();
					}
				}
			}
		}
	} else if (item.kind == LangScriptItem::VAR || item.kind == LangScriptItem::CONSTANT) {
		const int rest = skip_blanks(p_text, name_e, p_end);
		if (rest < p_end) {
			String tail = p_text.substr(rest, p_end - rest).strip_edges();
			// `: int = 3`, `:= 3`, `= 3`.
			if (tail.begins_with(":") || tail.begins_with("=")) {
				const int hash = tail.find(" #");
				if (hash >= 0) {
					tail = tail.substr(0, hash).strip_edges();
				}
				item.detail = tail;
				const bool inferred = tail.begins_with(":=");
				if (tail.begins_with(":") && !inferred) {
					item.type = normalise_declared_type(tail);
				}
				// The initialiser, across lines when its brackets run on.
				const int eq = p_text.find("=", rest);
				if (eq >= 0 && eq < p_end && (item.type.is_empty() || item.type == "Dictionary" || item.type.begins_with("Array"))) {
					const String init = read_balanced(p_text, skip_blanks(p_text, eq + 1, p_text.length()), 4000);
					Vector<String> keys;
					Vector<String> element_keys;
					const String inferred_type = infer_expression_type(init, keys, element_keys);
					if (item.type.is_empty()) {
						item.type = inferred_type;
					} else if (item.type == "Array" && inferred_type.begins_with("Array[")) {
						item.type = inferred_type;
					}
					item.keys = keys;
					item.element_keys = element_keys;
				}
			}
		}
	}
	r_item = item;
	return true;
}

} // namespace

void lang_scan_string_words(const String &p_text, Vector<String> &r_words) {
	_scan_string_words(p_text, r_words);
}

void lang_scan_script(const String &p_text, LangScriptInfo &r_info) {
	const LineIndex lines(p_text);
	const int line_count = lines.get_line_count();
	// An inner class being read: its body is the lines indented deeper than its header, and its members sit at the first indentation.
	LangScriptClass *current_class = nullptr;
	int class_indent = -1; // The indentation of the member lines; -1 before the first one.
	for (int line = 0; line < line_count; line++) {
		const int start = lines.get_line_start(line);
		const int end = lines.get_line_end(line, p_text);
		const int next_start = line + 1 < line_count ? lines.get_line_start(line + 1) : p_text.length();
		int i = start;
		int indent = 0;
		while (i < end && (p_text[i] == ' ' || p_text[i] == '\t')) {
			i++;
			indent++;
		}
		if (i >= end || p_text[i] == '#') {
			continue; // Blank or a comment.
		}
		if (indent > 0) {
			if (!current_class) {
				continue; // Indented under something that is not a class: not top level.
			}
			if (class_indent < 0) {
				class_indent = indent;
			}
			if (indent != class_indent) {
				continue;
			}
			LangScriptItem item;
			if (parse_declaration(p_text, start, i, end, next_start, item)) {
				current_class->items.push_back(item);
			}
			continue;
		}
		current_class = nullptr;
		class_indent = -1;
		const int word_e0 = word_end(p_text, i, end);
		const String first_word = p_text.substr(i, word_e0 - i);
		if (first_word == "class_name" || first_word == "extends" || first_word == "class") {
			const int name_b = skip_blanks(p_text, word_e0, end);
			if (first_word == "extends" && end > name_b) {
				String target = p_text.substr(name_b, end - name_b).strip_edges();
				const int hash = target.find(" #");
				if (hash >= 0) {
					target = target.substr(0, hash).strip_edges();
				}
				if (target.length() >= 2 && (target[0] == '"' || target[0] == '\'')) {
					target = target.substr(1, target.length() - 2);
				}
				if (r_info.extends_name.is_empty()) {
					r_info.extends_name = target;
				}
				continue;
			}
			const int name_e = word_end(p_text, name_b, end);
			if (name_e > name_b) {
				const String name = p_text.substr(name_b, name_e - name_b);
				if (first_word == "class_name") {
					r_info.class_name = name;
					// `class_name Foo extends Bar`.
					const int ext = skip_blanks(p_text, name_e, end);
					if (p_text.substr(ext, 7) == "extends" && r_info.extends_name.is_empty()) {
						r_info.extends_name = p_text.substr(ext + 7, end - ext - 7).strip_edges();
					}
				} else {
					LangScriptClass inner;
					inner.name = name;
					int after = skip_blanks(p_text, name_e, end);
					if (p_text.substr(after, 7) == "extends") {
						after = skip_blanks(p_text, after + 7, end);
						const int ext_end = word_end(p_text, after, end);
						inner.extends_name = p_text.substr(after, ext_end - after);
					}
					r_info.classes.push_back(inner);
					current_class = &r_info.classes.write[r_info.classes.size() - 1];
				}
			}
			continue;
		}
		LangScriptItem item;
		if (parse_declaration(p_text, start, i, end, next_start, item)) {
			r_info.items.push_back(item);
		}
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
