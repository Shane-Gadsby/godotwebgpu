/**************************************************************************/
/*  css_source_patcher.cpp                                                */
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

#include "css_source_patcher.h"

#include "../style/css_values.h"

#include "core/error/error_macros.h"

namespace HtmlUI {

using namespace SourceText;

// ---- Scanner ----

namespace {

struct CssScan {
	const String &src;
	int len = 0;
	CssStyleSheetData &sheet;

	CssScan(const String &p_src, CssStyleSheetData &p_sheet) :
			src(p_src), len(p_src.length()), sheet(p_sheet) {}

	int skip_comment(int i) const {
		// i at "/*"; returns the index after "*/".
		int e = src.find("*/", i + 2);
		return e < 0 ? len : e + 2;
	}

	int skip_string(int i) const {
		char32_t q = src[i];
		i++;
		while (i < len) {
			if (src[i] == '\\') {
				i += 2;
				continue;
			}
			if (src[i] == q) {
				return i + 1;
			}
			if (src[i] == '\n') {
				return i; // A bad string ends at the line break.
			}
			i++;
		}
		return len;
	}

	int skip_space_comments(int i) const {
		while (i < len) {
			if (is_space(src[i])) {
				i++;
			} else if (src[i] == '/' && i + 1 < len && src[i + 1] == '*') {
				i = skip_comment(i);
			} else {
				break;
			}
		}
		return i;
	}

	// Advances to the first of ';', '{', '}' outside parentheses, brackets, strings and comments.
	int scan_item_end(int i) const {
		int depth = 0;
		while (i < len) {
			char32_t c = src[i];
			if (c == '"' || c == '\'') {
				i = skip_string(i);
				continue;
			}
			if (c == '/' && i + 1 < len && src[i + 1] == '*') {
				i = skip_comment(i);
				continue;
			}
			if (c == '\\') {
				i += 2;
				continue;
			}
			if (c == '(' || c == '[') {
				depth++;
			} else if (c == ')' || c == ']') {
				depth = MAX(0, depth - 1);
			} else if (depth == 0 && (c == ';' || c == '{' || c == '}')) {
				return i;
			}
			i++;
		}
		return len;
	}

	// i just after '{'; returns the index of the matching '}' (or len).
	int skip_block(int i) const {
		int depth = 1;
		while (i < len) {
			char32_t c = src[i];
			if (c == '"' || c == '\'') {
				i = skip_string(i);
				continue;
			}
			if (c == '/' && i + 1 < len && src[i + 1] == '*') {
				i = skip_comment(i);
				continue;
			}
			if (c == '\\') {
				i += 2;
				continue;
			}
			if (c == '{') {
				depth++;
			} else if (c == '}') {
				depth--;
				if (depth == 0) {
					return i;
				}
			}
			i++;
		}
		return len;
	}

	bool parse_declaration(int p_begin, int p_end, int p_span_end, CssDeclaration &r_decl) const {
		// [p_begin, p_end) is the text up to (not including) the ';' or '}'.
		int colon = -1;
		for (int i = p_begin; i < p_end; i++) {
			if (src[i] == '/' && i + 1 < p_end && src[i + 1] == '*') {
				i = skip_comment(i) - 1;
				continue;
			}
			if (src[i] == ':') {
				colon = i;
				break;
			}
		}
		if (colon < 0) {
			return false;
		}
		int nb = p_begin, ne = colon;
		trim_range(src, nb, ne);
		if (nb == ne) {
			return false;
		}
		String name = src.substr(nb, ne - nb);
		if (!name.begins_with("--")) {
			name = name.to_lower();
		}
		int vb = colon + 1, ve = p_end;
		trim_range(src, vb, ve);
		// A trailing !important.
		int ie = ve;
		bool important = false;
		if (ve - vb >= 9 && src.substr(ve - 9, 9).to_lower() == "important") {
			int k = ve - 9;
			while (k > vb && is_space(src[k - 1])) {
				k--;
			}
			if (k > vb && src[k - 1] == '!') {
				important = true;
				ie = k - 1;
				while (ie > vb && is_space(src[ie - 1])) {
					ie--;
				}
			}
		}
		r_decl.name = StringName(name);
		r_decl.important = important;
		int se = p_span_end;
		if (se == p_end) {
			while (se > nb && is_space(src[se - 1])) {
				se--;
			}
		}
		r_decl.span = { nb, se };
		r_decl.value_span = { vb, ie };
		return true;
	}

	// Parses the items of a declaration block (declarations and nested rules); i just after '{'. Returns the index of
	// the closing '}' (or len).
	int parse_block_items(int i, int p_rule) {
		while (true) {
			i = skip_space_comments(i);
			if (i >= len) {
				return len;
			}
			if (src[i] == '}') {
				return i;
			}
			if (src[i] == ';') {
				i++;
				continue;
			}
			int start = i;
			int j = scan_item_end(i);
			if (j < len && src[j] == '{') {
				int child = parse_rule_with_prelude(start, j, -1);
				sheet.rules.write[p_rule].nested_rules.push_back(child);
				i = sheet.rules[child].span.end;
				continue;
			}
			CssDeclaration decl;
			int span_end = (j < len && src[j] == ';') ? j + 1 : j;
			if (parse_declaration(start, j, span_end, decl)) {
				sheet.rules.write[p_rule].declarations.push_back(decl);
			}
			i = (j < len && src[j] == ';') ? j + 1 : j;
			if (j < len && src[j] == '}') {
				return j;
			}
		}
	}

	// A rule whose prelude is [p_begin, p_brace) and whose '{' is at p_brace. Returns its index in sheet.rules.
	int parse_rule_with_prelude(int p_begin, int p_brace, int p_at_name_end) {
		int index = sheet.rules.size();
		sheet.rules.push_back(CssRule());
		int pb = p_begin, pe = p_brace;
		trim_range(src, pb, pe);
		String at_name;
		if (src[p_begin] == '@') {
			int k = p_begin + 1;
			while (k < p_brace && !is_space(src[k]) && src[k] != '(' && src[k] != '{') {
				k++;
			}
			at_name = src.substr(p_begin + 1, k - p_begin - 1).to_lower();
			pb = k;
			pe = p_brace;
			trim_range(src, pb, pe);
		}
		int close = skip_block(p_brace + 1);
		int end = MIN(close + 1, len);
		{
			CssRule &r = sheet.rules.write[index];
			r.span = { p_begin, end };
			r.prelude_span = { pb, pe };
			r.block_span = { p_brace, end };
			r.at_mut().at_name = StringName(at_name);
		}
		if (at_name.is_empty()) {
			sheet.rules.write[index].type = CSS_RULE_STYLE;
			parse_block_items(p_brace + 1, index);
		} else if (at_name == "media" || at_name == "supports" || at_name == "container" || at_name == "layer") {
			CssRuleType t = at_name == "media" ? CSS_RULE_MEDIA : at_name == "supports" ? CSS_RULE_SUPPORTS
					: at_name == "container"											? CSS_RULE_CONTAINER
																						: CSS_RULE_UNKNOWN_AT;
			sheet.rules.write[index].type = t;
			int i = p_brace + 1;
			while (true) {
				i = skip_space_comments(i);
				if (i >= close) {
					break;
				}
				int child = parse_rule(i, close);
				if (child < 0) {
					break;
				}
				sheet.rules.write[index].at_mut().child_rules.push_back(child);
				i = MAX(sheet.rules[child].span.end, i + 1);
			}
		} else if (at_name == "font-face" || at_name == "property" || at_name == "page") {
			sheet.rules.write[index].type = at_name == "font-face" ? CSS_RULE_FONT_FACE : at_name == "property" ? CSS_RULE_PROPERTY
																												: CSS_RULE_UNKNOWN_AT;
			parse_block_items(p_brace + 1, index);
		} else if (at_name == "keyframes" || at_name.ends_with("-keyframes")) {
			sheet.rules.write[index].type = CSS_RULE_KEYFRAMES;
			sheet.rules.write[index].at_mut().name = src.substr(pb, pe - pb);
		} else {
			sheet.rules.write[index].type = CSS_RULE_UNKNOWN_AT;
		}
		return index;
	}

	// One rule starting at i (after whitespace); -1 when there is none before p_limit.
	int parse_rule(int i, int p_limit) {
		i = skip_space_comments(i);
		if (i >= p_limit || i >= len) {
			return -1;
		}
		int j = scan_item_end(i);
		if (j >= len || j >= p_limit) {
			return -1;
		}
		if (src[j] == '{') {
			return parse_rule_with_prelude(i, j, -1);
		}
		if (src[j] == ';' && src[i] == '@') {
			// A statement at-rule: @import, @charset, @layer a, b;
			int index = sheet.rules.size();
			sheet.rules.push_back(CssRule());
			int k = i + 1;
			while (k < j && !is_space(src[k]) && src[k] != '(' && src[k] != '"' && src[k] != '\'') {
				k++;
			}
			String at_name = src.substr(i + 1, k - i - 1).to_lower();
			int pb = k, pe = j;
			trim_range(src, pb, pe);
			CssRule &r = sheet.rules.write[index];
			r.type = at_name == "import" ? CSS_RULE_IMPORT : CSS_RULE_UNKNOWN_AT;
			r.at_mut().at_name = StringName(at_name);
			r.span = { i, j + 1 };
			r.prelude_span = { pb, pe };
			return index;
		}
		// Stray '}' or ';': skip it.
		return parse_rule(j + 1, p_limit);
	}
};

} // namespace

void CssSourceScanner::scan(const String &p_source, CssStyleSheetData &r_sheet) {
	r_sheet = CssStyleSheetData();
	r_sheet.source = p_source;
	CssScan sc(p_source, r_sheet);
	int i = 0;
	while (true) {
		int r = sc.parse_rule(i, sc.len);
		if (r < 0) {
			break;
		}
		r_sheet.top_level.push_back(r);
		i = MAX(r_sheet.rules[r].span.end, i + 1);
	}
}

void CssSourceScanner::scan_declaration_list(const String &p_text, Vector<CssDeclaration> &r_declarations) {
	CssStyleSheetData sheet;
	CssScan sc(p_text, sheet);
	int i = 0;
	while (i < sc.len) {
		i = sc.skip_space_comments(i);
		if (i >= sc.len) {
			break;
		}
		if (p_text[i] == ';') {
			i++;
			continue;
		}
		int j = sc.scan_item_end(i);
		CssDeclaration d;
		int span_end = (j < sc.len && p_text[j] == ';') ? j + 1 : j;
		if (sc.parse_declaration(i, j, span_end, d)) {
			r_declarations.push_back(d);
		}
		i = j < sc.len ? j + 1 : j;
	}
}

String CssSourceScanner::get_prelude_text(const String &p_source, const CssRule &p_rule) {
	if (!p_rule.prelude_span.is_valid()) {
		return String();
	}
	int b = p_rule.prelude_span.begin, e = p_rule.prelude_span.end;
	trim_range(p_source, b, e);
	return p_source.substr(b, e - b);
}

// ---- Patcher ----

namespace {

Vector<SourceEdit> _fail(String *r_error, const String &p_message) {
	if (r_error) {
		*r_error = p_message;
	}
	return Vector<SourceEdit>();
}

struct DeclParts {
	int name_end = 0; // End of the name text.
	int colon = 0;
	int value_begin = 0;
	int value_end = 0; // Without !important.
	int text_end = 0; // End of the value including !important, without ';'.
	bool important = false;
};

bool _valid_span(const String &p_source, const SourceSpan &p_span) {
	return p_span.is_valid() && p_span.end >= p_span.begin && p_span.end <= p_source.length();
}

// Reads a declaration's own text, not relying on the parser's value span.
DeclParts _decl_parts(const String &p_source, const CssDeclaration &p_decl) {
	DeclParts d;
	int b = p_decl.span.begin, e = p_decl.span.end;
	int colon = b;
	while (colon < e && p_source[colon] != ':') {
		if (p_source[colon] == '/' && colon + 1 < e && p_source[colon + 1] == '*') {
			int c = p_source.find("*/", colon + 2);
			colon = c < 0 ? e : c + 1;
		}
		colon++;
	}
	d.colon = colon;
	d.name_end = colon;
	while (d.name_end > b && is_space(p_source[d.name_end - 1])) {
		d.name_end--;
	}
	if (e > b && p_source[e - 1] == ';') {
		e--;
	}
	d.value_begin = MIN(colon + 1, e);
	while (d.value_begin < e && is_space(p_source[d.value_begin])) {
		d.value_begin++;
	}
	int ve = e;
	while (ve > d.value_begin && is_space(p_source[ve - 1])) {
		ve--;
	}
	d.text_end = ve;
	d.value_end = ve;
	if (ve - d.value_begin >= 9 && p_source.substr(ve - 9, 9).to_lower() == "important") {
		int k = ve - 9;
		while (k > d.value_begin && is_space(p_source[k - 1])) {
			k--;
		}
		if (k > d.value_begin && p_source[k - 1] == '!') {
			d.important = true;
			int ie = k - 1;
			while (ie > d.value_begin && is_space(p_source[ie - 1])) {
				ie--;
			}
			d.value_end = ie;
		}
	}
	return d;
}

bool _is_name(const CssDeclaration &p_decl, const String &p_name) {
	String n = String(p_decl.name);
	return n == p_name || (!p_name.begins_with("--") && n == p_name.to_lower());
}

// A rule block's interior: just after '{' to just before '}'.
void _interior(const String &p_source, const CssRule &p_rule, int &r_begin, int &r_end) {
	r_begin = p_rule.block_span.begin + 1;
	r_end = p_rule.block_span.end;
	if (r_end > r_begin && r_end <= p_source.length() && p_source[r_end - 1] == '}') {
		r_end--;
	}
}

Vector<SourceEdit> _set_value(const String &p_source, const CssDeclaration &p_decl, const String &p_value, int p_important) {
	Vector<SourceEdit> edits;
	DeclParts d = _decl_parts(p_source, p_decl);
	String value = p_value.strip_edges();
	String old_value = p_source.substr(d.value_begin, d.value_end - d.value_begin);
	bool want_important = p_important < 0 ? d.important : p_important > 0;
	if (value == old_value && want_important == d.important) {
		return edits;
	}
	if (want_important == d.important) {
		edits.push_back(SourceEdit(d.value_begin, d.value_end, value));
	} else if (want_important) {
		edits.push_back(SourceEdit(d.value_begin, d.value_end, value + " !important"));
	} else {
		edits.push_back(SourceEdit(d.value_begin, d.text_end, value));
	}
	return edits;
}

// The edits that add `name: value;` to a block whose declarations are p_decls and whose interior is [p_ib, p_ie).
// p_owner_pos is a position on the line that holds the rule's selector, for the indentation of an empty block.
Vector<SourceEdit> _add_declaration(const String &p_source, const Vector<CssDeclaration> &p_decls, int p_ib, int p_ie, int p_owner_pos, const String &p_name, const String &p_value, bool p_important, bool p_list = false) {
	Vector<SourceEdit> edits;
	String eol = detect_eol(p_source);
	String value = p_value.strip_edges() + (p_important ? " !important" : "");
	String sep = ": ";
	if (!p_decls.is_empty()) {
		DeclParts lp = _decl_parts(p_source, p_decls[p_decls.size() - 1]);
		sep = p_source.substr(lp.name_end, lp.value_begin - lp.name_end);
		if (sep.find_char('\n') >= 0) {
			sep = ": ";
		}
	}
	String decl = p_name + sep + value;

	if (p_decls.is_empty() && p_list) {
		edits.push_back(SourceEdit(p_ib, p_ie, decl + ";"));
		return edits;
	}
	if (p_decls.is_empty()) {
		String interior = p_source.substr(p_ib, p_ie - p_ib);
		int brk = interior.find_char('\n');
		if (brk >= 0) {
			int pos = p_ib + brk + 1;
			edits.push_back(SourceEdit(pos, pos, line_indent(p_source, p_owner_pos) + detect_indent_unit(p_source) + decl + ";" + eol));
		} else {
			edits.push_back(SourceEdit(p_ib, p_ie, " " + decl + "; "));
		}
		return edits;
	}

	const CssDeclaration &last = p_decls[p_decls.size() - 1];
	int le = last.span.end;
	bool has_semicolon = le > 0 && p_source[le - 1] == ';';
	// Multi-line style: the last declaration starts its line and nothing but a comment follows it.
	bool block_style = false;
	if (!p_list && only_space_before_on_line(p_source, last.span.begin)) {
		int line_end = line_content_end(p_source, le);
		line_end = MIN(line_end, p_ie);
		String rest = p_source.substr(le, line_end - le).strip_edges();
		block_style = rest.is_empty() || (rest.begins_with("/*") && rest.ends_with("*/") && rest.find("*/") == rest.length() - 2);
		if (block_style && line_end < p_ie && le >= p_ie) {
			block_style = false;
		}
	}
	if (block_style) {
		int pos = MIN(line_content_end(p_source, le), p_ie);
		String indent = line_indent(p_source, last.span.begin);
		String added = eol + indent + decl + (has_semicolon ? ";" : "");
		if (!has_semicolon) {
			if (pos == le) {
				added = ";" + added;
				edits.push_back(SourceEdit(pos, pos, added));
			} else {
				edits.push_back(SourceEdit(le, le, ";"));
				edits.push_back(SourceEdit(pos, pos, added));
			}
		} else {
			edits.push_back(SourceEdit(pos, pos, added));
		}
		return edits;
	}
	// Single line: ` name: value;` after the last declaration, spaced like the block.
	String gap = (p_ib >= p_ie || is_space(p_source[p_ib])) ? " " : "";
	if (has_semicolon) {
		edits.push_back(SourceEdit(le, le, gap + decl + ";"));
	} else {
		edits.push_back(SourceEdit(le, le, "; " + decl));
	}
	return edits;
}

} // namespace

Vector<SourceEdit> CssSourcePatcher::set_declaration_at(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, const String &p_value, int p_important, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || p_declaration < 0 || p_declaration >= p_sheet.rules[p_rule].declarations.size()) {
		return _fail(r_error, "No such declaration.");
	}
	const CssDeclaration &d = p_sheet.rules[p_rule].declarations[p_declaration];
	if (!_valid_span(p_source, d.span)) {
		return _fail(r_error, "The declaration has no source span.");
	}
	return _set_value(p_source, d, p_value, p_important);
}

Vector<SourceEdit> CssSourcePatcher::set_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_name, const String &p_value, int p_important, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size()) {
		return _fail(r_error, "No such rule.");
	}
	const CssRule &rule = p_sheet.rules[p_rule];
	for (int i = rule.declarations.size() - 1; i >= 0; i--) {
		if (_is_name(rule.declarations[i], p_name)) {
			return set_declaration_at(p_source, p_sheet, p_rule, i, p_value, p_important, r_error);
		}
	}
	return add_declaration(p_source, p_sheet, p_rule, p_name, p_value, p_important > 0, r_error);
}

Vector<SourceEdit> CssSourcePatcher::add_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_name, const String &p_value, bool p_important, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size()) {
		return _fail(r_error, "No such rule.");
	}
	const CssRule &rule = p_sheet.rules[p_rule];
	if (!_valid_span(p_source, rule.block_span)) {
		return _fail(r_error, "The rule has no block in the source.");
	}
	int ib = 0, ie = 0;
	_interior(p_source, rule, ib, ie);
	String name = p_name.begins_with("--") ? p_name : p_name.to_lower();
	return _add_declaration(p_source, rule.declarations, ib, ie, rule.span.begin, name, p_value, p_important);
}

Vector<SourceEdit> CssSourcePatcher::remove_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || p_declaration < 0 || p_declaration >= p_sheet.rules[p_rule].declarations.size()) {
		return _fail(r_error, "No such declaration.");
	}
	const CssRule &rule = p_sheet.rules[p_rule];
	const CssDeclaration &d = rule.declarations[p_declaration];
	if (!_valid_span(p_source, d.span)) {
		return _fail(r_error, "The declaration has no source span.");
	}
	int b = d.span.begin, e = d.span.end;
	int ib = 0, ie = 0;
	_interior(p_source, rule, ib, ie);
	Vector<SourceEdit> edits;
	if (only_space_before_on_line(p_source, b) && only_space_after_on_line(p_source, e) && line_content_end(p_source, e) <= ie) {
		edits.push_back(SourceEdit(line_start(p_source, b), next_line_start(p_source, e), String()));
		return edits;
	}
	// Inline: also the blanks before it on its line.
	while (b > ib && (p_source[b - 1] == ' ' || p_source[b - 1] == '\t')) {
		b--;
	}
	edits.push_back(SourceEdit(b, e, String()));
	return edits;
}

Vector<SourceEdit> CssSourcePatcher::add_rule(const String &p_source, const String &p_selector, const Vector<String> &p_names, const Vector<String> &p_values) {
	String eol = detect_eol(p_source);
	String unit = detect_indent_unit(p_source);
	String text;
	int len = p_source.length();
	if (len > 0) {
		if (p_source[len - 1] != '\n') {
			text += eol;
		}
		text += eol; // A blank line between rules.
	}
	text += p_selector + " {" + eol;
	for (int i = 0; i < p_names.size(); i++) {
		text += unit + p_names[i] + ": " + (i < p_values.size() ? p_values[i] : String()) + ";" + eol;
	}
	text += "}" + eol;
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(len, len, text));
	return edits;
}

Vector<SourceEdit> CssSourcePatcher::remove_rule(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || !_valid_span(p_source, p_sheet.rules[p_rule].span)) {
		return _fail(r_error, "No such rule.");
	}
	int b = p_sheet.rules[p_rule].span.begin, e = p_sheet.rules[p_rule].span.end;
	if (only_space_before_on_line(p_source, b) && only_space_after_on_line(p_source, e)) {
		b = line_start(p_source, b);
		e = next_line_start(p_source, e);
	}
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(b, e, String()));
	return edits;
}

Vector<SourceEdit> CssSourcePatcher::rename_selector(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_selector, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || !_valid_span(p_source, p_sheet.rules[p_rule].prelude_span)) {
		return _fail(r_error, "No such rule.");
	}
	int b = p_sheet.rules[p_rule].prelude_span.begin, e = p_sheet.rules[p_rule].prelude_span.end;
	trim_range(p_source, b, e);
	Vector<SourceEdit> edits;
	if (p_source.substr(b, e - b) == p_selector.strip_edges()) {
		return edits;
	}
	edits.push_back(SourceEdit(b, e, p_selector.strip_edges()));
	return edits;
}

String CssSourcePatcher::set_declaration_in_list(const String &p_text, const String &p_name, const String &p_value) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	for (int i = decls.size() - 1; i >= 0; i--) {
		if (_is_name(decls[i], p_name)) {
			return SourceText::apply_edits(p_text, _set_value(p_text, decls[i], p_value, -1));
		}
	}
	return SourceText::apply_edits(p_text, _add_declaration(p_text, decls, p_text.length(), p_text.length(), 0, p_name, p_value, false, true));
}

String CssSourcePatcher::remove_declaration_from_list(const String &p_text, const String &p_name) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	Vector<SourceEdit> edits;
	for (int i = 0; i < decls.size(); i++) {
		if (_is_name(decls[i], p_name)) {
			int b = decls[i].span.begin;
			while (b > 0 && is_space(p_text[b - 1])) {
				b--;
			}
			int e = decls[i].span.end;
			if (b == 0) {
				while (e < p_text.length() && is_space(p_text[e])) {
					e++;
				}
			}
			edits.push_back(SourceEdit(b, e, String()));
		}
	}
	return SourceText::apply_edits(p_text, edits);
}

namespace {

bool _is_name_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '-' || p_c == '_';
}

String _written_name(const String &p_name) {
	const String name = p_name.strip_edges();
	return name.begins_with("--") ? name : name.to_lower();
}

bool _valid_property_name(const String &p_name) {
	if (p_name.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		if (!_is_name_char(p_name[i])) {
			return false;
		}
	}
	return true;
}

Vector<SourceEdit> _rename(const String &p_source, const CssDeclaration &p_decl, const String &p_name, String *p_error) {
	const String name = _written_name(p_name);
	if (!_valid_property_name(name)) {
		return _fail(p_error, "Not a property name.");
	}
	if (!_valid_span(p_source, p_decl.span)) {
		return _fail(p_error, "The declaration has no source span.");
	}
	const DeclParts d = _decl_parts(p_source, p_decl);
	Vector<SourceEdit> edits;
	if (p_source.substr(p_decl.span.begin, d.name_end - p_decl.span.begin) != name) {
		edits.push_back(SourceEdit(p_decl.span.begin, d.name_end, name));
	}
	return edits;
}

Vector<SourceEdit> _disable(const String &p_source, const CssDeclaration &p_decl, String *p_error) {
	if (!_valid_span(p_source, p_decl.span)) {
		return _fail(p_error, "The declaration has no source span.");
	}
	const DeclParts d = _decl_parts(p_source, p_decl);
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(p_decl.span.begin, p_decl.span.end, "/* " + p_source.substr(p_decl.span.begin, d.text_end - p_decl.span.begin) + "; */"));
	return edits;
}

// The comments of [p_ib, p_ie) that sit between declarations and read as `name: value;`.
void _find_disabled(const String &p_source, int p_ib, int p_ie, const Vector<SourceSpan> &p_skip, Vector<DisabledDeclaration> &r_out) {
	int i = p_ib;
	while (i < p_ie) {
		bool skipped = false;
		for (const SourceSpan &s : p_skip) {
			if (s.is_valid() && i >= s.begin && i < s.end) {
				i = s.end;
				skipped = true;
				break;
			}
		}
		if (skipped) {
			continue;
		}
		const char32_t c = p_source[i];
		if (c == '"' || c == '\'') {
			i++;
			while (i < p_ie && p_source[i] != c) {
				i += p_source[i] == '\\' ? 2 : 1;
			}
			i++;
			continue;
		}
		if (c != '/' || i + 1 >= p_ie || p_source[i + 1] != '*') {
			i++;
			continue;
		}
		int close = p_source.find("*/", i + 2);
		if (close < 0 || close + 2 > p_ie) {
			break;
		}
		const int end = close + 2;
		String inner = p_source.substr(i + 2, close - i - 2).strip_edges();
		if (inner.ends_with(";")) {
			inner = inner.substr(0, inner.length() - 1).strip_edges();
			const int colon = inner.find_char(':');
			if (colon > 0) {
				const String name = inner.substr(0, colon).strip_edges();
				String value = inner.substr(colon + 1).strip_edges();
				bool important = false;
				const int imp = value.to_lower().rfind("!important");
				if (imp >= 0 && value.substr(imp + 10).strip_edges().is_empty()) {
					important = true;
					value = value.substr(0, imp).strip_edges();
				}
				const String lower = name.begins_with("--") ? name : name.to_lower();
				if (!value.is_empty() && _valid_property_name(lower) && (lower.begins_with("--") || css_property_from_name(StringName(lower)) != CSS_PROP_INVALID)) {
					DisabledDeclaration dd;
					dd.begin = i;
					dd.end = end;
					dd.name = lower;
					dd.value = value;
					dd.important = important;
					r_out.push_back(dd);
				}
			}
		}
		i = end;
	}
}

} // namespace

Vector<SourceEdit> CssSourcePatcher::rename_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, const String &p_name, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || p_declaration < 0 || p_declaration >= p_sheet.rules[p_rule].declarations.size()) {
		return _fail(r_error, "No such declaration.");
	}
	return _rename(p_source, p_sheet.rules[p_rule].declarations[p_declaration], p_name, r_error);
}

Vector<SourceEdit> CssSourcePatcher::disable_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, String *r_error) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || p_declaration < 0 || p_declaration >= p_sheet.rules[p_rule].declarations.size()) {
		return _fail(r_error, "No such declaration.");
	}
	return _disable(p_source, p_sheet.rules[p_rule].declarations[p_declaration], r_error);
}

void CssSourcePatcher::find_disabled_declarations(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, Vector<DisabledDeclaration> &r_out) {
	if (p_rule < 0 || p_rule >= p_sheet.rules.size() || !_valid_span(p_source, p_sheet.rules[p_rule].block_span)) {
		return;
	}
	const CssRule &rule = p_sheet.rules[p_rule];
	int ib = 0, ie = 0;
	_interior(p_source, rule, ib, ie);
	Vector<SourceSpan> skip;
	for (const CssDeclaration &d : rule.declarations) {
		skip.push_back(d.span);
	}
	for (int n : rule.nested_rules) {
		if (n >= 0 && n < p_sheet.rules.size()) {
			skip.push_back(p_sheet.rules[n].span);
		}
	}
	_find_disabled(p_source, ib, ie, skip, r_out);
}

Vector<SourceEdit> CssSourcePatcher::enable_declaration(const String &p_source, const DisabledDeclaration &p_disabled) {
	Vector<SourceEdit> edits;
	if (p_disabled.begin < 0 || p_disabled.end > p_source.length() || p_disabled.end <= p_disabled.begin) {
		return edits;
	}
	const String inner = p_source.substr(p_disabled.begin + 2, p_disabled.end - p_disabled.begin - 4).strip_edges();
	edits.push_back(SourceEdit(p_disabled.begin, p_disabled.end, inner));
	return edits;
}

Vector<SourceEdit> CssSourcePatcher::rename_declaration_in_list(const String &p_text, int p_declaration, const String &p_name, String *r_error) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	if (p_declaration < 0 || p_declaration >= decls.size()) {
		return _fail(r_error, "No such declaration.");
	}
	return _rename(p_text, decls[p_declaration], p_name, r_error);
}

Vector<SourceEdit> CssSourcePatcher::remove_declaration_at_in_list(const String &p_text, int p_declaration, String *r_error) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	if (p_declaration < 0 || p_declaration >= decls.size() || !_valid_span(p_text, decls[p_declaration].span)) {
		return _fail(r_error, "No such declaration.");
	}
	int b = decls[p_declaration].span.begin;
	int e = decls[p_declaration].span.end;
	while (b > 0 && is_space(p_text[b - 1])) {
		b--;
	}
	if (b == 0) {
		while (e < p_text.length() && is_space(p_text[e])) {
			e++;
		}
	}
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(b, e, String()));
	return edits;
}

Vector<SourceEdit> CssSourcePatcher::set_declaration_at_in_list(const String &p_text, int p_declaration, const String &p_value, int p_important, String *r_error) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	if (p_declaration < 0 || p_declaration >= decls.size() || !_valid_span(p_text, decls[p_declaration].span)) {
		return _fail(r_error, "No such declaration.");
	}
	return _set_value(p_text, decls[p_declaration], p_value, p_important);
}

Vector<SourceEdit> CssSourcePatcher::disable_declaration_in_list(const String &p_text, int p_declaration, String *r_error) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	if (p_declaration < 0 || p_declaration >= decls.size()) {
		return _fail(r_error, "No such declaration.");
	}
	return _disable(p_text, decls[p_declaration], r_error);
}

void CssSourcePatcher::find_disabled_declarations_in_list(const String &p_text, Vector<DisabledDeclaration> &r_out) {
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(p_text, decls);
	Vector<SourceSpan> skip;
	for (const CssDeclaration &d : decls) {
		skip.push_back(d.span);
	}
	_find_disabled(p_text, 0, p_text.length(), skip, r_out);
}

} // namespace HtmlUI
