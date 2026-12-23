/**************************************************************************/
/*  css_counter_style.cpp                                                 */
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

#include "css_counter_style.h"

#include "css_keyword_tables.h"
#include "css_values.h"
#include "ua_counter_styles.gen.h"

namespace HtmlUI {

namespace {

const int MAX_REPEAT = 10000; // A symbolic or additive representation longer than this is not made: the fallback is.
const int MAX_FALLBACK_DEPTH = 8;

String quote(const String &p_text) {
	String r = "\"";
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\\') {
			r += String::chr('\\');
			r += String::chr(c);
		} else if (c == '\n') {
			r += "\\a ";
		} else {
			r += String::chr(c);
		}
	}
	return r + "\"";
}

bool is_wide_keyword(const String &p_ident) {
	return css_ascii_eq(p_ident, "inherit") || css_ascii_eq(p_ident, "initial") || css_ascii_eq(p_ident, "unset") || css_ascii_eq(p_ident, "revert") || css_ascii_eq(p_ident, "revert-layer") || css_ascii_eq(p_ident, "default");
}

// <symbol>: a string or an identifier (images are not supported).
bool read_symbol(TokenReader &r, String &r_out) {
	const CssToken *k = r.peek();
	if (!k || (k->type != CSS_TOKEN_STRING && k->type != CSS_TOKEN_IDENT)) {
		return false;
	}
	r_out = k->value;
	r.next();
	return true;
}

bool read_integer(TokenReader &r, int64_t &r_out) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_NUMBER || !k->number_is_integer) {
		return false;
	}
	r_out = (int64_t)k->number;
	r.next();
	return true;
}

// The names @counter-style cannot define.
bool is_reserved_name(const String &p_name) {
	static const char *const reserved[] = { "none", "decimal", "disc", "circle", "square", "disclosure-open", "disclosure-closed" };
	for (const char *n : reserved) {
		if (p_name == n) {
			return true;
		}
	}
	return is_wide_keyword(p_name);
}

// ---- Descriptors ----

bool parse_system(TokenReader &r, CounterStyleDef &d) {
	const CssToken *k = r.next();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	static const CssKeyword systems[] = { { "cyclic", CounterStyleDef::SYS_CYCLIC }, { "numeric", CounterStyleDef::SYS_NUMERIC }, { "alphabetic", CounterStyleDef::SYS_ALPHABETIC }, { "symbolic", CounterStyleDef::SYS_SYMBOLIC }, { "additive", CounterStyleDef::SYS_ADDITIVE } };
	const int simple = css_find_keyword(k->value, systems);
	if (simple >= 0) {
		d.system = (CounterStyleDef::System)simple;
		return r.at_end();
	}
	if (css_ascii_eq(k->value, "fixed")) {
		int64_t first = 1;
		if (!r.at_end() && !read_integer(r, first)) {
			return false;
		}
		d.system = CounterStyleDef::SYS_FIXED;
		d.fixed_first = first;
		return r.at_end();
	}
	if (css_ascii_eq(k->value, "extends")) {
		const CssToken *n = r.next();
		if (!n || n->type != CSS_TOKEN_IDENT || is_wide_keyword(n->value) || css_ascii_eq(n->value, "none")) {
			return false;
		}
		d.system = CounterStyleDef::SYS_EXTENDS;
		d.extends_name = n->value;
		return r.at_end();
	}
	return false;
}

bool parse_symbols(TokenReader &r, Vector<String> &r_out) {
	Vector<String> out;
	while (!r.at_end()) {
		String s;
		if (!read_symbol(r, s)) {
			return false;
		}
		out.push_back(s);
	}
	if (out.is_empty()) {
		return false;
	}
	r_out = out;
	return true;
}

bool parse_additive(TokenReader &r, Vector<CounterStyleDef::Tuple> &r_out) {
	Vector<CounterStyleDef::Tuple> out;
	TokenReader part;
	while (r.split_comma(part)) {
		CounterStyleDef::Tuple t;
		bool has_weight = false, has_symbol = false;
		while (!part.at_end()) {
			int64_t w = 0;
			if (!has_weight && read_integer(part, w)) {
				if (w < 0) {
					return false;
				}
				t.weight = w;
				has_weight = true;
			} else if (!has_symbol && read_symbol(part, t.symbol)) {
				has_symbol = true;
			} else {
				return false;
			}
		}
		if (!has_weight || !has_symbol) {
			return false;
		}
		if (!out.is_empty() && t.weight >= out[out.size() - 1].weight) {
			return false;
		}
		out.push_back(t);
	}
	if (out.is_empty()) {
		return false;
	}
	r_out = out;
	return true;
}

bool parse_range(TokenReader &r, Vector<CounterRange> &r_out, bool &r_auto) {
	r_auto = false;
	if (r.accept_ident("auto")) {
		r_auto = true;
		return r.at_end();
	}
	Vector<CounterRange> out;
	TokenReader part;
	while (r.split_comma(part)) {
		int64_t bounds[2] = {};
		for (int i = 0; i < 2; i++) {
			if (part.accept_ident("infinite")) {
				bounds[i] = i == 0 ? COUNTER_INFINITE_LOW : COUNTER_INFINITE_HIGH;
			} else if (!read_integer(part, bounds[i])) {
				return false;
			}
		}
		if (!part.at_end() || bounds[0] > bounds[1]) {
			return false;
		}
		CounterRange cr;
		cr.lower = bounds[0];
		cr.upper = bounds[1];
		out.push_back(cr);
	}
	if (out.is_empty()) {
		return false;
	}
	r_out = out;
	return true;
}

bool parse_pad(TokenReader &r, int64_t &r_length, String &r_symbol) {
	int64_t len = -1;
	String sym;
	bool has_sym = false;
	while (!r.at_end()) {
		int64_t n = 0;
		if (len < 0 && read_integer(r, n)) {
			if (n < 0) {
				return false;
			}
			len = n;
		} else if (!has_sym && read_symbol(r, sym)) {
			has_sym = true;
		} else {
			return false;
		}
	}
	if (len < 0 || !has_sym) {
		return false;
	}
	r_length = len;
	r_symbol = sym;
	return true;
}

// ---- symbols() ----

bool parse_symbols_inner(TokenReader &p_inner, CounterStyleDef &r_def, String &r_canonical) {
	CounterStyleDef::System system = CounterStyleDef::SYS_SYMBOLIC;
	String type_text;
	const CssToken *k = p_inner.peek();
	if (k && k->type == CSS_TOKEN_IDENT) {
		static const CssKeyword types[] = { { "cyclic", CounterStyleDef::SYS_CYCLIC }, { "numeric", CounterStyleDef::SYS_NUMERIC }, { "alphabetic", CounterStyleDef::SYS_ALPHABETIC }, { "symbolic", CounterStyleDef::SYS_SYMBOLIC }, { "fixed", CounterStyleDef::SYS_FIXED } };
		const int t = css_find_keyword(k->value, types);
		if (t < 0) {
			return false;
		}
		system = (CounterStyleDef::System)t;
		if (system != CounterStyleDef::SYS_SYMBOLIC) {
			type_text = k->value.to_lower();
		}
		p_inner.next();
	}
	Vector<String> symbols;
	String text;
	while (!p_inner.at_end()) {
		const CssToken *s = p_inner.next();
		if (s->type != CSS_TOKEN_STRING) {
			return false;
		}
		symbols.push_back(s->value);
		text += (text.is_empty() ? "" : " ") + quote(s->value);
	}
	const int min = (system == CounterStyleDef::SYS_NUMERIC || system == CounterStyleDef::SYS_ALPHABETIC) ? 2 : 1;
	if (symbols.size() < min) {
		return false;
	}
	r_def = CounterStyleDef();
	r_def.system = system;
	r_def.symbols = symbols;
	r_def.has_suffix = true;
	r_def.suffix = " ";
	r_canonical = "symbols(" + (type_text.is_empty() ? String() : type_text + " ") + text + ")";
	return true;
}

bool parse_symbols_function(TokenReader &r, CounterStyleDef &r_def, String &r_canonical) {
	const CssToken *fn = r.peek();
	if (!fn || fn->type != CSS_TOKEN_FUNCTION || !css_ascii_eq(fn->value, "symbols")) {
		return false;
	}
	TokenReader inner;
	if (!r.enter_block(inner)) {
		return false;
	}
	return parse_symbols_inner(inner, r_def, r_canonical);
}

// ---- Algorithms ----

String repeat_symbol(const String &p_symbol, int64_t p_count) {
	String s;
	for (int64_t i = 0; i < p_count; i++) {
		s += p_symbol;
	}
	return s;
}

bool uses_negative(CounterStyleDef::System p_system) {
	return p_system != CounterStyleDef::SYS_CYCLIC && p_system != CounterStyleDef::SYS_FIXED;
}

bool in_range(const CounterStyleDef &s, int64_t v) {
	if (s.has_range) {
		for (const CounterRange &cr : s.range) {
			if (v >= cr.lower && v <= cr.upper) {
				return true;
			}
		}
		return false;
	}
	switch (s.system) {
		case CounterStyleDef::SYS_FIXED:
			return v >= s.fixed_first;
		case CounterStyleDef::SYS_ALPHABETIC:
		case CounterStyleDef::SYS_SYMBOLIC:
		case CounterStyleDef::SYS_ETHIOPIC:
			return v >= 1;
		case CounterStyleDef::SYS_ADDITIVE:
			return v >= 0;
		case CounterStyleDef::SYS_ARMENIAN:
			return v >= 1 && v < 100000000;
		case CounterStyleDef::SYS_HEBREW:
			return v >= 0 && v <= 999999;
		default:
			return true;
	}
}

// The four digit groups of the East Asian numerals, from the most significant down: p_groups holds them least significant first.
// Chrome 159's algorithm for the Chinese styles (and for Korean below), which goes on past 9999 where the specification stops:
// a zero is written before a group that has a leading zero, after a group that is missing, or after a group of whole thousands, and
// the informal styles drop the one of ten to nineteen in a group.
Vector<int> cjk_groups(int64_t p_value) {
	Vector<int> groups;
	for (int64_t x = p_value; x > 0; x /= 10000) {
		groups.push_back((int)(x % 10000));
	}
	return groups;
}

String chinese_text(const CounterStyleDef &s, int64_t p_value) {
	static const char32_t digits[4][10] = {
		{ 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
		{ 0x96F6, 0x58F9, 0x8D30, 0x53C1, 0x8086, 0x4F0D, 0x9646, 0x67D2, 0x634C, 0x7396 },
		{ 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
		{ 0x96F6, 0x58F9, 0x8CB3, 0x53C3, 0x8086, 0x4F0D, 0x9678, 0x67D2, 0x634C, 0x7396 },
	};
	static const char32_t markers[4][4] = {
		{ 0, 0x5341, 0x767E, 0x5343 },
		{ 0, 0x62FE, 0x4F70, 0x4EDF },
		{ 0, 0x5341, 0x767E, 0x5343 },
		{ 0, 0x62FE, 0x4F70, 0x4EDF },
	};
	// 10^4, 10^8 and 10^12, simplified then traditional.
	static const char32_t group_marks[2][3] = { { 0x4E07, 0x4EBF, 0x5146 }, { 0x842C, 0x5104, 0x5146 } };
	const int v = s.variant & 3;
	const bool informal = (v & 1) == 0;
	if (p_value == 0) {
		return String::chr(digits[v][0]);
	}
	const Vector<int> groups = cjk_groups(p_value);
	String out;
	bool gap = false;
	int previous = 1;
	for (int gi = groups.size() - 1; gi >= 0; gi--) {
		const int g = groups[gi];
		if (g == 0) {
			gap = !out.is_empty();
			continue;
		}
		String text;
		if (informal && g >= 10 && g <= 19) {
			text += String::chr(markers[v][1]);
			if (g % 10) {
				text += String::chr(digits[v][g % 10]);
			}
		} else {
			bool started = false, pending_zero = false;
			for (int pos = 3; pos >= 0; pos--) {
				static const int powers[4] = { 1, 10, 100, 1000 };
				const int d = (g / powers[pos]) % 10;
				if (d == 0) {
					if (started) {
						pending_zero = true;
					}
					continue;
				}
				if (pending_zero) {
					text += String::chr(digits[v][0]);
					pending_zero = false;
				}
				text += String::chr(digits[v][d]);
				if (pos > 0) {
					text += String::chr(markers[v][pos]);
				}
				started = true;
			}
		}
		if (!out.is_empty() && (gap || g < 1000 || previous % 1000 == 0)) {
			out += String::chr(digits[v][0]);
		}
		gap = false;
		previous = g;
		out += text;
		if (gi > 0) {
			out += String::chr(group_marks[v >> 1][MIN(gi, 3) - 1]);
		}
	}
	return out;
}

// korean-hangul-formal, korean-hanja-informal, korean-hanja-formal: the Chinese groups with no zeros, a space between groups, and
// in the informal style a one before any marker (a digit's or a group's) left out, which also drops the one of eleven before ten thousand.
String korean_text(const CounterStyleDef &s, int64_t p_value) {
	static const char32_t digits[3][10] = {
		{ 0xC601, 0xC77C, 0xC774, 0xC0BC, 0xC0AC, 0xC624, 0xC721, 0xCE60, 0xD314, 0xAD6C },
		{ 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
		{ 0x96F6, 0x58F9, 0x8CB3, 0x53C3, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
	};
	static const char32_t markers[3][3] = {
		{ 0xC2ED, 0xBC31, 0xCC9C },
		{ 0x5341, 0x767E, 0x5343 },
		{ 0x62FE, 0x767E, 0x4EDF },
	};
	static const char32_t group_marks[3][3] = {
		{ 0xB9CC, 0xC5B5, 0xC870 },
		{ 0x842C, 0x5104, 0x5146 },
		{ 0x842C, 0x5104, 0x5146 },
	};
	const int v = CLAMP(s.variant, 0, 2);
	const bool informal = v == 1;
	if (p_value == 0) {
		return String::chr(digits[v][0]);
	}
	const Vector<int> groups = cjk_groups(p_value);
	String out;
	for (int gi = groups.size() - 1; gi >= 0; gi--) {
		const int g = groups[gi];
		if (g == 0) {
			continue;
		}
		String text;
		for (int pos = 3; pos >= 0; pos--) {
			static const int powers[4] = { 1, 10, 100, 1000 };
			const int d = (g / powers[pos]) % 10;
			if (d == 0) {
				continue;
			}
			if (!(informal && d == 1 && (pos > 0 || gi > 0))) {
				text += String::chr(digits[v][d]);
			}
			if (pos > 0) {
				text += String::chr(markers[v][pos - 1]);
			}
		}
		if (gi > 0) {
			text += String::chr(group_marks[v][MIN(gi, 3) - 1]);
		}
		if (!out.is_empty()) {
			out += " ";
		}
		out += text;
	}
	return out;
}

// Additive numerals for 1 to 9999 with their letters in `p_first` (the nine of each of the ones, tens, hundreds and thousands start
// at p_first[0..3]).
String additive_digits(const char32_t p_first[4], int p_value) {
	String out;
	static const int powers[4] = { 1000, 100, 10, 1 };
	for (int i = 0; i < 4; i++) {
		const int d = (p_value / powers[i]) % 10;
		if (d > 0) {
			out += String::chr(p_first[3 - i] + (d - 1));
		}
	}
	return out;
}

// armenian: the specification's numerals to 9999. From 10000 Chrome writes the ten thousands as the same numeral with a combining
// circumflex (U+0302) on each letter, then the rest: 10000 is Ayb with the mark, 123456 is "Zhe" "Ben" each marked then "UVNTSEZA".
String armenian_text(const CounterStyleDef &s, int64_t p_value) {
	static const char32_t upper[4] = { 0x531, 0x53A, 0x543, 0x54C };
	static const char32_t lower[4] = { 0x561, 0x56A, 0x573, 0x57C };
	const char32_t *set = s.variant == 1 ? lower : upper;
	String out;
	if (p_value >= 10000) {
		const String high = additive_digits(set, (int)(p_value / 10000));
		for (int i = 0; i < high.length(); i++) {
			out += high[i];
			out += String::chr(0x302);
		}
	}
	return out + additive_digits(set, (int)(p_value % 10000));
}

// hebrew: 400 to 1 in tens and units with the 15 and 16 of the divine name written 9+6 and 9+7, for a number under a thousand.
String hebrew_below_thousand(int p_value) {
	static const struct {
		int weight;
		char32_t a;
		char32_t b;
	} table[] = {
		{ 400, 0x5EA, 0 },
		{ 300, 0x5E9, 0 },
		{ 200, 0x5E8, 0 },
		{ 100, 0x5E7, 0 },
		{ 90, 0x5E6, 0 },
		{ 80, 0x5E4, 0 },
		{ 70, 0x5E2, 0 },
		{ 60, 0x5E1, 0 },
		{ 50, 0x5E0, 0 },
		{ 40, 0x5DE, 0 },
		{ 30, 0x5DC, 0 },
		{ 20, 0x5DB, 0 },
		{ 19, 0x5D9, 0x5D8 },
		{ 18, 0x5D9, 0x5D7 },
		{ 17, 0x5D9, 0x5D6 },
		{ 16, 0x5D8, 0x5D6 },
		{ 15, 0x5D8, 0x5D5 },
		{ 10, 0x5D9, 0 },
		{ 9, 0x5D8, 0 },
		{ 8, 0x5D7, 0 },
		{ 7, 0x5D6, 0 },
		{ 6, 0x5D5, 0 },
		{ 5, 0x5D4, 0 },
		{ 4, 0x5D3, 0 },
		{ 3, 0x5D2, 0 },
		{ 2, 0x5D1, 0 },
		{ 1, 0x5D0, 0 },
	};
	String out;
	for (const auto &t : table) {
		while (p_value >= t.weight) {
			out += String::chr(t.a);
			if (t.b) {
				out += String::chr(t.b);
			}
			p_value -= t.weight;
		}
	}
	return out;
}

// hebrew: the thousands as a numeral and a geresh (U+05F3), so 11000 is Yod-Alef and a geresh (the specification has two), then the
// rest. Chrome stops at 999999 and writes 0 as Alef-Pe-Samekh.
String hebrew_text(int64_t p_value) {
	if (p_value == 0) {
		return String::utf8("\xD7\x90\xD7\xA4\xD7\xA1");
	}
	String out;
	if (p_value >= 1000) {
		out = hebrew_below_thousand((int)(p_value / 1000)) + String::chr(0x5F3);
	}
	return out + hebrew_below_thousand((int)(p_value % 1000));
}

String ethiopic_text(int64_t p_value) {
	if (p_value == 1) {
		return String::chr(0x1369);
	}
	Vector<int> groups; // Least significant first.
	for (int64_t n = p_value; n > 0; n /= 100) {
		groups.push_back((int)(n % 100));
	}
	String out;
	for (int i = groups.size() - 1; i >= 0; i--) {
		const int g = groups[i];
		const bool odd = (i & 1) == 1;
		const bool drop = g == 0 || (i == groups.size() - 1 && g == 1) || (odd && g == 1);
		if (!drop) {
			if (g / 10 > 0) {
				out += String::chr(0x1371 + g / 10); // 10 -> U+1372
			}
			if (g % 10 > 0) {
				out += String::chr(0x1368 + g % 10); // 1 -> U+1369
			}
		}
		if (odd) {
			if (g != 0) {
				out += String::chr(0x137B);
			}
		} else if (i != 0) {
			out += String::chr(0x137C);
		}
	}
	return out;
}

} // namespace

// ---- Rules ----

bool css_counter_style_parse_rule(const CssRule &p_rule, String &r_name, CounterStyleDef &r_def, bool p_predefined) {
	if (p_rule.at().name.is_empty() || (!p_predefined && is_reserved_name(p_rule.at().name))) {
		return false;
	}
	CounterStyleDef d;
	d.system = CounterStyleDef::SYS_SYMBOLIC;
	bool has_symbols = false, has_additive = false;
	for (const CssDeclaration &decl : p_rule.declarations) {
		TokenReader r(decl.value);
		const String n = String(decl.name);
		if (n == "system") {
			CounterStyleDef t = d;
			if (parse_system(r, t)) {
				d.system = t.system;
				d.fixed_first = t.fixed_first;
				d.extends_name = t.extends_name;
			}
		} else if (n == "symbols") {
			Vector<String> v;
			if (parse_symbols(r, v)) {
				d.symbols = v;
				has_symbols = true;
			}
		} else if (n == "additive-symbols") {
			Vector<CounterStyleDef::Tuple> v;
			if (parse_additive(r, v)) {
				d.additive = v;
				has_additive = true;
			}
		} else if (n == "negative") {
			String a, b;
			if (read_symbol(r, a) && (r.at_end() || read_symbol(r, b)) && r.at_end()) {
				d.has_negative = true;
				d.negative_prefix = a;
				d.negative_suffix = b;
			}
		} else if (n == "prefix" || n == "suffix") {
			String a;
			if (read_symbol(r, a) && r.at_end()) {
				if (n == "prefix") {
					d.has_prefix = true;
					d.prefix = a;
				} else {
					d.has_suffix = true;
					d.suffix = a;
				}
			}
		} else if (n == "range") {
			Vector<CounterRange> v;
			bool is_auto = false;
			if (parse_range(r, v, is_auto)) {
				d.has_range = !is_auto;
				d.range = v;
			}
		} else if (n == "pad") {
			int64_t len = 0;
			String sym;
			if (parse_pad(r, len, sym)) {
				d.has_pad = true;
				d.pad_length = len;
				d.pad_symbol = sym;
			}
		} else if (n == "fallback") {
			const CssToken *k = r.next();
			if (k && k->type == CSS_TOKEN_IDENT && r.at_end() && !is_wide_keyword(k->value) && !css_ascii_eq(k->value, "none")) {
				d.has_fallback = true;
				d.fallback = k->value;
			}
		} else if (n == "speak-as") {
			d.has_speak_as = true;
			d.speak_as = css_serialize_tokens(decl.value).strip_edges();
		}
	}
	switch (d.system) {
		case CounterStyleDef::SYS_CYCLIC:
		case CounterStyleDef::SYS_SYMBOLIC:
		case CounterStyleDef::SYS_FIXED:
			if (!has_symbols) {
				return false;
			}
			break;
		case CounterStyleDef::SYS_NUMERIC:
		case CounterStyleDef::SYS_ALPHABETIC:
			if (!has_symbols || d.symbols.size() < 2) {
				return false;
			}
			break;
		case CounterStyleDef::SYS_ADDITIVE:
			if (!has_additive) {
				return false;
			}
			break;
		case CounterStyleDef::SYS_EXTENDS:
			if (has_symbols || has_additive) {
				return false;
			}
			break;
		default:
			return false;
	}
	if (d.system != CounterStyleDef::SYS_ADDITIVE) {
		d.additive.clear();
	}
	if (d.system == CounterStyleDef::SYS_ADDITIVE || d.system == CounterStyleDef::SYS_EXTENDS) {
		d.symbols.clear();
	}
	r_name = p_rule.at().name;
	r_def = d;
	return true;
}

bool css_parse_counter_style_ref(TokenReader &r, bool p_allow_string, uint8_t &r_kind, String &r_ref) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT) {
		if (is_wide_keyword(k->value)) {
			return false;
		}
		const int id = css_find_keyword(k->value, kw_list_style_type);
		if (id >= 0) {
			r_kind = (uint8_t)id;
			r_ref = String();
		} else {
			r_kind = LIST_STYLE_NAMED;
			r_ref = k->value;
		}
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_STRING && p_allow_string) {
		r_kind = LIST_STYLE_STRING;
		r_ref = k->value;
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CounterStyleDef d;
		String canonical;
		if (!parse_symbols_function(r, d, canonical)) {
			return false;
		}
		r_kind = LIST_STYLE_SYMBOLS;
		r_ref = canonical;
		return true;
	}
	return false;
}

String css_counter_style_ref_name(uint8_t p_kind, const String &p_ref) {
	if (p_kind < LIST_STYLE_NAMED) {
		return String(css_list_style_type_name(p_kind));
	}
	return p_kind == LIST_STYLE_STRING ? String() : p_ref;
}

String css_counter_style_ref_text(uint8_t p_kind, const String &p_ref) {
	if (p_kind < LIST_STYLE_NAMED) {
		return String(css_list_style_type_name(p_kind));
	}
	return p_kind == LIST_STYLE_STRING ? quote(p_ref) : p_ref;
}

// ---- CounterStyles ----

CounterStyles::CounterStyles(bool p_predefined) :
		predefined_set(p_predefined) {
	if (p_predefined) {
		build_predefined();
	}
}

const CounterStyles &CounterStyles::predefined() {
	static const CounterStyles set(true);
	return set;
}

const CounterStyles *CounterStyles::base() const {
	return predefined_set ? nullptr : &predefined();
}

void CounterStyles::build_predefined() {
	CssStyleSheetData sheet;
	css_parse_stylesheet(String::utf8(css_ua_counter_styles_text), sheet);
	for (int i : sheet.top_level) {
		if (sheet.rules[i].type == CSS_RULE_COUNTER_STYLE) {
			add_rule(sheet.rules[i]);
		}
	}
	// The styles no descriptor can express.
	static const char *const chinese_names[] = { "simp-chinese-informal", "simp-chinese-formal", "trad-chinese-informal", "trad-chinese-formal" };
	for (int v = 0; v < 4; v++) {
		CounterStyleDef d;
		d.system = CounterStyleDef::SYS_CHINESE;
		d.variant = v;
		d.has_suffix = true;
		d.suffix = String::chr(0x3001);
		d.has_fallback = true;
		d.fallback = "cjk-decimal";
		d.has_negative = true;
		d.negative_prefix = String::chr(v < 2 ? 0x8D1F : 0x8CA0);
		defs[chinese_names[v]] = d;
	}
	static const char *const korean_names[] = { "korean-hangul-formal", "korean-hanja-informal", "korean-hanja-formal" };
	for (int v = 0; v < 3; v++) {
		CounterStyleDef d;
		d.system = CounterStyleDef::SYS_KOREAN;
		d.variant = v;
		d.has_suffix = true;
		d.suffix = ", ";
		d.has_negative = true;
		d.negative_prefix = String::utf8("\xEB\xA7\x88\xEC\x9D\xB4\xEB\x84\x88\xEC\x8A\xA4 ");
		defs[korean_names[v]] = d;
	}
	for (int v = 0; v < 2; v++) {
		CounterStyleDef d;
		d.system = CounterStyleDef::SYS_ARMENIAN;
		d.variant = v;
		defs[v ? "lower-armenian" : "armenian"] = d;
	}
	CounterStyleDef heb;
	heb.system = CounterStyleDef::SYS_HEBREW;
	defs["hebrew"] = heb;
	CounterStyleDef eth;
	eth.system = CounterStyleDef::SYS_ETHIOPIC;
	eth.has_suffix = true;
	eth.suffix = "/ ";
	defs["ethiopic-numeric"] = eth;
}

void CounterStyles::clear() {
	defs.clear();
	resolved.clear();
	symbols_cache.clear();
}

void CounterStyles::add_rule(const CssRule &p_rule) {
	String name;
	CounterStyleDef d;
	if (!css_counter_style_parse_rule(p_rule, name, d, predefined_set)) {
		return;
	}
	defs[name] = d;
	resolved.clear();
}

bool CounterStyles::resolve(const String &p_name, CounterStyleDef &r_out, Vector<String> &r_chain) const {
	const HashMap<String, CounterStyleDef>::ConstIterator it = defs.find(p_name);
	if (!it) {
		return false;
	}
	const CounterStyleDef &d = it->value;
	if (d.system != CounterStyleDef::SYS_EXTENDS) {
		r_out = d;
		return true;
	}
	// The style this one extends: one of the author's, a predefined one, else decimal. A style that extends itself, through others or
	// not, and every style in such a cycle, extends decimal.
	bool cycle = false;
	{
		String at = d.extends_name;
		for (int steps = 0; steps <= (int)defs.size(); steps++) {
			if (at == p_name) {
				cycle = true;
				break;
			}
			const HashMap<String, CounterStyleDef>::ConstIterator next = defs.find(at);
			if (!next || next->value.system != CounterStyleDef::SYS_EXTENDS) {
				break;
			}
			at = next->value.extends_name;
		}
	}
	CounterStyleDef parent_def;
	bool found = false;
	if (!cycle) {
		found = resolve(d.extends_name, parent_def, r_chain);
		if (!found) {
			const CounterStyles *b = base();
			const CounterStyleDef *p = b ? b->find_exact(d.extends_name) : nullptr;
			if (p) {
				parent_def = *p;
				found = true;
			}
		}
	}
	if (!found) {
		const CounterStyleDef *p = (base() ? base() : this)->find_exact("decimal");
		if (!p) {
			return false;
		}
		parent_def = *p;
	}
	r_out = parent_def;
	if (d.has_negative) {
		r_out.has_negative = true;
		r_out.negative_prefix = d.negative_prefix;
		r_out.negative_suffix = d.negative_suffix;
	}
	if (d.has_prefix) {
		r_out.has_prefix = true;
		r_out.prefix = d.prefix;
	}
	if (d.has_suffix) {
		r_out.has_suffix = true;
		r_out.suffix = d.suffix;
	}
	if (d.has_range) {
		r_out.has_range = true;
		r_out.range = d.range;
	}
	if (d.has_pad) {
		r_out.has_pad = true;
		r_out.pad_length = d.pad_length;
		r_out.pad_symbol = d.pad_symbol;
	}
	if (d.has_fallback) {
		r_out.has_fallback = true;
		r_out.fallback = d.fallback;
	}
	if (d.has_speak_as) {
		r_out.has_speak_as = true;
		r_out.speak_as = d.speak_as;
	}
	return true;
}

const CounterStyleDef *CounterStyles::find_exact(const String &p_name) const {
	if (const CounterStyleDef *c = resolved.getptr(p_name)) {
		return c;
	}
	Vector<String> chain;
	CounterStyleDef d;
	if (!resolve(p_name, d, chain)) {
		return nullptr;
	}
	return &resolved.insert(p_name, d)->value;
}

const CounterStyleDef *CounterStyles::find(const String &p_name) const {
	if (p_name.begins_with("symbols(")) {
		if (const CounterStyleDef *c = symbols_cache.getptr(p_name)) {
			return c;
		}
		CssTokenList tokens;
		css_tokenize(p_name, tokens);
		TokenReader r(tokens);
		CounterStyleDef d;
		String canonical;
		if (!parse_symbols_function(r, d, canonical)) {
			return nullptr;
		}
		return &symbols_cache.insert(p_name, d)->value;
	}
	if (const CounterStyleDef *c = find_exact(p_name)) {
		return c;
	}
	if (const CounterStyles *b = base()) {
		if (const CounterStyleDef *c = b->find_exact(p_name)) {
			return c;
		}
		const String lower = p_name.to_lower();
		if (lower != p_name) {
			return b->find_exact(lower);
		}
	} else {
		const String lower = p_name.to_lower();
		if (lower != p_name) {
			return find_exact(lower);
		}
	}
	return nullptr;
}

bool CounterStyles::generate(const CounterStyleDef &s, int64_t p_value, String &r_out) const {
	const bool neg = p_value < 0 && uses_negative(s.system);
	const int64_t v = neg ? -p_value : p_value;
	String rep;
	const int n = s.symbols.size();
	switch (s.system) {
		case CounterStyleDef::SYS_CYCLIC: {
			if (n == 0) {
				return false;
			}
			int64_t i = (v - 1) % n;
			if (i < 0) {
				i += n;
			}
			rep = s.symbols[(int)i];
		} break;
		case CounterStyleDef::SYS_FIXED: {
			const int64_t i = v - s.fixed_first;
			if (i < 0 || i >= n) {
				return false;
			}
			rep = s.symbols[(int)i];
		} break;
		case CounterStyleDef::SYS_NUMERIC: {
			if (n < 2) {
				return false;
			}
			if (v == 0) {
				rep = s.symbols[0];
			}
			for (int64_t x = v; x > 0; x /= n) {
				rep = s.symbols[(int)(x % n)] + rep;
			}
		} break;
		case CounterStyleDef::SYS_ALPHABETIC: {
			if (v < 1 || n < 2) {
				return false;
			}
			for (int64_t x = v; x > 0; x = (x - 1) / n) {
				rep = s.symbols[(int)((x - 1) % n)] + rep;
			}
		} break;
		case CounterStyleDef::SYS_SYMBOLIC: {
			if (v < 1 || n < 1) {
				return false;
			}
			const int64_t count = (v - 1) / n + 1;
			if (count > MAX_REPEAT) {
				return false;
			}
			rep = repeat_symbol(s.symbols[(int)((v - 1) % n)], count);
		} break;
		case CounterStyleDef::SYS_ADDITIVE: {
			int64_t rest = v;
			if (rest == 0) {
				for (const CounterStyleDef::Tuple &t : s.additive) {
					if (t.weight == 0) {
						rep = t.symbol;
						break;
					}
				}
				if (rep.is_empty()) {
					return false;
				}
				break;
			}
			for (const CounterStyleDef::Tuple &t : s.additive) {
				if (t.weight <= 0 || rest < t.weight) {
					continue;
				}
				const int64_t count = rest / t.weight;
				if (count > MAX_REPEAT) {
					return false;
				}
				rep += repeat_symbol(t.symbol, count);
				rest -= count * t.weight;
			}
			if (rest != 0) {
				return false;
			}
		} break;
		case CounterStyleDef::SYS_CHINESE:
			if (v >= 10000000000000000LL) {
				return false;
			}
			rep = chinese_text(s, v);
			break;
		case CounterStyleDef::SYS_KOREAN:
			if (v >= 10000000000000000LL) {
				return false;
			}
			rep = korean_text(s, v);
			break;
		case CounterStyleDef::SYS_ARMENIAN:
			if (v < 1 || v >= 100000000) {
				return false;
			}
			rep = armenian_text(s, v);
			break;
		case CounterStyleDef::SYS_HEBREW:
			if (v < 0 || v > 999999) {
				return false;
			}
			rep = hebrew_text(v);
			break;
		case CounterStyleDef::SYS_ETHIOPIC:
			if (v < 1) {
				return false;
			}
			rep = ethiopic_text(v);
			break;
		default:
			return false;
	}
	if (s.has_pad) {
		int64_t length = rep.length();
		if (neg) {
			length += s.negative_prefix.length() + s.negative_suffix.length();
		}
		if (s.pad_length > length) {
			rep = repeat_symbol(s.pad_symbol, MIN(s.pad_length - length, (int64_t)MAX_REPEAT)) + rep;
		}
	}
	r_out = neg ? s.negative_prefix + rep + s.negative_suffix : rep;
	return true;
}

String CounterStyles::representation(const CounterStyleDef *p_style, int64_t p_value, int p_depth) const {
	const CounterStyleDef *s = p_style;
	if (!s || p_depth > MAX_FALLBACK_DEPTH) {
		s = (base() ? base() : this)->find_exact("decimal");
		if (!s) {
			return itos(p_value);
		}
		if (p_depth > MAX_FALLBACK_DEPTH) {
			String out;
			return generate(*s, p_value, out) ? out : itos(p_value);
		}
	}
	String out;
	if (in_range(*s, p_value) && generate(*s, p_value, out)) {
		return out;
	}
	const CounterStyleDef *fb = find(s->fallback);
	if (fb == s) {
		fb = nullptr;
	}
	return representation(fb, p_value, p_depth + 1);
}

String CounterStyles::representation(const String &p_name, int64_t p_value) const {
	return representation(find(p_name), p_value);
}

String CounterStyles::marker_text(const String &p_name, int64_t p_value) const {
	const CounterStyleDef *s = find(p_name);
	if (!s) {
		s = (base() ? base() : this)->find_exact("decimal");
	}
	return (s ? s->prefix : String()) + representation(s, p_value) + (s ? s->suffix : String(". "));
}

String CounterStyles::spoken_text(const String &p_name, int64_t p_value) const {
	// Follow speak-as references to the style that finally says something. A loop (or a chain that never ends) leaves the counter as auto.
	Vector<String> chain;
	const CounterStyleDef *s = find(p_name);
	String name = p_name;
	while (s) {
		const String mode = s->speak_as.strip_edges().to_lower();
		if (mode == "auto" || mode.is_empty()) {
			return String();
		}
		if (mode == "bullets") {
			return "bullet";
		}
		if (mode == "numbers") {
			return s->prefix + itos(p_value) + s->suffix;
		}
		if (mode == "words") {
			return marker_text(name, p_value);
		}
		if (mode == "spell-out") {
			const String rep = representation(s, p_value);
			String spelled;
			for (int i = 0; i < rep.length(); i++) {
				if (i > 0) {
					spelled += " ";
				}
				spelled += rep[i];
			}
			return s->prefix + spelled + s->suffix;
		}
		// Another style's way of saying the value; one that is not there is auto.
		chain.push_back(name);
		const String next = s->speak_as.strip_edges();
		const CounterStyleDef *other = find(next);
		if (!other || chain.has(next) || chain.size() > MAX_FALLBACK_DEPTH) {
			return String();
		}
		const String other_mode = other->speak_as.strip_edges().to_lower();
		if (other_mode == "auto" || other_mode.is_empty()) {
			return marker_text(next, p_value); // says it as that style writes it
		}
		s = other;
		name = next;
	}
	return String();
}

} // namespace HtmlUI
