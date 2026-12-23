/**************************************************************************/
/*  cdp_css_model.cpp                                                     */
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

#include "cdp_css_model.h"

#include "../../style/css_lint.h"

namespace HtmlUI {

// ---- Positions ----

static _FORCE_INLINE_ bool _is_break(const String &p_text, int p_index) {
	const char32_t c = p_text[p_index];
	return c == '\n' || c == '\f' || (c == '\r' && (p_index + 1 >= p_text.length() || p_text[p_index + 1] != '\n'));
}

static _FORCE_INLINE_ int _units(char32_t p_c) {
	return p_c > 0xFFFF ? 2 : 1;
}

CdpTextIndex::CdpTextIndex(const String &p_text) {
	text = p_text;
	starts.push_back(0);
	for (int i = 0; i < text.length(); i++) {
		if (_is_break(text, i)) {
			starts.push_back(i + 1);
		}
	}
}

void CdpTextIndex::position(int p_offset, int &r_line, int &r_column) const {
	p_offset = CLAMP(p_offset, 0, text.length());
	int low = 0, high = starts.size() - 1;
	while (low < high) {
		const int mid = (low + high + 1) / 2;
		if (starts[mid] <= p_offset) {
			low = mid;
		} else {
			high = mid - 1;
		}
	}
	r_line = low;
	int column = 0;
	for (int i = starts[low]; i < p_offset; i++) {
		column += _units(text[i]);
	}
	r_column = column;
}

int CdpTextIndex::offset_at(int64_t p_line, int64_t p_column) const {
	if (p_line < 0 || p_line >= starts.size() || p_column < 0) {
		return -1;
	}
	const int begin = starts[p_line];
	int end = text.length();
	if (p_line + 1 < starts.size()) {
		// The line's own characters end where its break starts; a position past them is on the next line or nowhere.
		end = starts[p_line + 1];
		if (end > begin && text[end - 1] == '\n') {
			end--;
		}
		if (end > begin && (text[end - 1] == '\r' || text[end - 1] == '\f')) {
			end--;
		}
	}
	int64_t column = 0;
	int i = begin;
	while (i < end && column < p_column) {
		column += _units(text[i]);
		i++;
	}
	return column == p_column ? i : -1; // Past the end of the line, or in the middle of a surrogate pair.
}

int CdpTextIndex::utf16_length() const {
	int n = 0;
	for (int i = 0; i < text.length(); i++) {
		n += _units(text[i]);
	}
	return n;
}

Dictionary CdpTextIndex::range(int p_begin, int p_end) const {
	int sl = 0, sc = 0, el = 0, ec = 0;
	position(p_begin, sl, sc);
	position(p_end, el, ec);
	Dictionary r;
	r["startLine"] = sl;
	r["startColumn"] = sc;
	r["endLine"] = el;
	r["endColumn"] = ec;
	return r;
}

bool cdp_read_range(const Variant &p_value, int64_t &r_start_line, int64_t &r_start_column, int64_t &r_end_line, int64_t &r_end_column) {
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_value;
	int64_t *targets[4] = { &r_start_line, &r_start_column, &r_end_line, &r_end_column };
	const char *keys[4] = { "startLine", "startColumn", "endLine", "endColumn" };
	for (int i = 0; i < 4; i++) {
		const Variant *v = d.getptr(keys[i]);
		if (!v || (v->get_type() != Variant::INT && v->get_type() != Variant::FLOAT)) {
			return false;
		}
		const double n = *v;
		if (!Math::is_finite(n) || n < 0 || n > 1e9 || n != Math::floor(n)) {
			return false;
		}
		*targets[i] = (int64_t)n;
	}
	return true;
}

// ---- Text checks ----

static _FORCE_INLINE_ bool _is_line_break(char32_t p_c) {
	return p_c == '\n' || p_c == '\r' || p_c == '\f';
}

bool cdp_is_safe_css(const String &p_text, bool p_allow_braces) {
	Vector<char32_t> stack;
	const int n = p_text.length();
	for (int i = 0; i < n; i++) {
		const char32_t c = p_text[i];
		if (c == 0) {
			return false;
		}
		if (c == '\\') {
			// An escape needs a character after it, and outside a string a line break is not one. A backslash that ends the text would
			// escape whatever the file has next (the `}` or `;` that ends the block), and the block would run on into the rest of the sheet.
			if (i + 1 >= n || _is_line_break(p_text[i + 1])) {
				return false;
			}
			i++;
			continue;
		}
		if (c == '/' && i + 1 < n && p_text[i + 1] == '*') {
			const int close = p_text.find("*/", i + 2);
			if (close < 0) {
				return false;
			}
			i = close + 1;
			continue;
		}
		if (c == '"' || c == '\'') {
			int j = i + 1;
			bool closed = false;
			for (; j < n; j++) {
				if (p_text[j] == 0) {
					return false;
				}
				if (p_text[j] == '\\') {
					// Inside a string a backslash and a line break continue the string (CR LF is one line break); the backslash must have
					// something to escape.
					if (j + 1 >= n) {
						return false;
					}
					if (p_text[j + 1] == '\r' && j + 2 < n && p_text[j + 2] == '\n') {
						j++;
					}
					j++;
				} else if (p_text[j] == c) {
					closed = true;
					break;
				} else if (p_text[j] == '\n' || p_text[j] == '\r' || p_text[j] == '\f') {
					break;
				}
			}
			if (!closed) {
				return false;
			}
			i = j;
			continue;
		}
		if (c == '(' || c == '[' || c == '{') {
			if (c == '{' && !p_allow_braces) {
				return false;
			}
			stack.push_back(c == '(' ? ')' : (c == '[' ? ']' : '}'));
		} else if (c == ')' || c == ']' || c == '}') {
			if (c == '}' && !p_allow_braces) {
				return false;
			}
			if (stack.is_empty() || stack[stack.size() - 1] != c) {
				return false;
			}
			stack.resize(stack.size() - 1);
		} else if (c == ';' && !p_allow_braces) {
			return false;
		}
	}
	return stack.is_empty();
}

// Whether the backslashes that end p_text[0, p_end) leave one of them waiting to escape the next character.
static bool _ends_in_open_escape(const String &p_text, int p_end) {
	int count = 0;
	for (int i = p_end - 1; i >= 0 && p_text[i] == '\\'; i--) {
		count++;
	}
	return (count & 1) == 1;
}

static bool _is_structural(char32_t p_c) {
	return p_c == '{' || p_c == '}' || p_c == ';' || p_c == '"' || p_c == '\'' || p_c == '(' || p_c == ')' || p_c == '/' || _is_line_break(p_c);
}

bool cdp_edit_joins_badly(const String &p_file, int p_begin, int p_end, const String &p_replacement) {
	if (p_begin < 0 || p_end < p_begin || p_end > p_file.length()) {
		return true;
	}
	const char32_t prev = p_begin > 0 ? p_file[p_begin - 1] : 0;
	const char32_t next = p_end < p_file.length() ? p_file[p_end] : 0;
	// The two sides of each join as the file will have them: the new text between its neighbours, or when nothing is written the
	// neighbours side by side.
	const bool empty = p_replacement.is_empty();
	const char32_t first = empty ? next : p_replacement[0];
	const char32_t last = empty ? prev : p_replacement[p_replacement.length() - 1];
	// A `/` that closes a comment (`*/`) does not open another with the `*` after it.
	const bool prev_closes_comment = p_begin >= 2 && p_file[p_begin - 2] == '*';
	if ((prev == '/' && first == '*' && !prev_closes_comment) || (last == '/' && next == '*')) {
		return true;
	}
	if (first != 0 && _ends_in_open_escape(p_file, p_begin) && _is_structural(first)) {
		return true;
	}
	if (next != 0 && !empty && _ends_in_open_escape(p_replacement, p_replacement.length()) && _is_structural(next)) {
		return true;
	}
	return false;
}

void cdp_split_selectors(const String &p_text, int p_begin, int p_end, Vector<SourceSpan> &r_selectors) {
	r_selectors.clear();
	p_end = MIN(p_end, p_text.length());
	int depth = 0;
	int start = p_begin;
	const auto push = [&](int p_from, int p_to) {
		while (p_from < p_to && SourceText::is_space(p_text[p_from])) {
			p_from++;
		}
		while (p_to > p_from && SourceText::is_space(p_text[p_to - 1])) {
			p_to--;
		}
		SourceSpan s;
		s.begin = p_from;
		s.end = p_to;
		r_selectors.push_back(s);
	};
	for (int i = p_begin; i < p_end; i++) {
		const char32_t c = p_text[i];
		if (c == '\\') {
			i++;
		} else if (c == '/' && i + 1 < p_end && p_text[i + 1] == '*') {
			const int close = p_text.find("*/", i + 2);
			i = close < 0 ? p_end : close + 1;
		} else if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < p_end && p_text[j] != c) {
				j += p_text[j] == '\\' ? 2 : 1;
			}
			i = j;
		} else if (c == '(' || c == '[') {
			depth++;
		} else if ((c == ')' || c == ']') && depth > 0) {
			depth--;
		} else if (c == ',' && depth == 0) {
			push(start, i);
			start = i + 1;
		}
	}
	push(start, p_end);
}

// ---- The blocks of a sheet ----

void cdp_scan_blocks(const String &p_css, CssStyleSheetData &r_sheet, Vector<CdpStyleBlock> &r_blocks) {
	r_blocks.clear();
	r_sheet = CssStyleSheetData();
	CssSourceScanner::scan(p_css, r_sheet);
	// Which at-rule each rule is in.
	Vector<int> parent;
	parent.resize(r_sheet.rules.size());
	parent.fill(-1);
	for (int i = 0; i < r_sheet.rules.size(); i++) {
		for (int c : r_sheet.rules[i].at().child_rules) {
			if (c >= 0 && c < parent.size()) {
				parent.write[c] = i;
			}
		}
		for (int c : r_sheet.rules[i].nested_rules) {
			if (c >= 0 && c < parent.size()) {
				parent.write[c] = i;
			}
		}
	}
	for (int i = 0; i < r_sheet.rules.size(); i++) {
		const CssRule &rule = r_sheet.rules[i];
		if (rule.type != CSS_RULE_STYLE || !rule.block_span.is_valid() || !rule.prelude_span.is_valid()) {
			continue;
		}
		const int length = p_css.length();
		if (rule.block_span.end > length || rule.block_span.end < rule.block_span.begin + 1 || p_css[rule.block_span.begin] != '{') {
			continue;
		}
		CdpStyleBlock b;
		b.rule = i;
		b.content_begin = rule.block_span.begin + 1;
		b.content_end = rule.block_span.end;
		if (b.content_end > b.content_begin && p_css[b.content_end - 1] == '}') {
			b.content_end--;
		}
		int begin = rule.prelude_span.begin, end = rule.prelude_span.end;
		SourceText::trim_range(p_css, begin, end);
		b.selector.begin = begin;
		b.selector.end = end;
		for (int p = parent[i], guard = 0; p >= 0 && guard < 64; p = parent[p], guard++) {
			if (r_sheet.rules[p].type == CSS_RULE_MEDIA) {
				b.media.insert(0, p);
			}
		}
		r_blocks.push_back(b);
	}
}

// ---- CSSStyle ----

static String _slice(const String &p_text, const SourceSpan &p_span) {
	if (!p_span.is_valid() || p_span.end < p_span.begin || p_span.end > p_text.length()) {
		return String();
	}
	return p_text.substr(p_span.begin, p_span.end - p_span.begin);
}

void cdp_scan_keyframes(const String &p_css, CssStyleSheetData &r_sheet, Vector<CdpKeyframeBlock> &r_blocks) {
	r_blocks.clear();
	r_sheet = CssStyleSheetData();
	css_parse_stylesheet(p_css, r_sheet);
	const CssStyleSheetData &p_sheet = r_sheet;
	const int length = p_css.length();
	for (int i = 0; i < p_sheet.rules.size(); i++) {
		const CssRule &rule = p_sheet.rules[i];
		if (rule.type != CSS_RULE_KEYFRAMES) {
			continue;
		}
		for (int f = 0; f < rule.at().keyframes.size(); f++) {
			const SourceSpan &span = rule.at().keyframes[f].span;
			if (!span.is_valid() || span.end > length || span.end <= span.begin) {
				continue;
			}
			const int brace = p_css.find_char('{', span.begin);
			if (brace < 0 || brace >= span.end) {
				continue;
			}
			CdpKeyframeBlock b;
			b.rule = i;
			b.frame = f;
			b.content_begin = brace + 1;
			b.content_end = span.end;
			if (b.content_end > b.content_begin && p_css[b.content_end - 1] == '}') {
				b.content_end--;
			}
			int begin = span.begin, end = brace;
			SourceText::trim_range(p_css, begin, end);
			b.key.begin = begin;
			b.key.end = end;
			r_blocks.push_back(b);
		}
	}
}

Dictionary cdp_build_style(const String &p_style_sheet_id, const CdpTextIndex &p_index, int p_begin, int p_end, const Vector<CssDeclaration> &p_declarations, const Vector<DisabledDeclaration> &p_disabled) {
	const String &css = p_index.get_text();
	const bool ranges = !p_style_sheet_id.is_empty();
	struct Item {
		int begin = 0;
		Dictionary property;
	};
	Vector<Item> items;
	for (const CssDeclaration &decl : p_declarations) {
		if (!decl.span.is_valid() || decl.span.end > css.length()) {
			continue;
		}
		Dictionary p;
		p["name"] = String(decl.name);
		p["value"] = _slice(css, decl.value_span).strip_edges();
		p["important"] = decl.important;
		p["implicit"] = false;
		CssTokenList tokens;
		css_tokenize(_slice(css, decl.value_span), tokens);
		p["parsedOk"] = css_declaration_invalid_reason(decl.name, tokens).is_empty();
		if (ranges) {
			p["text"] = _slice(css, decl.span);
			p["range"] = p_index.range(decl.span.begin, decl.span.end);
		}
		items.push_back({ decl.span.begin, p });
	}
	for (const DisabledDeclaration &dd : p_disabled) {
		if (dd.begin < 0 || dd.end > css.length() || dd.end < dd.begin) {
			continue;
		}
		Dictionary p;
		p["name"] = dd.name;
		p["value"] = dd.value;
		p["important"] = dd.important;
		p["implicit"] = false;
		p["parsedOk"] = true;
		p["disabled"] = true;
		if (ranges) {
			p["text"] = css.substr(dd.begin, dd.end - dd.begin);
			p["range"] = p_index.range(dd.begin, dd.end);
		}
		items.push_back({ dd.begin, p });
	}
	struct ItemLess {
		bool operator()(const Item &p_a, const Item &p_b) const { return p_a.begin < p_b.begin; }
	};
	items.sort_custom<ItemLess>();
	Array properties;
	for (const Item &item : items) {
		properties.push_back(item.property);
	}
	Dictionary style;
	if (ranges) {
		style["styleSheetId"] = p_style_sheet_id;
	}
	style["cssProperties"] = properties;
	style["shorthandEntries"] = Array();
	if (ranges) {
		style["cssText"] = css.substr(p_begin, p_end - p_begin);
		style["range"] = p_index.range(p_begin, p_end);
	}
	return style;
}

Dictionary cdp_build_plain_style(const Array &p_declarations) {
	Array properties;
	for (const Variant &v : p_declarations) {
		const Dictionary d = v;
		const String name = d.get("property", String());
		if (name.is_empty()) {
			continue;
		}
		Dictionary p;
		p["name"] = name;
		p["value"] = d.get("value", String());
		p["important"] = d.get("important", false);
		properties.push_back(p);
	}
	Dictionary style;
	style["cssProperties"] = properties;
	style["shorthandEntries"] = Array();
	return style;
}

} // namespace HtmlUI
