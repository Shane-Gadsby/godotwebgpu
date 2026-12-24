/**************************************************************************/
/*  css_lint.cpp                                                          */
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

#include "css_lint.h"

#include "css_values.h"

namespace HtmlUI {

const char *CssWarning::kind_name(Kind p_kind) {
	switch (p_kind) {
		case SYNTAX:
			return "syntax";
		case INVALID_SELECTOR:
			return "invalid_selector";
		case UNKNOWN_PROPERTY:
			return "unknown_property";
		case INVALID_VALUE:
			return "invalid_value";
		case UNSUPPORTED_AT_RULE:
			return "unsupported_at_rule";
		case UNKNOWN_MEDIA_FEATURE:
			return "unknown_media_feature";
	}
	return "syntax";
}

String css_declaration_invalid_reason(const StringName &p_name, const CssTokenList &p_value) {
	if (String(p_name).begins_with("--")) {
		return String();
	}
	if (!css_is_supported_property(p_name)) {
		return "Unknown property name.";
	}
	if (!css_declaration_is_valid(p_name, p_value)) {
		return "Invalid property value.";
	}
	return String();
}

void css_offset_to_line_column(const String &p_source, int p_offset, int &r_line, int &r_column) {
	const int length = p_source.length();
	p_offset = CLAMP(p_offset, 0, length);
	int line = 1;
	int line_start = 0;
	for (int i = 0; i < p_offset; i++) {
		const char32_t c = p_source[i];
		if (c == '\n' || c == '\f' || (c == '\r' && (i + 1 >= length || p_source[i + 1] != '\n'))) {
			line++;
			line_start = i + 1;
		}
	}
	r_line = line;
	r_column = p_offset - line_start + 1;
}

namespace {

String slice(const String &p_source, const SourceSpan &p_span) {
	if (!p_span.is_valid() || p_span.end < p_span.begin || p_span.end > p_source.length()) {
		return String();
	}
	return p_source.substr(p_span.begin, p_span.end - p_span.begin).strip_edges();
}

void add_warning(const String &p_source, Vector<CssWarning> &r_out, CssWarning p_warning) {
	if (p_warning.offset >= 0) {
		css_offset_to_line_column(p_source, p_warning.offset, p_warning.line, p_warning.column);
	}
	r_out.push_back(p_warning);
}

// A declaration the cascade would drop.
void lint_declaration(const String &p_source, const CssDeclaration &p_decl, const String &p_selector, Vector<CssWarning> &r_out) {
	const String name = p_decl.name;
	if (name.begins_with("--")) {
		return;
	}
	CssWarning w;
	w.property = name;
	w.selector = p_selector;
	w.value = slice(p_source, p_decl.value_span);
	w.offset = p_decl.span.begin;
	if (!css_is_supported_property(p_decl.name)) {
		if (css_is_ignored_hint_property(p_decl.name)) {
			return; // A hint with nothing to change here (`-webkit-font-smoothing`, `text-size-adjust`): every reset writes it, so it is no finding.
		}
		w.kind = CssWarning::UNKNOWN_PROPERTY;
		w.range_begin = p_decl.span.begin;
		w.range_end = p_decl.span.begin + name.length();
		w.message = vformat("Unknown or unsupported property '%s', the declaration is ignored.", name);
		add_warning(p_source, r_out, w);
		return;
	}
	if (!css_declaration_is_valid(p_decl.name, p_decl.value)) {
		w.kind = CssWarning::INVALID_VALUE;
		w.range_begin = p_decl.value_span.begin;
		w.range_end = p_decl.value_span.end;
		w.message = w.value.is_empty() ? vformat("'%s' has no value, the declaration is ignored.", name) : vformat("'%s' is not a value this engine accepts for '%s', the declaration is ignored.", w.value, name);
		add_warning(p_source, r_out, w);
	}
}

} // namespace

void css_lint_sheet(const CssStyleSheetData &p_sheet, Vector<CssWarning> &r_warnings) {
	const String &src = p_sheet.source;
	Vector<CssWarning> found;

	// The parser's errors are "line:column: message".
	for (const String &e : p_sheet.errors) {
		const int c1 = e.find_char(':');
		const int c2 = c1 < 0 ? -1 : e.find_char(':', c1 + 1);
		if (c1 < 0 || c2 < 0) {
			continue;
		}
		CssWarning w;
		w.line = e.substr(0, c1).to_int();
		w.column = e.substr(c1 + 1, c2 - c1 - 1).to_int();
		w.message = e.substr(c2 + 1).strip_edges();
		w.kind = w.message.begins_with("invalid selector") ? CssWarning::INVALID_SELECTOR : CssWarning::SYNTAX;
		// The offset, so the findings sort with the rest.
		int line = 1, at = 0;
		while (line < w.line && at < src.length()) {
			const char32_t c = src[at];
			if (c == '\n' || c == '\f' || (c == '\r' && (at + 1 >= src.length() || src[at + 1] != '\n'))) {
				line++;
			}
			at++;
		}
		w.offset = MIN(at + w.column - 1, src.length());
		found.push_back(w);
	}

	for (int i = 0; i < p_sheet.rules.size(); i++) {
		const CssRule &rule = p_sheet.rules[i];
		switch (rule.type) {
			case CSS_RULE_STYLE: {
				const String selector = slice(src, rule.prelude_span);
				for (const CssDeclaration &d : rule.declarations) {
					lint_declaration(src, d, selector, found);
				}
			} break;
			case CSS_RULE_KEYFRAMES: {
				for (const CssKeyframe &k : rule.at().keyframes) {
					for (const CssDeclaration &d : k.declarations) {
						lint_declaration(src, d, "@keyframes " + rule.at().name, found);
					}
				}
			} break;
			case CSS_RULE_MEDIA: {
				Vector<CssMediaProblem> problems;
				css_media_query_problems(rule.at().prelude, problems);

				const String prelude = slice(src, rule.prelude_span);
				for (const CssMediaProblem &p : problems) {
					CssWarning w;
					w.kind = CssWarning::UNKNOWN_MEDIA_FEATURE;
					w.message = p.message;
					w.property = p.name;
					w.value = slice(src, p.span);
					w.selector = "@media " + prelude;
					w.offset = p.span.begin;
					w.range_begin = p.span.begin;
					w.range_end = p.span.end;
					add_warning(src, found, w);
				}
			} break;
			case CSS_RULE_UNKNOWN_AT: {
				const String name = rule.at().at_name;
				if (name == "charset") {
					break; // The text was decoded already.
				}
				CssWarning w;
				w.kind = CssWarning::UNSUPPORTED_AT_RULE;
				w.selector = "@" + name + (rule.prelude_span.is_valid() ? " " + slice(src, rule.prelude_span) : String());
				w.message = vformat("@%s is not supported, the rule%s is ignored.", name, rule.at().child_rules.is_empty() ? String() : String(" and the rules inside it"));
				w.offset = rule.span.begin;
				w.range_begin = rule.span.begin;
				w.range_end = rule.span.begin + 1 + name.length();
				add_warning(src, found, w);
			} break;
			default:
				break;
		}
	}

	// Source order; a stable insertion sort, so findings at one place keep the order they were found in.
	for (int i = 1; i < found.size(); i++) {
		for (int j = i; j > 0 && found[j - 1].offset > found[j].offset; j--) {
			SWAP(found.write[j - 1], found.write[j]);
		}
	}
	for (const CssWarning &w : found) {
		r_warnings.push_back(w);
	}
}

void css_lint_declaration_text(const String &p_text, Vector<CssWarning> &r_warnings) {
	Vector<CssDeclaration> decls;
	css_parse_declaration_list(p_text, decls);
	for (const CssDeclaration &d : decls) {
		lint_declaration(p_text, d, String(), r_warnings);
	}
}

} // namespace HtmlUI
