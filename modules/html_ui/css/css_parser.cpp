/**************************************************************************/
/*  css_parser.cpp                                                        */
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

#include "../dom/html_limits.h"
#include "css_stats.h"
#include "css_types.h"
#include "selector_parser.h"

#include "core/error/error_macros.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// CSS Syntax Module Level 3: the tokenizer (section 4) and the parser (section 5), producing the AST in css_types.h with
// exact source spans, plus CSS Nesting 1 (nested style rules and nested conditional group rules).
//
// All offsets are code point indices into the String being parsed. The preprocessing step of the spec (newline
// normalisation, NUL to U+FFFD) is not done on a copy, so that the offsets stay valid; the places that care handle
// "\r\n" as one newline and NUL themselves.

namespace HtmlUI {

const CssAtRuleFields &css_empty_at_rule() {
	static const CssAtRuleFields none;
	return none;
}

CssWorkCounters g_css_work;

void css_build_delimiter_strings(String r_chars[128]) {
	// Index 0 is not made with String::chr(0): that prints "Unexpected NUL character" (once, on the first page with a delimiter).
	// A NUL in a style sheet is U+FFFD, as the CSS preprocessing says, which is what _delimiter_string() returns for it.
	r_chars[0] = String::chr((char32_t)0xFFFD);
	for (int i = 1; i < 128; i++) {
		r_chars[i] = String::chr((char32_t)i);
	}
}

namespace {

static constexpr int32_t EOF_CP = 0x110000;
static constexpr char32_t REPLACEMENT = 0xFFFD;

static _FORCE_INLINE_ bool _is_newline(int32_t c) {
	return c == '\n' || c == '\r' || c == '\f';
}
static _FORCE_INLINE_ bool _is_ws(int32_t c) {
	return c == ' ' || c == '\t' || _is_newline(c);
}
static _FORCE_INLINE_ bool _is_digit(int32_t c) {
	return c >= '0' && c <= '9';
}
static _FORCE_INLINE_ bool _is_hex(int32_t c) {
	return _is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static _FORCE_INLINE_ bool _is_name_start(int32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= 0x80 && c != EOF_CP);
}
static _FORCE_INLINE_ bool _is_name(int32_t c) {
	return _is_name_start(c) || _is_digit(c) || c == '-';
}
static _FORCE_INLINE_ bool _is_non_printable(int32_t c) {
	return (c >= 0 && c <= 8) || c == 0xB || (c >= 0xE && c <= 0x1F) || c == 0x7F;
}

static String _lower_ascii(const String &p_s) {
	const char32_t *s = p_s.get_data();
	for (int i = 0; i < p_s.length(); i++) {
		if (s[i] >= 'A' && s[i] <= 'Z') {
			return p_s.to_lower();
		}
	}
	return p_s;
}

// True when String::to_lower() could change the name: an ASCII capital, or a letter outside ASCII (which may have a lower case form).
static bool _may_need_lowering(const String &p_s) {
	const char32_t *s = p_s.get_data();
	for (int i = 0; i < p_s.length(); i++) {
		if ((s[i] >= 'A' && s[i] <= 'Z') || s[i] >= 0x80) {
			return true;
		}
	}
	return false;
}

// The one-character Strings of the ASCII delimiters, made once and shared (a String is copy on write): a delimiter token then
// allocates nothing.
struct DelimiterStrings {
	String chars[128];
	DelimiterStrings() { css_build_delimiter_strings(chars); }
};

static const DelimiterStrings &_delimiter_strings() {
	static const DelimiterStrings table;
	return table;
}

static _FORCE_INLINE_ String _delimiter_string(char32_t p_c) {
	return p_c < 128 ? _delimiter_strings().chars[p_c] : String::chr(p_c);
}

// Collects "line:col: message" for the stylesheet's error list.
struct ErrorSink {
	const char32_t *source = nullptr;
	int length = 0;
	Vector<String> *out = nullptr;
	Vector<int> *offsets_out = nullptr; // Parallel to *out: the position of each error.
	LocalVector<int> line_starts;
	static constexpr int MAX_ERRORS = 1000;

	void add(int p_position, const String &p_message) {
		if (!out || out->size() >= MAX_ERRORS) {
			return;
		}
		if (line_starts.is_empty()) {
			line_starts.push_back(0);
			for (int i = 0; i < length; i++) {
				const char32_t c = source[i];
				if (c == '\n' || c == '\f' || (c == '\r' && (i + 1 >= length || source[i + 1] != '\n'))) {
					line_starts.push_back(i + 1);
				}
			}
		}
		p_position = CLAMP(p_position, 0, length);
		uint32_t lo = 0, hi = line_starts.size() - 1;
		while (lo < hi) {
			const uint32_t mid = (lo + hi + 1) / 2;
			if ((int)line_starts[mid] <= p_position) {
				lo = mid;
			} else {
				hi = mid - 1;
			}
		}
		out->push_back(vformat("%d:%d: %s", (int)lo + 1, p_position - line_starts[lo] + 1, p_message));
		if (offsets_out) {
			offsets_out->push_back(p_position);
		}
	}
};

// ---- Tokenizer ----

class Tokenizer {
	const char32_t *s;
	int n;
	int pos = 0;
	CssTokenList &tokens;
	ErrorSink *errors;

	_FORCE_INLINE_ int32_t peek(int p_offset = 0) const {
		const int i = pos + p_offset;
		return i < n ? (int32_t)s[i] : EOF_CP;
	}
	_FORCE_INLINE_ int32_t at(int p_index) const { return p_index >= 0 && p_index < n ? (int32_t)s[p_index] : EOF_CP; }

	void error(int p_at, const char *p_message) {
		if (errors) {
			errors->add(p_at, p_message);
		}
	}

	// 4.3.8: two code points are a valid escape.
	bool valid_escape(int p_index) const {
		return at(p_index) == '\\' && !_is_newline(at(p_index + 1));
	}

	// 4.3.9: three code points would start an ident sequence.
	bool would_start_ident(int p_index) const {
		const int32_t c = at(p_index);
		if (c == '-') {
			const int32_t c1 = at(p_index + 1);
			return _is_name_start(c1) || c1 == '-' || valid_escape(p_index + 1);
		}
		if (_is_name_start(c)) {
			return true;
		}
		return c == '\\' && valid_escape(p_index);
	}

	// 4.3.10: three code points would start a number.
	bool would_start_number(int p_index) const {
		const int32_t c = at(p_index);
		if (c == '+' || c == '-') {
			const int32_t c1 = at(p_index + 1);
			return _is_digit(c1) || (c1 == '.' && _is_digit(at(p_index + 2)));
		}
		if (c == '.') {
			return _is_digit(at(p_index + 1));
		}
		return _is_digit(c);
	}

	// 4.3.7: after the backslash.
	char32_t consume_escape() {
		const int32_t c = peek();
		if (c == EOF_CP) {
			return REPLACEMENT;
		}
		if (_is_hex(c)) {
			uint32_t value = 0;
			int digits = 0;
			while (digits < 6 && _is_hex(peek())) {
				const int32_t h = peek();
				value = value * 16 + (_is_digit(h) ? h - '0' : (h | 0x20) - 'a' + 10);
				pos++;
				digits++;
			}
			if (_is_ws(peek())) {
				if (peek() == '\r' && peek(1) == '\n') {
					pos++;
				}
				pos++;
			}
			if (value == 0 || (value >= 0xD800 && value <= 0xDFFF) || value > 0x10FFFF) {
				return REPLACEMENT;
			}
			return (char32_t)value;
		}
		pos++;
		return c == 0 ? REPLACEMENT : (char32_t)c;
	}

	// 4.3.11
	String consume_name() {
		// The plain run of name code points in one piece (appending them one at a time grew the string by one each: the tokenizer's
		// biggest cost on a style sheet of ordinary names), then the slow loop for what follows it (an escape, a NUL).
		const int start = pos;
		while (true) {
			const int32_t c = peek();
			if (c == 0 || !_is_name(c)) {
				break;
			}
			pos++;
		}
		String result = String::utf32(Span(s + start, pos - start));
		while (true) {
			const int32_t c = peek();
			if (_is_name(c)) {
				result += c == 0 ? REPLACEMENT : (char32_t)c;
				pos++;
			} else if (valid_escape(pos)) {
				pos++;
				result += consume_escape();
			} else {
				break;
			}
		}
		return result;
	}

	// 4.3.12; returns the number and whether it is an integer. The text it was written as is s[r_start, pos), which only a NUMBER
	// and a PERCENTAGE keep (a dimension throws it away).
	double consume_number(bool &r_integer, int &r_start) {
		const int start = pos;
		r_start = start;
		bool exponent_seen = false;
		r_integer = true;
		if (peek() == '+' || peek() == '-') {
			pos++;
		}
		while (_is_digit(peek())) {
			pos++;
		}
		if (peek() == '.' && _is_digit(peek(1))) {
			pos += 2;
			r_integer = false;
			while (_is_digit(peek())) {
				pos++;
			}
		}
		if (peek() == 'e' || peek() == 'E') {
			const int32_t c1 = peek(1);
			if (_is_digit(c1) || ((c1 == '+' || c1 == '-') && _is_digit(peek(2)))) {
				pos += (c1 == '+' || c1 == '-') ? 3 : 2;
				r_integer = false;
				exponent_seen = true;
				while (_is_digit(peek())) {
					pos++;
				}
			}
		}
		const int length = pos - start;
		css_work_add(g_css_work.number_parses);
		if (!exponent_seen && length < 40) {
			// The ordinary number: parsed from a copy on the stack, the text String::to_float() would have been given.
			char32_t text[40];
			for (int i = 0; i < length; i++) {
				text[i] = s[start + i];
			}
			text[length] = 0;
			return CLAMP(String::to_float(text), -3.4e38, 3.4e38);
		}
		const String repr = String::utf32(Span(s + start, length));
		// String::to_float() adds up the exponent's digits in an int: `1e777777777` overflowed it. Anything past four digits is
		// infinity or zero already, so it is cut to four.
		const int e = MAX(repr.find_char('e'), repr.find_char('E'));
		if (e >= 0) {
			String exponent = repr.substr(e + 1);
			const bool negative = exponent.begins_with("-");
			if (negative || exponent.begins_with("+")) {
				exponent = exponent.substr(1);
			}
			while (exponent.length() > 1 && exponent.begins_with("0")) {
				exponent = exponent.substr(1);
			}
			if (exponent.length() > 4) {
				return CLAMP((repr.substr(0, e) + (negative ? "e-9999" : "e9999")).to_float(), -3.4e38, 3.4e38);
			}
		}
		return CLAMP(repr.to_float(), -3.4e38, 3.4e38); // 1e400 is infinity to strtod; CSS numbers are floats
	}

	// 4.3.5, after the opening quote has been consumed. Returns false for a bad string.
	bool consume_string(char32_t p_ending, String &r_value) {
		while (true) {
			const int32_t c = peek();
			if (c == EOF_CP) {
				error(pos, "unterminated string");
				return true;
			}
			if (c == (int32_t)p_ending) {
				pos++;
				return true;
			}
			if (_is_newline(c)) {
				error(pos, "newline in string");
				return false;
			}
			if (c == '\\') {
				if (peek(1) == EOF_CP) {
					pos++;
				} else if (_is_newline(peek(1))) {
					pos++;
					if (peek() == '\r' && peek(1) == '\n') {
						pos++;
					}
					pos++;
				} else {
					pos++;
					r_value += consume_escape();
				}
				continue;
			}
			r_value += c == 0 ? REPLACEMENT : (char32_t)c;
			pos++;
		}
	}

	void consume_bad_url_remnants() {
		while (true) {
			const int32_t c = peek();
			if (c == EOF_CP) {
				return;
			}
			pos++;
			if (c == ')') {
				return;
			}
			if (c == '\\' && peek() != EOF_CP && !_is_newline(peek())) {
				consume_escape();
			}
		}
	}

	// 4.3.6, after "url(" and the whitespace after it.
	void consume_url(CssToken &r_token) {
		r_token.type = CSS_TOKEN_URL;
		while (_is_ws(peek())) {
			pos++;
		}
		while (true) {
			const int32_t c = peek();
			if (c == ')') {
				pos++;
				return;
			}
			if (c == EOF_CP) {
				error(pos, "unterminated url");
				return;
			}
			if (_is_ws(c)) {
				while (_is_ws(peek())) {
					pos++;
				}
				if (peek() == ')') {
					pos++;
					return;
				}
				if (peek() == EOF_CP) {
					error(pos, "unterminated url");
					return;
				}
				consume_bad_url_remnants();
				r_token.type = CSS_TOKEN_BAD_URL;
				return;
			}
			if (c == '"' || c == '\'' || c == '(' || _is_non_printable(c)) {
				error(pos, "invalid character in url");
				consume_bad_url_remnants();
				r_token.type = CSS_TOKEN_BAD_URL;
				return;
			}
			if (c == '\\') {
				if (valid_escape(pos)) {
					pos++;
					r_token.value += consume_escape();
					continue;
				}
				error(pos, "invalid escape in url");
				consume_bad_url_remnants();
				r_token.type = CSS_TOKEN_BAD_URL;
				return;
			}
			r_token.value += (char32_t)c;
			pos++;
		}
	}

	// 4.3.4
	void consume_ident_like(CssToken &r_token) {
		r_token.value = consume_name();
		if (peek() == '(') {
			pos++;
			if (r_token.value.length() == 3 && r_token.value.to_lower() == "url") {
				int look = pos;
				while (_is_ws(at(look)) && _is_ws(at(look + 1))) {
					look++;
				}
				const int32_t first = at(look);
				const int32_t second = at(look + 1);
				if (first == '"' || first == '\'' || (_is_ws(first) && (second == '"' || second == '\''))) {
					r_token.type = CSS_TOKEN_FUNCTION;
					return;
				}
				r_token.value = String();
				consume_url(r_token);
				return;
			}
			r_token.type = CSS_TOKEN_FUNCTION;
			return;
		}
		r_token.type = CSS_TOKEN_IDENT;
	}

	// 4.3.3
	void consume_numeric(CssToken &r_token) {
		int start = 0;
		r_token.number = consume_number(r_token.number_is_integer, start);
		if (would_start_ident(pos)) {
			r_token.type = CSS_TOKEN_DIMENSION;
			r_token.value = _lower_ascii(consume_name());
		} else if (peek() == '%') {
			const int end = pos;
			pos++;
			r_token.type = CSS_TOKEN_PERCENTAGE;
			r_token.value = String::utf32(Span(s + start, end - start));
		} else {
			r_token.type = CSS_TOKEN_NUMBER;
			r_token.value = String::utf32(Span(s + start, pos - start));
		}
	}

	// 4.3.2; returns false at the end of input.
	bool consume_token() {
		// Comments.
		while (peek() == '/' && peek(1) == '*') {
			const int start = pos;
			pos += 2;
			while (pos < n && !(s[pos] == '*' && pos + 1 < n && s[pos + 1] == '/')) {
				pos++;
			}
			if (pos >= n) {
				error(start, "unterminated comment");
			} else {
				pos += 2;
			}
		}

		CssToken token;
		token.span.begin = pos;
		const int32_t c = peek();
		if (c == EOF_CP) {
			token.type = CSS_TOKEN_EOF;
			token.span.end = pos;
			tokens.push_back(token);
			return false;
		}

		if (_is_ws(c)) {
			while (_is_ws(peek())) {
				pos++;
			}
			token.type = CSS_TOKEN_WHITESPACE;
		} else if (c == '"' || c == '\'') {
			pos++;
			token.type = consume_string((char32_t)c, token.value) ? CSS_TOKEN_STRING : CSS_TOKEN_BAD_STRING;
		} else if (c == '#') {
			pos++;
			if (_is_name(peek()) || valid_escape(pos)) {
				token.type = CSS_TOKEN_HASH;
				token.hash_is_id = would_start_ident(pos);
				token.value = consume_name();
			} else {
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string('#');
			}
		} else if (c == '(') {
			pos++;
			token.type = CSS_TOKEN_OPEN_PAREN;
		} else if (c == ')') {
			pos++;
			token.type = CSS_TOKEN_CLOSE_PAREN;
		} else if (c == ',') {
			pos++;
			token.type = CSS_TOKEN_COMMA;
		} else if (c == ':') {
			pos++;
			token.type = CSS_TOKEN_COLON;
		} else if (c == ';') {
			pos++;
			token.type = CSS_TOKEN_SEMICOLON;
		} else if (c == '[') {
			pos++;
			token.type = CSS_TOKEN_OPEN_SQUARE;
		} else if (c == ']') {
			pos++;
			token.type = CSS_TOKEN_CLOSE_SQUARE;
		} else if (c == '{') {
			pos++;
			token.type = CSS_TOKEN_OPEN_CURLY;
		} else if (c == '}') {
			pos++;
			token.type = CSS_TOKEN_CLOSE_CURLY;
		} else if (c == '+' || c == '.') {
			if (would_start_number(pos)) {
				consume_numeric(token);
			} else {
				pos++;
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string((char32_t)c);
			}
		} else if (c == '-') {
			if (would_start_number(pos)) {
				consume_numeric(token);
			} else if (peek(1) == '-' && peek(2) == '>') {
				pos += 3;
				token.type = CSS_TOKEN_CDC;
			} else if (would_start_ident(pos)) {
				consume_ident_like(token);
			} else {
				pos++;
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string('-');
			}
		} else if (c == '<') {
			if (peek(1) == '!' && peek(2) == '-' && peek(3) == '-') {
				pos += 4;
				token.type = CSS_TOKEN_CDO;
			} else {
				pos++;
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string('<');
			}
		} else if (c == '@') {
			if (would_start_ident(pos + 1)) {
				pos++;
				token.type = CSS_TOKEN_AT_KEYWORD;
				token.value = consume_name();
			} else {
				pos++;
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string('@');
			}
		} else if (c == '\\') {
			if (valid_escape(pos)) {
				consume_ident_like(token);
			} else {
				error(pos, "invalid escape");
				pos++;
				token.type = CSS_TOKEN_DELIM;
				token.value = _delimiter_string('\\');
			}
		} else if (_is_digit(c)) {
			consume_numeric(token);
		} else if (_is_name_start(c)) {
			consume_ident_like(token);
		} else {
			pos++;
			token.type = CSS_TOKEN_DELIM;
			token.value = _delimiter_string((char32_t)c);
		}
		token.span.end = pos;
		tokens.push_back(std::move(token));
		return true;
	}

public:
	Tokenizer(const String &p_source, CssTokenList &r_tokens, ErrorSink *p_errors) :
			s(p_source.get_data()), n(p_source.length()), tokens(r_tokens), errors(p_errors) {}

	void run() {
		const int before = tokens.size();
		while (consume_token()) {
		}
		css_work_add(g_css_work.tokenize_runs);
		css_work_add(g_css_work.tokens_made, (uint64_t)(tokens.size() - before));
	}
};

// ---- Parser ----

static _FORCE_INLINE_ CssTokenType _closer_of(CssTokenType p_open) {
	switch (p_open) {
		case CSS_TOKEN_OPEN_CURLY:
			return CSS_TOKEN_CLOSE_CURLY;
		case CSS_TOKEN_OPEN_SQUARE:
			return CSS_TOKEN_CLOSE_SQUARE;
		default:
			return CSS_TOKEN_CLOSE_PAREN; // '(' and functions.
	}
}

static _FORCE_INLINE_ bool _is_opener(CssTokenType p_type) {
	return p_type == CSS_TOKEN_OPEN_CURLY || p_type == CSS_TOKEN_OPEN_SQUARE || p_type == CSS_TOKEN_OPEN_PAREN || p_type == CSS_TOKEN_FUNCTION;
}

static _FORCE_INLINE_ bool _is_closer(CssTokenType p_type) {
	return p_type == CSS_TOKEN_CLOSE_CURLY || p_type == CSS_TOKEN_CLOSE_SQUARE || p_type == CSS_TOKEN_CLOSE_PAREN;
}

// The closers a scan is waiting for, innermost last. Blocks nest to 32 levels in a stylesheet that is parsed, and almost always to 3 or 4 in a
// scan: the first 32 live in the object, so a scan makes no heap block (only a deeper one does).
class CloserStack {
	CssTokenType inline_items[32];
	LocalVector<CssTokenType> overflow;
	uint32_t count = 0;

public:
	_FORCE_INLINE_ bool is_empty() const { return count == 0; }
	_FORCE_INLINE_ void push(CssTokenType p_type) {
		if (count < 32) {
			inline_items[count] = p_type;
		} else {
			overflow.push_back(p_type);
		}
		count++;
	}
	_FORCE_INLINE_ CssTokenType top() const { return count <= 32 ? inline_items[count - 1] : overflow[count - 33]; }
	_FORCE_INLINE_ void pop() {
		if (count > 32) {
			overflow.resize(count - 33);
		}
		count--;
	}
};

class StyleSheetParser {
	CssStyleSheetData &sheet;
	const CssTokenList &tokens;
	const CssToken *T;
	int count; // Excluding the final EOF token.
	ErrorSink &errors;
	int source_length;
	// Limits (dom/html_limits.h): rules past the cap and blocks nested deeper than the cap are skipped, with one error each.
	int32_t max_rules = INT32_MAX;
	static constexpr int MAX_NESTING = 32;
	int nest_depth = 0;
	bool imports_seen = false; // an @layer statement may only come before the first @import
	bool imports_allowed = true; // @import is valid only before every other rule, @charset and @layer statements aside
	bool warned_rules = false;
	bool warned_nesting = false;

	struct NestScope {
		int &depth;
		NestScope(int &p_depth) :
				depth(p_depth) { depth++; }
		~NestScope() { depth--; }
	};

	// The index after the rule that starts at i, without parsing it.
	int skip_rule(int i, int p_end, bool p_at_rule) const {
		const int stop = scan_prelude(p_at_rule ? i + 1 : i, p_end, p_at_rule);
		if (stop >= p_end) {
			return p_end;
		}
		if (T[stop].type != CSS_TOKEN_OPEN_CURLY) {
			return stop + 1;
		}
		const int close = find_block_end(stop, p_end);
		return close < p_end ? close + 1 : p_end;
	}

	// True when the rule at i must not be parsed (too many rules, or nested too deep); says so once.
	bool refuse_rule(int i) {
		if (nest_depth >= MAX_NESTING) {
			if (!warned_nesting) {
				warned_nesting = true;
				errors.add(begin_of(i), vformat("rules nested more than %d levels deep are ignored", MAX_NESTING));
			}
			return true;
		}
		if (sheet.rules.size() >= max_rules) {
			if (!warned_rules) {
				warned_rules = true;
				errors.add(begin_of(i), vformat("the stylesheet has more than %d rules (html_ui/limits/max_style_rules), the rest are ignored", max_rules));
			}
			return true;
		}
		return false;
	}

	_FORCE_INLINE_ int begin_of(int p_token) const { return T[p_token].span.begin; }
	_FORCE_INLINE_ int end_of(int p_token) const { return T[p_token].span.end; }

	int skip_ws(int i, int p_end) const {
		while (i < p_end && T[i].type == CSS_TOKEN_WHITESPACE) {
			i++;
		}
		return i;
	}

	// The tokens [i, p_end) without leading and trailing whitespace.
	void trim(int &r_begin, int &r_end) const {
		while (r_begin < r_end && T[r_begin].type == CSS_TOKEN_WHITESPACE) {
			r_begin++;
		}
		while (r_end > r_begin && T[r_end - 1].type == CSS_TOKEN_WHITESPACE) {
			r_end--;
		}
	}

	// Index of the token that ends the block opened at p_open, or p_end when the input ends first.
	int find_block_end(int p_open, int p_end) const {
		CloserStack expected;
		expected.push(_closer_of(T[p_open].type));
		for (int j = p_open + 1; j < p_end; j++) {
			const CssTokenType type = T[j].type;
			if (_is_opener(type)) {
				expected.push(_closer_of(type));
			} else if (_is_closer(type) && type == expected.top()) {
				expected.pop();
				if (expected.is_empty()) {
					return j;
				}
			}
		}
		return p_end;
	}

	// The first '{' (or, when p_stop_at_semicolon, ';') outside any nested block from i on; p_end if there is none.
	int scan_prelude(int i, int p_end, bool p_stop_at_semicolon) const {
		CloserStack expected;
		for (int j = i; j < p_end; j++) {
			const CssTokenType type = T[j].type;
			if (expected.is_empty()) {
				if (type == CSS_TOKEN_OPEN_CURLY || (p_stop_at_semicolon && type == CSS_TOKEN_SEMICOLON)) {
					return j;
				}
			}
			if (_is_opener(type)) {
				expected.push(_closer_of(type));
			} else if (_is_closer(type) && !expected.is_empty() && type == expected.top()) {
				expected.pop();
			}
		}
		return p_end;
	}

	// The ';' ending a declaration that starts at i, or p_end.
	int declaration_end(int i, int p_end) const {
		CloserStack expected;
		for (int j = i; j < p_end; j++) {
			const CssTokenType type = T[j].type;
			if (expected.is_empty() && type == CSS_TOKEN_SEMICOLON) {
				return j;
			}
			if (_is_opener(type)) {
				expected.push(_closer_of(type));
			} else if (_is_closer(type) && !expected.is_empty() && type == expected.top()) {
				expected.pop();
			}
		}
		return p_end;
	}

	// 5.4.5/CSS Nesting: does the item starting at i read as `ident : value`, rather than as a nested rule `a:hover { }`?
	bool looks_like_declaration(int i, int p_end) const {
		if (T[i].type != CSS_TOKEN_IDENT) {
			return false;
		}
		const int colon = skip_ws(i + 1, p_end);
		if (colon >= p_end || T[colon].type != CSS_TOKEN_COLON) {
			return false;
		}
		if (T[i].value.begins_with("--")) {
			return true;
		}
		// A '{' before the ';' makes it a rule.
		const int stop = scan_prelude(colon + 1, p_end, true);
		return stop >= p_end || T[stop].type != CSS_TOKEN_OPEN_CURLY;
	}

	static bool is_important(const CssToken &p_ident, const CssToken &p_bang) {
		return p_bang.type == CSS_TOKEN_DELIM && p_bang.value == "!" && p_ident.type == CSS_TOKEN_IDENT && p_ident.value.to_lower() == "important";
	}

	// Parses the declaration in tokens [i, p_end) (p_semicolon: the index of the ';' that ended it, or -1).
	bool parse_declaration(int i, int p_end, int p_semicolon, Vector<CssDeclaration> &r_out) {
		const int name_token = i;
		int j = skip_ws(i + 1, p_end);
		if (T[name_token].type != CSS_TOKEN_IDENT || j >= p_end || T[j].type != CSS_TOKEN_COLON) {
			errors.add(begin_of(name_token), "expected a property declaration");
			return false;
		}
		int value_begin = j + 1;
		int value_end = p_end;
		trim(value_begin, value_end);

		bool important = false;
		if (value_end - value_begin >= 2) {
			int k = value_end - 1;
			if (T[k].type == CSS_TOKEN_IDENT) {
				int bang = k - 1;
				while (bang >= value_begin && T[bang].type == CSS_TOKEN_WHITESPACE) {
					bang--;
				}
				if (bang >= value_begin && is_important(T[k], T[bang])) {
					important = true;
					value_end = bang;
					trim(value_begin, value_end);
				}
			}
		}

		CssDeclaration decl;
		const bool custom = T[name_token].value.begins_with("--");
		decl.name = StringName(custom || !_may_need_lowering(T[name_token].value) ? T[name_token].value : T[name_token].value.to_lower());
		if (value_begin >= value_end && !custom) {
			errors.add(begin_of(name_token), "expected a value for '" + String(decl.name) + "'");
			return false;
		}
		decl.important = important;
		if (value_end > value_begin) {
			decl.value.resize(value_end - value_begin); // one block, not one growth per token
			CssToken *out = decl.value.ptrw();
			for (int k = value_begin; k < value_end; k++) {
				out[k - value_begin] = T[k];
			}
		}
		decl.span.begin = begin_of(name_token);
		if (p_semicolon >= 0) {
			decl.span.end = end_of(p_semicolon);
		} else {
			int last = p_end;
			while (last > name_token && T[last - 1].type == CSS_TOKEN_WHITESPACE) {
				last--;
			}
			decl.span.end = end_of(last - 1);
		}
		if (value_begin < value_end) {
			decl.value_span.begin = begin_of(value_begin);
			decl.value_span.end = end_of(value_end - 1);
		} else {
			decl.value_span.begin = decl.value_span.end = end_of(j);
		}
		r_out.push_back(std::move(decl));
		return true;
	}

	// The declarations (and, with p_nested != nullptr, the nested rules) in a block's tokens [i, p_end).
	// p_self is the style rule's own resolved selector list when the block belongs to one.
	void parse_block_contents(int i, int p_end, Vector<CssDeclaration> &r_declarations, Vector<int> *r_nested, const SelectorList *p_self) {
		while (i < p_end) {
			const CssTokenType type = T[i].type;
			if (type == CSS_TOKEN_WHITESPACE || type == CSS_TOKEN_SEMICOLON) {
				i++;
				continue;
			}
			if (type == CSS_TOKEN_AT_KEYWORD) {
				if (r_nested) {
					i = parse_at_rule(i, p_end, p_self, *r_nested);
				} else {
					errors.add(begin_of(i), "at-rules are not allowed here");
					const int stop = scan_prelude(i + 1, p_end, true);
					i = stop < p_end && T[stop].type == CSS_TOKEN_OPEN_CURLY ? find_block_end(stop, p_end) + 1 : stop + 1;
				}
				continue;
			}
			if (looks_like_declaration(i, p_end)) {
				const int de = declaration_end(i, p_end);
				parse_declaration(i, de, de < p_end ? de : -1, r_declarations);
				i = de + 1;
				continue;
			}
			if (r_nested) {
				const int stop = scan_prelude(i, p_end, true);
				if (stop < p_end && T[stop].type == CSS_TOKEN_OPEN_CURLY) {
					i = parse_qualified_rule(i, p_end, p_self, *r_nested);
					continue;
				}
			}
			// Neither: skip to the next ';'.
			errors.add(begin_of(i), "expected a property declaration");
			i = declaration_end(i, p_end) + 1;
		}
	}

	int new_rule() {
		sheet.rules.push_back(CssRule());
		return sheet.rules.size() - 1;
	}

	// Block span for the block opened at p_open and closed at p_close (p_close == p_end for an unterminated block).
	SourceSpan block_span(int p_open, int p_close, int p_end) const {
		SourceSpan s;
		s.begin = begin_of(p_open);
		s.end = p_close < p_end ? end_of(p_close) : (p_end > p_open ? end_of(p_end - 1) : end_of(p_open));
		return s;
	}

	// A qualified rule, here always a style rule: prelude { block }. Returns the index after it.
	int parse_qualified_rule(int i, int p_end, const SelectorList *p_parent, Vector<int> &r_out) {
		if (refuse_rule(i)) {
			return skip_rule(i, p_end, false);
		}
		NestScope nest(nest_depth);
		const int stop = scan_prelude(i, p_end, false);
		int prelude_begin = i;
		int prelude_end = stop;
		trim(prelude_begin, prelude_end);
		if (stop >= p_end) {
			errors.add(begin_of(i), "unexpected end of input in a rule, expected '{'");
			return p_end;
		}
		const int close = find_block_end(stop, p_end);
		if (close >= p_end) {
			errors.add(end_of(p_end - 1), "unclosed block, expected '}'");
		}
		const int after = close < p_end ? close + 1 : p_end;

		CssRule rule;
		rule.type = CSS_RULE_STYLE;
		if (prelude_begin >= prelude_end) {
			errors.add(begin_of(stop), "a rule needs a selector");
			CssDroppedRule dropped;
			dropped.span.begin = begin_of(stop);
			dropped.span.end = block_span(stop, close, p_end).end;
			dropped.prelude_span.begin = dropped.prelude_span.end = begin_of(stop);
			dropped.block_span = block_span(stop, close, p_end);
			sheet.dropped_rules.push_back(dropped);
			return after;
		}
		if (!css_parse_selector_list_range(tokens, prelude_begin, prelude_end, rule.selectors, p_parent)) {
			if (const int32_t too_complex = css_selector_complexity_failure()) {
				errors.add(begin_of(prelude_begin), vformat("invalid selector: it has more than %d parts (html_ui/limits/max_selector_complexity), so the rule is ignored. Split it into shorter selectors, or put a class on the element and select on that.", too_complex));
			} else {
				errors.add(begin_of(prelude_begin), "invalid selector, rule ignored. Check the spelling of the selector, its brackets and its pseudo-classes.");
			}
			CssDroppedRule dropped;
			dropped.span.begin = begin_of(prelude_begin);
			dropped.span.end = block_span(stop, close, p_end).end;
			dropped.prelude_span.begin = begin_of(prelude_begin);
			dropped.prelude_span.end = end_of(prelude_end - 1);
			dropped.block_span = block_span(stop, close, p_end);
			sheet.dropped_rules.push_back(dropped);
			return after;
		}
		rule.span.begin = begin_of(prelude_begin);
		rule.span.end = block_span(stop, close, p_end).end;
		rule.prelude_span.begin = begin_of(prelude_begin);
		rule.prelude_span.end = end_of(prelude_end - 1);
		rule.block_span = block_span(stop, close, p_end);

		const int index = new_rule();
		parse_block_contents(stop + 1, close, rule.declarations, &rule.nested_rules, &rule.selectors);
		sheet.rules.write[index] = std::move(rule);
		r_out.push_back(index);
		return after;
	}

	// The rules of a rule list in tokens [i, p_end), appended to r_out.
	void parse_rule_list(int i, int p_end, bool p_top_level, Vector<int> &r_out) {
		while (i < p_end) {
			const CssTokenType type = T[i].type;
			if (type == CSS_TOKEN_WHITESPACE || ((type == CSS_TOKEN_CDO || type == CSS_TOKEN_CDC) && p_top_level)) {
				i++;
				continue;
			}
			if (type == CSS_TOKEN_AT_KEYWORD) {
				const String at = T[i].value.to_lower();
				const int before = r_out.size();
				i = parse_at_rule(i, p_end, nullptr, r_out);
				if (p_top_level && at == "import" && r_out.size() > before) {
					imports_seen = true;
				}
				if (p_top_level && at != "import" && at != "charset") {
					// An @layer statement (a list of names, no block) does not end the place for @import; a layer block does.
					const bool layer_statement = at == "layer" && r_out.size() > before && sheet.rules[r_out[r_out.size() - 1]].type == CSS_RULE_LAYER && !sheet.rules[r_out[r_out.size() - 1]].at().layer_names.is_empty();
					imports_allowed = imports_allowed && layer_statement && !imports_seen;
				}
			} else if (type == CSS_TOKEN_SEMICOLON) {
				i++; // Stray ';'.
			} else {
				i = parse_qualified_rule(i, p_end, nullptr, r_out);
				imports_allowed = imports_allowed && !p_top_level;
			}
		}
	}

	// @keyframes block: `<selector> { declarations }` items.
	void parse_keyframes(int i, int p_end, Vector<CssKeyframe> &r_keyframes) {
		while (i < p_end) {
			if (T[i].type == CSS_TOKEN_WHITESPACE || T[i].type == CSS_TOKEN_SEMICOLON) {
				i++;
				continue;
			}
			const int stop = scan_prelude(i, p_end, false);
			if (stop >= p_end) {
				errors.add(begin_of(i), "unexpected end of input in @keyframes");
				return;
			}
			const int close = find_block_end(stop, p_end);
			const int after = close < p_end ? close + 1 : p_end;

			CssKeyframe keyframe;
			bool valid = true;
			int part_begin = i;
			for (int j = i; j <= stop && valid; j++) {
				if (j == stop || T[j].type == CSS_TOKEN_COMMA) {
					int b = part_begin, e = j;
					trim(b, e);
					if (e - b == 1 && T[b].type == CSS_TOKEN_IDENT && T[b].value.to_lower() == "from") {
						keyframe.offsets.push_back(0.0f);
					} else if (e - b == 1 && T[b].type == CSS_TOKEN_IDENT && T[b].value.to_lower() == "to") {
						keyframe.offsets.push_back(1.0f);
					} else if (e - b == 1 && T[b].type == CSS_TOKEN_PERCENTAGE && T[b].number >= 0.0 && T[b].number <= 100.0) {
						keyframe.offsets.push_back((float)(T[b].number / 100.0));
					} else {
						valid = false;
					}
					part_begin = j + 1;
				}
			}
			if (!valid) {
				errors.add(begin_of(i), "invalid keyframe selector, keyframe ignored");
			} else {
				int b = i, e = stop;
				trim(b, e);
				keyframe.span.begin = begin_of(b);
				keyframe.span.end = block_span(stop, close, p_end).end;
				parse_block_contents(stop + 1, close, keyframe.declarations, nullptr, nullptr);
				r_keyframes.push_back(keyframe);
			}
			i = after;
		}
	}

	static bool is_conditional_group(const String &p_name) {
		return p_name == "media" || p_name == "container" || p_name == "supports" || p_name == "starting-style";
	}

	// A layer name: identifiers joined by '.' with nothing between (`framework.base`), from tokens [p_begin, p_end) with the
	// whitespace around trimmed. Empty when it is not one.
	String layer_name_in(int p_begin, int p_end) const {
		trim(p_begin, p_end);
		String name;
		bool want_ident = true;
		for (int k = p_begin; k < p_end; k++) {
			if (want_ident && T[k].type == CSS_TOKEN_IDENT) {
				name += T[k].value;
				want_ident = false;
			} else if (!want_ident && T[k].type == CSS_TOKEN_DELIM && T[k].value == ".") {
				name += ".";
				want_ident = true;
			} else {
				return String();
			}
		}
		return want_ident ? String() : name;
	}

	// `@layer a, b.c;` or an @import's layer list: the comma separated layer names of tokens [p_begin, p_end), false when one is invalid.
	bool layer_names_in(int p_begin, int p_end, Vector<String> &r_names) const {
		int part = p_begin;
		for (int k = p_begin; k <= p_end; k++) {
			if (k == p_end || T[k].type == CSS_TOKEN_COMMA) {
				const String n = layer_name_in(part, k);
				if (n.is_empty()) {
					return false;
				}
				r_names.push_back(n);
				part = k + 1;
			}
		}
		return true;
	}

	// An at-rule. p_parent: the enclosing style rule's selectors for an at-rule nested in one. Returns the index after it.
	int parse_at_rule(int i, int p_end, const SelectorList *p_parent, Vector<int> &r_out) {
		if (refuse_rule(i)) {
			return skip_rule(i, p_end, true);
		}
		NestScope nest(nest_depth);
		const String name = T[i].value.to_lower();
		const int stop = scan_prelude(i + 1, p_end, true);
		int prelude_begin = i + 1;
		int prelude_end = stop;
		trim(prelude_begin, prelude_end);

		const bool has_block = stop < p_end && T[stop].type == CSS_TOKEN_OPEN_CURLY;
		int close = stop;
		if (has_block) {
			close = find_block_end(stop, p_end);
			if (close >= p_end) {
				errors.add(end_of(p_end - 1), "unclosed block, expected '}'");
			}
		}
		int after = has_block ? (close < p_end ? close + 1 : p_end) : (stop < p_end ? stop + 1 : p_end);

		CssRule rule;
		CssAtRuleFields &at = rule.at_mut();
		at.at_name = StringName(name);
		rule.span.begin = begin_of(i);
		if (has_block) {
			rule.block_span = block_span(stop, close, p_end);
			rule.span.end = rule.block_span.end;
		} else {
			rule.span.end = stop < p_end ? end_of(stop) : (p_end > i ? end_of(p_end - 1) : end_of(i));
		}
		if (prelude_begin < prelude_end) {
			rule.prelude_span.begin = begin_of(prelude_begin);
			rule.prelude_span.end = end_of(prelude_end - 1);
			for (int k = prelude_begin; k < prelude_end; k++) {
				at.prelude.push_back(T[k]);
			}
		} else {
			rule.prelude_span.begin = rule.prelude_span.end = end_of(i);
		}

		const int body_end = has_block ? close : stop;
		bool keep = true;
		const int index = new_rule();

		if (name == "layer" && !has_block) {
			rule.type = CSS_RULE_LAYER;
			if (!layer_names_in(prelude_begin, prelude_end, at.layer_names) || p_parent) {
				errors.add(begin_of(i), "@layer needs a list of layer names");
				keep = false;
			}
		} else if (name == "scope" && has_block) {
			rule.type = CSS_RULE_SCOPE;
			// `(<start>)? (to (<end>))?`; the rules inside are nested in `:where(:scope)`, so a selector that does not name :scope or & is
			// read as a descendant of the scoping root with no specificity from it (CSS Cascade 6, section 2.5).
			// Nested in a style rule, the prelude's selectors are relative to it: `.card { @scope (.in) {} }` is the roots `.card .in`, and
			// `&` in them is `.card`. Chrome 159 gives a prelude-less @scope in a style rule no root at all, and so do we.
			int k = prelude_begin;
			auto group = [&](int &r_from, SelectorList &r_list) {
				if (r_from >= prelude_end || T[r_from].type != CSS_TOKEN_OPEN_PAREN) {
					return false;
				}
				int depth = 0, close_at = -1;
				for (int j = r_from; j < prelude_end; j++) {
					if (_is_opener(T[j].type)) {
						depth++;
					} else if (_is_closer(T[j].type)) {
						depth--;
						if (depth == 0) {
							close_at = j;
							break;
						}
					}
				}
				if (close_at < 0 || !css_parse_selector_list_range(tokens, r_from + 1, close_at, r_list, p_parent)) {
					return false;
				}
				r_from = close_at + 1;
				while (r_from < prelude_end && T[r_from].type == CSS_TOKEN_WHITESPACE) {
					r_from++;
				}
				return true;
			};
			bool ok = true;
			if (k < prelude_end) {
				if (T[k].type == CSS_TOKEN_OPEN_PAREN) {
					ok = group(k, at.scope_start);
				}
				if (ok && k < prelude_end) {
					ok = T[k].type == CSS_TOKEN_IDENT && T[k].value.to_lower() == "to";
					if (ok) {
						k++;
						while (k < prelude_end && T[k].type == CSS_TOKEN_WHITESPACE) {
							k++;
						}
						ok = group(k, at.scope_end) && k >= prelude_end;
						at.has_scope_end = ok;
					}
				}
			}
			if (ok && p_parent && at.scope_start.selectors.is_empty()) {
				css_parse_selector_list(":not(*)", at.scope_start); // no root: nothing is in the scope
			}
			if (!ok) {
				errors.add(begin_of(i), "@scope needs (<start>) and optionally to (<end>)");
				keep = false;
			} else {
				SelectorList scope_root;
				css_parse_selector_list(":where(:scope)", scope_root);
				CssRule inner;
				inner.type = CSS_RULE_STYLE;
				inner.span = rule.block_span;
				inner.block_span = rule.block_span;
				css_make_nesting_selector(scope_root, inner.selectors);
				inner.selectors.scope_root = true;
				const int inner_index = new_rule();
				parse_block_contents(stop + 1, body_end, inner.declarations, &inner.nested_rules, &inner.selectors);
				sheet.rules.write[inner_index] = inner;
				at.child_rules.push_back(inner_index);
			}
		} else if (name == "view-transition") {
			rule.type = CSS_RULE_VIEW_TRANSITION;
			if (!has_block) {
				errors.add(begin_of(i), "@view-transition needs a block");
				keep = false;
			} else {
				parse_block_contents(stop + 1, body_end, rule.declarations, nullptr, nullptr);
			}
		} else if (is_conditional_group(name) || (name == "layer" && has_block)) {
			rule.type = name == "media" ? CSS_RULE_MEDIA : (name == "container" ? CSS_RULE_CONTAINER : (name == "layer" ? CSS_RULE_LAYER : (name == "starting-style" ? CSS_RULE_STARTING_STYLE : CSS_RULE_SUPPORTS)));
			if (name == "layer") {
				at.name = layer_name_in(prelude_begin, prelude_end); // Empty: an anonymous layer.
				if (prelude_begin < prelude_end && at.name.is_empty()) {
					errors.add(begin_of(i), "@layer needs a valid layer name");
					keep = false;
				}
			}
			if (!keep) {
			} else if (!has_block) {
				errors.add(begin_of(i), "@" + name + " needs a block");
				keep = false;
			} else {
				if (rule.type == CSS_RULE_CONTAINER && !at.prelude.is_empty()) {
					// <container-name>? <container-condition>
					const CssToken &first = at.prelude[0];
					if (first.type == CSS_TOKEN_IDENT && first.value.to_lower() != "not") {
						int next = 1;
						while (next < at.prelude.size() && at.prelude[next].type == CSS_TOKEN_WHITESPACE) {
							next++;
						}
						if (next < at.prelude.size() && next > 1 && (at.prelude[next].type == CSS_TOKEN_OPEN_PAREN || at.prelude[next].type == CSS_TOKEN_FUNCTION)) {
							at.name = first.value;
						}
					}
				}
				if (p_parent) {
					// Declarations directly in the block apply to the parent rule's element: a synthetic `&` rule holds them.
					CssRule inner;
					inner.type = CSS_RULE_STYLE;
					inner.span = rule.block_span;
					inner.block_span = rule.block_span;
					css_make_nesting_selector(*p_parent, inner.selectors);
					const int inner_index = new_rule();
					parse_block_contents(stop + 1, body_end, inner.declarations, &inner.nested_rules, &inner.selectors);
					sheet.rules.write[inner_index] = inner;
					at.child_rules.push_back(inner_index);
				} else {
					parse_rule_list(stop + 1, body_end, false, at.child_rules);
				}
			}
		} else if (name == "keyframes" || name == "-webkit-keyframes") {
			rule.type = CSS_RULE_KEYFRAMES;
			if (!has_block || at.prelude.size() != 1 || (at.prelude[0].type != CSS_TOKEN_IDENT && at.prelude[0].type != CSS_TOKEN_STRING)) {
				errors.add(begin_of(i), "@keyframes needs a name and a block");
				keep = false;
			} else {
				at.name = at.prelude[0].value;
				parse_keyframes(stop + 1, body_end, at.keyframes);
			}
		} else if (name == "font-face") {
			rule.type = CSS_RULE_FONT_FACE;
			if (!has_block) {
				errors.add(begin_of(i), "@font-face needs a block");
				keep = false;
			} else {
				parse_block_contents(stop + 1, body_end, rule.declarations, nullptr, nullptr);
			}
		} else if (name == "property") {
			rule.type = CSS_RULE_PROPERTY;
			if (!has_block || at.prelude.size() != 1 || at.prelude[0].type != CSS_TOKEN_IDENT || !at.prelude[0].value.begins_with("--")) {
				errors.add(begin_of(i), "@property needs a custom property name and a block");
				keep = false;
			} else {
				at.name = at.prelude[0].value;
				parse_block_contents(stop + 1, body_end, rule.declarations, nullptr, nullptr);
			}
		} else if (name == "counter-style") {
			rule.type = CSS_RULE_COUNTER_STYLE;
			if (!has_block || at.prelude.size() != 1 || at.prelude[0].type != CSS_TOKEN_IDENT) {
				errors.add(begin_of(i), "@counter-style needs a name and a block");
				keep = false;
			} else {
				at.name = at.prelude[0].value;
				parse_block_contents(stop + 1, body_end, rule.declarations, nullptr, nullptr);
			}
		} else if (name == "position-try") {
			rule.type = CSS_RULE_POSITION_TRY;
			if (!has_block || at.prelude.size() != 1 || at.prelude[0].type != CSS_TOKEN_IDENT || !at.prelude[0].value.begins_with("--")) {
				errors.add(begin_of(i), "@position-try needs a dashed name and a block");
				keep = false;
			} else {
				at.name = at.prelude[0].value;
				parse_block_contents(stop + 1, body_end, rule.declarations, nullptr, nullptr);
			}
		} else if (name == "import") {
			rule.type = CSS_RULE_IMPORT;
			// CSS Cascade 5: @import [ <url> | <string> ] [ layer | layer(<layer-name>) ]? [ supports(...) ]? <media-query-list>? ;
			// The url, then the layer, then the supports condition, in that order, each once; what follows is the media query list (an
			// invalid one makes the import match nothing, see StyleEngine::Impl::import_conditions_match). A rule that comes after
			// other rules, sits inside another rule, has a block, or names an invalid layer is dropped, as Chrome does.
			const int pn = at.prelude.size();
			int k = 0;
			if (has_block || pn == 0) {
				errors.add(begin_of(i), "@import needs a url or a string");
				keep = false;
			} else if (!imports_allowed || p_parent || nest_depth > 1) {
				errors.add(begin_of(i), "@import must come before every rule except @charset and @layer statements");
				keep = false;
			} else if (at.prelude[0].type == CSS_TOKEN_URL || at.prelude[0].type == CSS_TOKEN_STRING) {
				at.name = at.prelude[0].value;
				k = 1;
			} else if (at.prelude[0].type == CSS_TOKEN_FUNCTION && at.prelude[0].value.to_lower() == "url") {
				// url("...") with a quoted string: the argument is the next token.
				int depth = 0;
				for (; k < pn; k++) {
					if (at.prelude[k].type == CSS_TOKEN_FUNCTION || at.prelude[k].type == CSS_TOKEN_OPEN_PAREN) {
						depth++;
					} else if (at.prelude[k].type == CSS_TOKEN_CLOSE_PAREN && --depth == 0) {
						k++;
						break;
					} else if (depth == 1 && at.prelude[k].type == CSS_TOKEN_STRING && at.name.is_empty()) {
						at.name = at.prelude[k].value;
					}
				}
			} else {
				errors.add(begin_of(i), "@import needs a url or a string");
				keep = false;
			}
			if (keep) {
				while (k < pn && at.prelude[k].type == CSS_TOKEN_WHITESPACE) {
					k++;
				}
				// `layer` or `layer(name)` right after the url: the imported sheet's rules go into that layer.
				if (k < pn && at.prelude[k].type == CSS_TOKEN_IDENT && at.prelude[k].value.to_lower() == "layer") {
					at.import_has_layer = true;
				} else if (k < pn && at.prelude[k].type == CSS_TOKEN_FUNCTION && at.prelude[k].value.to_lower() == "layer") {
					int close_at = k + 1;
					while (close_at < pn && at.prelude[close_at].type != CSS_TOKEN_CLOSE_PAREN) {
						close_at++;
					}
					const String layer = layer_name_in(prelude_begin + k + 1, prelude_begin + close_at);
					if (layer.is_empty()) {
						errors.add(begin_of(i), "@import layer() needs a layer name");
						keep = false;
					} else {
						at.import_has_layer = true;
						at.import_layer = layer;
					}
				}
			}
		} else {
			rule.type = CSS_RULE_UNKNOWN_AT;
		}

		if (keep) {
			sheet.rules.write[index] = std::move(rule);
			r_out.push_back(index);
		} else {
			// Every rejection happens before any child rule is parsed, so the reserved slot is the last one.
			CssDroppedRule dropped;
			dropped.span = rule.span;
			dropped.prelude_span = rule.prelude_span;
			dropped.block_span = rule.block_span;
			dropped.at_rule = true;
			dropped.at_name = at.at_name;
			sheet.dropped_rules.push_back(dropped);
			sheet.rules.resize(index);
		}
		return after;
	}

public:
	StyleSheetParser(CssStyleSheetData &r_sheet, const CssTokenList &p_tokens, ErrorSink &p_errors) :
			sheet(r_sheet), tokens(p_tokens), T(p_tokens.ptr()), count(p_tokens.size() - 1), errors(p_errors), source_length(r_sheet.source.length()) {}

	void set_max_rules(int32_t p_max) { max_rules = p_max; }
	void parse() {
		parse_rule_list(0, count, true, sheet.top_level);
	}

	void parse_declarations(Vector<CssDeclaration> &r_out) {
		parse_block_contents(0, count, r_out, nullptr, nullptr);
	}
};

} // namespace

void css_tokenize(const String &p_source, CssTokenList &r_tokens) {
	r_tokens.clear();
	Tokenizer tokenizer(p_source, r_tokens, nullptr);
	tokenizer.run();
}

void css_parse_stylesheet(const String &p_source, CssStyleSheetData &r_sheet, const Limits *p_limits) {
	r_sheet.source = p_source;
	r_sheet.rules.clear();
	r_sheet.top_level.clear();
	r_sheet.errors.clear();
	r_sheet.error_offsets.clear();
	r_sheet.dropped_rules.clear();

	ErrorSink errors;
	errors.source = p_source.get_data();
	errors.length = p_source.length();
	errors.out = &r_sheet.errors;
	errors.offsets_out = &r_sheet.error_offsets;

	const Limits limits = p_limits ? *p_limits : Limits::from_project_settings();
	if (limits.max_stylesheet_bytes > 0) {
		const int64_t length = p_source.length();
		// The cap is on bytes; length() counts characters, which are at most four bytes each.
		if (length > limits.max_stylesheet_bytes || (length * 4 > limits.max_stylesheet_bytes && p_source.utf8().length() > limits.max_stylesheet_bytes)) {
			errors.add(0, vformat("the stylesheet is larger than %d bytes (html_ui/limits/max_stylesheet_bytes) and is not parsed", limits.max_stylesheet_bytes));
			return;
		}
	}
	CssSelectorLimitScope selector_limit(limits.max_selector_complexity);

	CssTokenList tokens;
	Tokenizer tokenizer(p_source, tokens, &errors);
	tokenizer.run();

	StyleSheetParser parser(r_sheet, tokens, errors);
	parser.set_max_rules(limits.max_style_rules > 0 ? limits.max_style_rules : INT32_MAX);
	parser.parse();
}

void css_parse_declaration_list(const String &p_source, Vector<CssDeclaration> &r_declarations) {
	r_declarations.clear();
	CssTokenList tokens;
	Tokenizer tokenizer(p_source, tokens, nullptr);
	tokenizer.run();

	CssStyleSheetData scratch;
	scratch.source = p_source;
	ErrorSink errors; // No sink: errors in a style attribute are dropped.
	StyleSheetParser parser(scratch, tokens, errors);
	parser.parse_declarations(r_declarations);
}

} // namespace HtmlUI
