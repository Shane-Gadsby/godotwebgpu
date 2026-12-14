/**************************************************************************/
/*  style_tools.cpp                                                       */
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

#include "style_tools.h"

#include "core/variant/variant.h"

namespace HtmlUI {

namespace {

struct NumberToken {
	int begin = 0; // The sign, if any.
	int end = 0; // After the digits.
	int unit_end = 0; // After the unit.
};

bool _is_word_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '_' || p_c == '#' || p_c == '-';
}

Vector<NumberToken> _find_numbers(const String &p_text) {
	Vector<NumberToken> out;
	const int n = p_text.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		const bool digit = c >= '0' && c <= '9';
		const bool dot = c == '.' && i + 1 < n && p_text[i + 1] >= '0' && p_text[i + 1] <= '9';
		const bool sign = (c == '-' || c == '+') && i + 1 < n && ((p_text[i + 1] >= '0' && p_text[i + 1] <= '9') || (p_text[i + 1] == '.' && i + 2 < n && p_text[i + 2] >= '0' && p_text[i + 2] <= '9'));
		if (!digit && !dot && !sign) {
			// Skip the rest of a word, so the digits of a name or colour stay out.
			if (_is_word_char(c)) {
				while (i < n && _is_word_char(p_text[i])) {
					i++;
				}
			} else {
				i++;
			}
			continue;
		}
		// A number starts here unless it is part of a word ("h1", "#e3a", "a-1").
		if (i > 0 && _is_word_char(p_text[i - 1]) && !sign) {
			while (i < n && _is_word_char(p_text[i])) {
				i++;
			}
			continue;
		}
		if (sign && i > 0 && _is_word_char(p_text[i - 1]) && p_text[i - 1] != '-') {
			i++;
			continue;
		}
		NumberToken t;
		t.begin = i;
		int j = i + (sign ? 1 : 0);
		while (j < n && ((p_text[j] >= '0' && p_text[j] <= '9') || p_text[j] == '.')) {
			j++;
		}
		t.end = j;
		while (j < n && (((p_text[j] >= 'a' && p_text[j] <= 'z') || (p_text[j] >= 'A' && p_text[j] <= 'Z')) || p_text[j] == '%')) {
			j++;
		}
		t.unit_end = j;
		out.push_back(t);
		i = j;
	}
	return out;
}

String _format_number(double p_value) {
	const double v = Math::round(p_value * 10000.0) / 10000.0;
	if (Math::abs(v) < 0.00005) {
		return "0";
	}
	String s = String::num(v, 4);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

} // namespace

String StyleTools::step_value(const String &p_text, int p_caret, double p_amount, int *r_caret) {
	const Vector<NumberToken> numbers = _find_numbers(p_text);
	if (r_caret) {
		*r_caret = p_caret;
	}
	if (numbers.is_empty()) {
		return p_text;
	}
	int best = 0;
	int best_distance = INT32_MAX;
	for (int i = 0; i < numbers.size(); i++) {
		const NumberToken &t = numbers[i];
		const int distance = p_caret < t.begin ? t.begin - p_caret : (p_caret > t.unit_end ? p_caret - t.unit_end : 0);
		if (distance < best_distance) {
			best_distance = distance;
			best = i;
		}
	}
	const NumberToken &t = numbers[best];
	const double value = p_text.substr(t.begin, t.end - t.begin).to_float() + p_amount;
	const String number = _format_number(value);
	if (r_caret) {
		*r_caret = t.begin + number.length();
	}
	return p_text.substr(0, t.begin) + number + p_text.substr(t.end);
}

String StyleTools::specificity_text(int64_t p_specificity) {
	return vformat("%d, %d, %d", int((p_specificity >> 20) & 1023), int((p_specificity >> 10) & 1023), int(p_specificity & 1023));
}

String StyleTools::declaration_tooltip(const Dictionary &p_rule, const Dictionary &p_decl, const Array &p_sections) {
	const String kind = p_rule.get("kind", String());
	const String selector = p_rule.get("selector", String());
	const int64_t specificity = p_rule.get("specificity", int64_t(0));
	String text;
	if (kind == "inline") {
		text = "The element's style attribute, which beats every selector.";
	} else if (kind == "ua") {
		text = vformat("User agent rule %s.", selector);
	} else {
		text = vformat("%s, specificity (%s).", selector, specificity_text(specificity));
	}
	if (bool(p_decl.get("invalid", false)) && !bool(p_decl.get("disabled", false))) {
		return vformat("%s The declaration is ignored.\n%s", String(p_decl.get("invalid_reason", String("Invalid declaration."))), text);
	}
	if (!bool(p_decl.get("overridden", false)) || bool(p_decl.get("disabled", false))) {
		return text;
	}
	// What won: the first declaration of the property that is not struck out, strongest rule first.
	const String property = p_decl.get("property", String());
	for (int s = 0; s < p_sections.size(); s++) {
		const Array rules = Dictionary(p_sections[s]).get("rules", Array());
		for (int r = 0; r < rules.size(); r++) {
			const Dictionary rule = rules[r];
			const Array decls = rule.get("decls", Array());
			for (int d = 0; d < decls.size(); d++) {
				const Dictionary decl = decls[d];
				if (String(decl.get("property", String())) != property || bool(decl.get("overridden", false)) || bool(decl.get("disabled", false))) {
					continue;
				}
				const String win_kind = rule.get("kind", String());
				const String win_selector = rule.get("selector", String());
				const int64_t win_spec = rule.get("specificity", int64_t(0));
				String why;
				if (bool(decl.get("important", false)) && !bool(p_decl.get("important", false))) {
					why = vformat("Overridden by !important in %s.", win_selector);
				} else if (win_kind == "inline") {
					why = "Overridden by the element's style attribute.";
				} else if (bool(rule.get("inherited", false)) != bool(p_rule.get("inherited", false))) {
					why = vformat("Overridden by %s, which sets it on the element itself.", win_selector);
				} else if (win_spec > specificity) {
					why = vformat("Overridden by %s: its specificity (%s) is higher.", win_selector, specificity_text(win_spec));
				} else if (win_spec == specificity) {
					why = vformat("Overridden by %s: the same specificity, and it comes later.", win_selector);
				} else {
					why = vformat("Overridden by %s.", win_selector);
				}
				return text + "\n" + why;
			}
		}
	}
	return text + "\nOverridden by another declaration.";
}

String StyleTools::rule_text(const Dictionary &p_rule) {
	String out = String(p_rule.get("selector", String())) + " {\n";
	const Array decls = p_rule.get("decls", Array());
	for (int i = 0; i < decls.size(); i++) {
		const Dictionary d = decls[i];
		const String line = vformat("%s: %s%s;", String(d.get("property", String())), String(d.get("value", String())), bool(d.get("important", false)) ? " !important" : "");
		out += bool(d.get("disabled", false)) ? "\t/* " + line + " */\n" : "\t" + line + "\n";
	}
	return out + "}\n";
}

String StyleTools::own_declarations_text(const Array &p_sections) {
	String out;
	if (p_sections.is_empty()) {
		return out;
	}
	const Array rules = Dictionary(p_sections[0]).get("rules", Array());
	for (int r = 0; r < rules.size(); r++) {
		const Dictionary rule = rules[r];
		if (String(rule.get("kind", String())) == "ua") {
			continue;
		}
		const Array decls = rule.get("decls", Array());
		for (int i = 0; i < decls.size(); i++) {
			const Dictionary d = decls[i];
			if (bool(d.get("overridden", false)) || bool(d.get("disabled", false))) {
				continue;
			}
			out += vformat("%s: %s%s;\n", String(d.get("property", String())), String(d.get("value", String())), bool(d.get("important", false)) ? " !important" : "");
		}
	}
	return out;
}

Vector<StyleDiffLine> StyleTools::diff_lines(const String &p_old, const String &p_new, int p_context) {
	Vector<StyleDiffLine> out;
	if (p_old == p_new) {
		return out;
	}
	const Vector<String> a = p_old.split("\n", true);
	const Vector<String> b = p_new.split("\n", true);
	int prefix = 0;
	while (prefix < a.size() && prefix < b.size() && a[prefix] == b[prefix]) {
		prefix++;
	}
	int suffix = 0;
	while (suffix < a.size() - prefix && suffix < b.size() - prefix && a[a.size() - 1 - suffix] == b[b.size() - 1 - suffix]) {
		suffix++;
	}
	const int n = a.size() - prefix - suffix;
	const int m = b.size() - prefix - suffix;
	// The middle: a longest common subsequence while it is small, else the whole middle is replaced.
	Vector<StyleDiffLine> middle;
	if ((int64_t)n * m <= 4000000) {
		Vector<int> table;
		table.resize((n + 1) * (m + 1));
		table.fill(0);
		int *t = table.ptrw();
		for (int i = n - 1; i >= 0; i--) {
			for (int j = m - 1; j >= 0; j--) {
				t[i * (m + 1) + j] = a[prefix + i] == b[prefix + j] ? t[(i + 1) * (m + 1) + j + 1] + 1 : MAX(t[(i + 1) * (m + 1) + j], t[i * (m + 1) + j + 1]);
			}
		}
		int i = 0, j = 0;
		while (i < n || j < m) {
			StyleDiffLine l;
			if (i < n && j < m && a[prefix + i] == b[prefix + j]) {
				l.kind = ' ';
				l.text = a[prefix + i];
				l.old_line = prefix + i + 1;
				l.new_line = prefix + j + 1;
				i++;
				j++;
			} else if (i < n && (j == m || t[(i + 1) * (m + 1) + j] >= t[i * (m + 1) + j + 1])) {
				l.kind = '-'; // A removal comes before the addition that replaces it.
				l.text = a[prefix + i];
				l.old_line = prefix + i + 1;
				i++;
			} else {
				l.kind = '+';
				l.text = b[prefix + j];
				l.new_line = prefix + j + 1;
				j++;
			}
			middle.push_back(l);
		}
	} else {
		for (int i = 0; i < n; i++) {
			StyleDiffLine l;
			l.kind = '-';
			l.text = a[prefix + i];
			l.old_line = prefix + i + 1;
			middle.push_back(l);
		}
		for (int j = 0; j < m; j++) {
			StyleDiffLine l;
			l.kind = '+';
			l.text = b[prefix + j];
			l.new_line = prefix + j + 1;
			middle.push_back(l);
		}
	}
	// Keep the changes and the unchanged lines within p_context of one.
	Vector<bool> keep;
	keep.resize(middle.size());
	for (int i = 0; i < middle.size(); i++) {
		keep.write[i] = middle[i].kind != ' ';
	}
	Vector<bool> shown = keep;
	for (int i = 0; i < middle.size(); i++) {
		if (keep[i]) {
			for (int k = MAX(0, i - p_context); k <= MIN(middle.size() - 1, i + p_context); k++) {
				shown.write[k] = true;
			}
		}
	}
	// Context before the middle and after it, which the prefix and suffix hold.
	for (int k = MAX(0, prefix - p_context); k < prefix; k++) {
		StyleDiffLine l;
		l.kind = ' ';
		l.text = a[k];
		l.old_line = k + 1;
		l.new_line = k + 1;
		out.push_back(l);
	}
	for (int i = 0; i < middle.size(); i++) {
		if (shown[i]) {
			out.push_back(middle[i]);
		}
	}
	for (int k = 0; k < MIN(p_context, suffix); k++) {
		StyleDiffLine l;
		l.kind = ' ';
		l.text = a[a.size() - suffix + k];
		l.old_line = a.size() - suffix + k + 1;
		l.new_line = b.size() - suffix + k + 1;
		out.push_back(l);
	}
	return out;
}

} // namespace HtmlUI
