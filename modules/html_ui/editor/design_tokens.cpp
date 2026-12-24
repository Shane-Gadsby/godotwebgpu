/**************************************************************************/
/*  design_tokens.cpp                                                     */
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

#include "design_tokens.h"

#include "../css/css_types.h"
#include "css_source_patcher.h"

#include "core/math/color.h"

namespace HtmlUI {

namespace {

bool is_token_selector_part(const String &p_part) {
	const String s = p_part.strip_edges().to_lower();
	if (s.begins_with(":root") || s.begins_with("html") || s.begins_with("body")) {
		return true;
	}
	if (s.begins_with("[data-theme") || s.begins_with("[data-mode") || s.begins_with("[data-color-scheme")) {
		return true;
	}
	return s.begins_with(".theme") || s.begins_with(".dark") || s.begins_with(".light");
}

bool is_token_selector(const String &p_selector) {
	if (p_selector.strip_edges().is_empty()) {
		return false;
	}
	int depth = 0;
	int start = 0;
	Vector<String> parts;
	for (int i = 0; i < p_selector.length(); i++) {
		const char32_t c = p_selector[i];
		if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth = MAX(0, depth - 1);
		} else if (c == ',' && depth == 0) {
			parts.push_back(p_selector.substr(start, i - start));
			start = i + 1;
		}
	}
	parts.push_back(p_selector.substr(start));
	for (const String &p : parts) {
		if (!is_token_selector_part(p)) {
			return false;
		}
	}
	return true;
}

String simple_selector(const String &p_selector) {
	return p_selector.strip_edges().replace("\n", " ").replace("\t", " ").replace("  ", " ");
}

bool is_colour_value(const String &p_value) {
	const String v = p_value.strip_edges().to_lower();
	if (v.begins_with("#")) {
		const String hex = v.substr(1);
		if (hex.length() != 3 && hex.length() != 4 && hex.length() != 6 && hex.length() != 8) {
			return false;
		}
		for (int i = 0; i < hex.length(); i++) {
			const char32_t c = hex[i];
			if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
				return false;
			}
		}
		return true;
	}
	for (const char *fn : { "rgb(", "rgba(", "hsl(", "hsla(", "hwb(", "lab(", "lch(", "oklab(", "oklch(", "color(", "color-mix(" }) {
		if (v.begins_with(fn) && v.ends_with(")")) {
			return true;
		}
	}
	if (v == "transparent" || v == "currentcolor") {
		return true;
	}
	return Color::find_named_color(v) >= 0;
}

bool is_font_value(const String &p_name, const String &p_value) {
	const String n = p_name.to_lower();
	if (n.contains("font") || n.contains("family") || n.contains("typeface")) {
		return !p_value.contains("calc(") && !(p_value.length() > 0 && p_value[0] >= '0' && p_value[0] <= '9');
	}
	const String v = p_value.to_lower();
	for (const char *g : { "sans-serif", "serif", "monospace", "system-ui", "cursive", "fantasy", "ui-sans-serif", "ui-serif", "ui-monospace" }) {
		if (v.contains(g)) {
			return true;
		}
	}
	return false;
}

} // namespace

bool DesignTokens::parse_number(const String &p_value, double &r_number, String &r_unit) {
	const String v = p_value.strip_edges();
	int i = 0;
	const int n = v.length();
	if (i < n && (v[i] == '-' || v[i] == '+')) {
		i++;
	}
	int digits = 0;
	while (i < n && ((v[i] >= '0' && v[i] <= '9') || v[i] == '.')) {
		digits += v[i] != '.';
		i++;
	}
	if (digits == 0) {
		return false;
	}
	const String number = v.substr(0, i);
	const String unit = v.substr(i).to_lower();
	static const char *const UNITS[] = { "", "px", "rem", "em", "%", "vw", "vh", "vmin", "vmax", "pt", "ch", "ex", "cm", "mm", "in", "pc", "s", "ms", "deg", "fr", nullptr };
	bool known = false;
	for (int u = 0; UNITS[u]; u++) {
		known = known || unit == UNITS[u];
	}
	if (!known || !number.is_valid_float()) {
		return false;
	}
	r_number = number.to_float();
	r_unit = unit;
	return true;
}

String DesignTokens::format_number(double p_number) {
	String s = String::num(p_number, 4);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s == "-0" ? String("0") : s;
}

DesignToken::Kind DesignTokens::kind_of(const String &p_name, const String &p_value) {
	double number = 0;
	String unit;
	if (is_colour_value(p_value)) {
		return DesignToken::COLOUR;
	}
	if (parse_number(p_value, number, unit)) {
		return DesignToken::SIZE;
	}
	if (is_font_value(p_name, p_value)) {
		return DesignToken::FONT;
	}
	return DesignToken::OTHER;
}

String DesignTokens::kind_name(DesignToken::Kind p_kind) {
	switch (p_kind) {
		case DesignToken::COLOUR:
			return "Colours";
		case DesignToken::SIZE:
			return "Sizes and numbers";
		case DesignToken::FONT:
			return "Fonts";
		default:
			return "Other";
	}
}

Vector<DesignToken> DesignTokens::read(const String &p_text) {
	Vector<DesignToken> out;
	CssStyleSheetData sheet;
	CssSourceScanner::scan(p_text, sheet);
	for (int index : sheet.top_level) {
		const CssRule &rule = sheet.rules[index];
		if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid()) {
			continue;
		}
		const String selector = simple_selector(CssSourceScanner::get_prelude_text(p_text, rule));
		if (!is_token_selector(selector)) {
			continue;
		}
		for (const CssDeclaration &d : rule.declarations) {
			const String name = d.name;
			if (!name.begins_with("--") || !d.value_span.is_valid()) {
				continue;
			}
			DesignToken t;
			t.name = name;
			t.value = p_text.substr(d.value_span.begin, d.value_span.end - d.value_span.begin).strip_edges();
			t.important = d.important;
			if (t.value.ends_with("!important")) {
				t.value = t.value.trim_suffix("!important").strip_edges();
			}
			t.selector = selector;
			t.rule = index;
			t.alias = t.value.begins_with("var(") && t.value.ends_with(")");
			t.kind = kind_of(name, t.value);
			out.push_back(t);
		}
	}
	// An alias is of the kind of what it names (the first token of that name, :root's before a variant's).
	for (int pass = 0; pass < 3; pass++) {
		for (DesignToken &t : out) {
			if (!t.alias) {
				continue;
			}
			const String inner = t.value.substr(4, t.value.length() - 5);
			const String target = inner.get_slice(",", 0).strip_edges();
			for (const DesignToken &o : out) {
				if (o.name == target && !(o.alias && o.name == t.name)) {
					t.kind = o.kind;
					break;
				}
			}
		}
	}
	return out;
}

Vector<SourceEdit> DesignTokens::set_value(const String &p_text, const String &p_selector, const String &p_name, const String &p_value, String *r_error) {
	CssStyleSheetData sheet;
	CssSourceScanner::scan(p_text, sheet);
	for (int index : sheet.top_level) {
		const CssRule &rule = sheet.rules[index];
		if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid()) {
			continue;
		}
		if (simple_selector(CssSourceScanner::get_prelude_text(p_text, rule)) != p_selector) {
			continue;
		}
		for (int i = 0; i < rule.declarations.size(); i++) {
			if (String(rule.declarations[i].name) == p_name) {
				return CssSourcePatcher::set_declaration_at(p_text, sheet, index, i, p_value, -1, r_error);
			}
		}
	}
	if (r_error) {
		*r_error = vformat("No token %s in %s.", p_name, p_selector);
	}
	return Vector<SourceEdit>();
}

} // namespace HtmlUI
