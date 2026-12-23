/**************************************************************************/
/*  css_var.cpp                                                           */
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

#include "css_values.h"

// Custom properties: var() substitution (CSS Variables 1 and 2) and token serialisation.

namespace HtmlUI {

// 0 for any other function, else CSS_TREE_INDEX or CSS_TREE_COUNT.
static uint8_t _tree_function_of(const CssToken &p_token) {
	if (p_token.type != CSS_TOKEN_FUNCTION) {
		return 0;
	}
	if (css_ascii_eq(p_token.value, "sibling-index")) {
		return CSS_TREE_INDEX;
	}
	return css_ascii_eq(p_token.value, "sibling-count") ? CSS_TREE_COUNT : 0;
}

uint8_t css_tree_functions(const CssToken *p_tokens, int p_count) {
	uint8_t found = 0;
	for (int i = 0; i < p_count; i++) {
		found |= _tree_function_of(p_tokens[i]);
	}
	return found;
}

// env(), sibling-index() and sibling-count() are substituted by the same pass as var(): a value with any is resolved when the computed value is made.
bool css_has_var(const CssToken *p_tokens, int p_count) {
	for (int i = 0; i < p_count; i++) {
		if (p_tokens[i].type == CSS_TOKEN_FUNCTION && (css_ascii_eq(p_tokens[i].value, "var") || css_ascii_eq(p_tokens[i].value, "env") || _tree_function_of(p_tokens[i]) != 0)) {
			return true;
		}
	}
	return false;
}

bool css_has_var_function(const CssToken *p_tokens, int p_count) {
	for (int i = 0; i < p_count; i++) {
		if (p_tokens[i].type == CSS_TOKEN_FUNCTION && (css_ascii_eq(p_tokens[i].value, "var") || css_ascii_eq(p_tokens[i].value, "env"))) {
			return true;
		}
	}
	return false;
}

bool css_replace_tree_functions(const CssToken *p_tokens, int p_count, int p_index, int p_count_value, CssTokenList &r_out) {
	r_out.clear();
	int i = 0;
	while (i < p_count) {
		const uint8_t which = _tree_function_of(p_tokens[i]);
		if (which == 0) {
			r_out.push_back(p_tokens[i]);
			i++;
			continue;
		}
		int j = i + 1;
		while (j < p_count && p_tokens[j].type == CSS_TOKEN_WHITESPACE) {
			j++;
		}
		if (j >= p_count || p_tokens[j].type != CSS_TOKEN_CLOSE_PAREN) {
			return false; // sibling-index() takes no argument
		}
		const int n = which == CSS_TREE_INDEX ? p_index : p_count_value;
		CssToken number;
		number.type = CSS_TOKEN_NUMBER;
		number.number_is_integer = true;
		number.number = n;
		number.value = String::num_int64(n);
		number.span = p_tokens[i].span;
		r_out.push_back(number);
		i = j + 1;
	}
	return true;
}

bool css_has_var(const CssTokenList &p_tokens) {
	return css_has_var(p_tokens.ptr(), p_tokens.size());
}

bool css_substitute_var(const CssToken *p_tokens, int p_count, VarLookup &p_lookup, CssTokenList &r_out, int p_depth) {
	if (p_depth > 24) {
		return false;
	}
	if (r_out.size() > CSS_MAX_SUBSTITUTED_TOKENS) {
		return false;
	}
	int i = 0;
	while (i < p_count) {
		const CssToken &t = p_tokens[i];
		const bool is_env = t.type == CSS_TOKEN_FUNCTION && css_ascii_eq(t.value, "env");
		if (t.type != CSS_TOKEN_FUNCTION || (!is_env && !css_ascii_eq(t.value, "var"))) {
			r_out.push_back(t);
			i++;
			continue;
		}
		// Find the matching close paren.
		int start = i + 1;
		int j = start;
		int depth = 1;
		while (j < p_count) {
			CssTokenType k = p_tokens[j].type;
			if (k == CSS_TOKEN_FUNCTION || k == CSS_TOKEN_OPEN_PAREN || k == CSS_TOKEN_OPEN_SQUARE || k == CSS_TOKEN_OPEN_CURLY) {
				depth++;
			} else if (k == CSS_TOKEN_CLOSE_PAREN || k == CSS_TOKEN_CLOSE_SQUARE || k == CSS_TOKEN_CLOSE_CURLY) {
				depth--;
				if (depth == 0) {
					break;
				}
			}
			j++;
		}
		int end = j; // Exclusive end of the arguments.
		i = j < p_count ? j + 1 : j;
		// First argument: --name.
		int a = start;
		while (a < end && p_tokens[a].type == CSS_TOKEN_WHITESPACE) {
			a++;
		}
		if (a >= end || p_tokens[a].type != CSS_TOKEN_IDENT || (!is_env && !p_tokens[a].value.begins_with("--"))) {
			return false;
		}
		StringName name = StringName(is_env ? p_tokens[a].value.to_lower() : p_tokens[a].value);
		a++;
		while (a < end && p_tokens[a].type == CSS_TOKEN_WHITESPACE) {
			a++;
		}
		if (is_env) {
			// env(name <integer>*, fallback): the indices pick a viewport segment (a foldable's), of which there is one.
			while (a < end && (p_tokens[a].type == CSS_TOKEN_NUMBER || p_tokens[a].type == CSS_TOKEN_WHITESPACE)) {
				a++;
			}
		}
		int fb = -1;
		if (a < end) {
			if (p_tokens[a].type != CSS_TOKEN_COMMA) {
				return false;
			}
			fb = a + 1;
			while (fb < end && p_tokens[fb].type == CSS_TOKEN_WHITESPACE) {
				fb++;
			}
		}
		CssTokenList env_value;
		const CssTokenList *value = nullptr;
		if (is_env) {
			css_note_viewport_read(); // the values env() reads move with the view (the safe area, the title bar)
			const String *text = p_lookup.env_vars ? p_lookup.env_vars->getptr(name) : nullptr;
			if (text) {
				css_tokenize(*text, env_value);
				while (!env_value.is_empty() && env_value[env_value.size() - 1].type == CSS_TOKEN_EOF) {
					env_value.resize(env_value.size() - 1);
				}
				value = &env_value;
			}
		} else {
			value = p_lookup.lookup(name);
		}
		if (value) {
			// Values are already free of var() (resolved with their own element's properties). Ten references to a value of ten
			// references to a value of ten... is a million tokens from 400 bytes: a value that grows past the limit is invalid at
			// computed-value time (CSS Variables 1 lets the UA set such a limit).
			if ((int64_t)r_out.size() + value->size() > CSS_MAX_SUBSTITUTED_TOKENS) {
				WARN_PRINT_ONCE(vformat("HtmlView: a value built from var() is longer than %d tokens (html_ui limit); it is invalid.", CSS_MAX_SUBSTITUTED_TOKENS));
				return false;
			}
			r_out.append_array(*value);
		} else if (fb >= 0) {
			if (!css_substitute_var(p_tokens + fb, end - fb, p_lookup, r_out, p_depth + 1)) {
				return false;
			}
		} else {
			return false;
		}
	}
	if (p_depth == 0 && p_lookup.tree) {
		// sibling-index() and sibling-count() are worked out after the var()s, as Blink does: a custom property keeps the function as
		// written, and the element that reads it through var() is the one it counts for.
		const uint8_t used = css_tree_functions(r_out.ptr(), r_out.size());
		if (used != 0) {
			CssTokenList counted;
			if (!css_replace_tree_functions(r_out.ptr(), r_out.size(), (used & CSS_TREE_INDEX) ? p_lookup.tree->sibling_index() : 1, (used & CSS_TREE_COUNT) ? p_lookup.tree->sibling_count() : 1, counted)) {
				return false;
			}
			r_out = counted;
		}
	}
	return true;
}

static String _escape_string(const String &p_s, char32_t p_quote) {
	String r;
	r += p_quote;
	for (int i = 0; i < p_s.length(); i++) {
		char32_t c = p_s[i];
		if (c == p_quote || c == '\\') {
			r += '\\';
			r += c;
		} else if (c == '\n') {
			r += "\\a ";
		} else {
			r += c;
		}
	}
	r += p_quote;
	return r;
}

String css_serialize_tokens(const CssToken *p_tokens, int p_count) {
	String s;
	bool last_space = true; // Trim leading whitespace.
	for (int i = 0; i < p_count; i++) {
		const CssToken &t = p_tokens[i];
		switch (t.type) {
			case CSS_TOKEN_WHITESPACE:
				if (!last_space) {
					s += " ";
					last_space = true;
				}
				continue;
			case CSS_TOKEN_IDENT:
				s += t.value;
				break;
			case CSS_TOKEN_FUNCTION:
				s += t.value + "(";
				break;
			case CSS_TOKEN_AT_KEYWORD:
				s += "@" + t.value;
				break;
			case CSS_TOKEN_HASH:
				s += "#" + t.value;
				break;
			case CSS_TOKEN_STRING:
			case CSS_TOKEN_BAD_STRING:
				s += _escape_string(t.value, '"');
				break;
			case CSS_TOKEN_URL:
			case CSS_TOKEN_BAD_URL:
				s += "url(" + _escape_string(t.value, '"') + ")";
				break;
			case CSS_TOKEN_DELIM:
				s += t.value;
				break;
			case CSS_TOKEN_NUMBER:
				s += t.value.is_empty() ? css_format_number(t.number) : t.value;
				break;
			case CSS_TOKEN_PERCENTAGE:
				s += (t.value.is_empty() ? css_format_number(t.number) : t.value) + "%";
				break;
			case CSS_TOKEN_DIMENSION:
				s += css_format_number(t.number) + t.value;
				break;
			case CSS_TOKEN_CDO:
				s += "<!--";
				break;
			case CSS_TOKEN_CDC:
				s += "-->";
				break;
			case CSS_TOKEN_COLON:
				s += ":";
				break;
			case CSS_TOKEN_SEMICOLON:
				s += ";";
				break;
			case CSS_TOKEN_COMMA:
				s += ",";
				break;
			case CSS_TOKEN_OPEN_SQUARE:
				s += "[";
				break;
			case CSS_TOKEN_CLOSE_SQUARE:
				s += "]";
				break;
			case CSS_TOKEN_OPEN_PAREN:
				s += "(";
				break;
			case CSS_TOKEN_CLOSE_PAREN:
				s += ")";
				break;
			case CSS_TOKEN_OPEN_CURLY:
				s += "{";
				break;
			case CSS_TOKEN_CLOSE_CURLY:
				s += "}";
				break;
			case CSS_TOKEN_EOF:
				break;
		}
		last_space = false;
	}
	if (last_space && s.length() > 0 && s[s.length() - 1] == ' ') {
		s = s.substr(0, s.length() - 1);
	}
	return s;
}

String css_serialize_tokens(const CssTokenList &p_tokens) {
	return css_serialize_tokens(p_tokens.ptr(), p_tokens.size());
}

} // namespace HtmlUI
