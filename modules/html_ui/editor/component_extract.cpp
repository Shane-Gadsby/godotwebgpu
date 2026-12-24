/**************************************************************************/
/*  component_extract.cpp                                                 */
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

#include "component_extract.h"

#include "../css/css_types.h"
#include "css_source_patcher.h"

#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

bool is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '-' || p_c == '_' || p_c > 127;
}

// What one selector (no comma at its top level) names: the classes and ids, and whether one of them is outside any parentheses (an
// anchor: `p:not(.x)` has no anchor, it styles every p).
struct SelectorNames {
	Vector<String> names; // ".card", "#hero"
	bool anchored = false;
	bool usable = true; // False for escapes and nesting, which are not read.
};

SelectorNames names_of(const String &p_selector) {
	SelectorNames out;
	int depth = 0;
	int bracket = 0;
	char32_t quote = 0;
	const int n = p_selector.length();
	for (int i = 0; i < n; i++) {
		const char32_t c = p_selector[i];
		if (quote) {
			quote = c == quote ? 0 : quote;
			continue;
		}
		if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '\\' || c == '&') {
			out.usable = false;
		} else if (c == '[') {
			bracket++;
		} else if (c == ']') {
			bracket = MAX(0, bracket - 1);
		} else if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth = MAX(0, depth - 1);
		} else if ((c == '.' || c == '#') && bracket == 0) {
			int j = i + 1;
			while (j < n && is_ident_char(p_selector[j])) {
				j++;
			}
			if (j > i + 1) {
				out.names.push_back(p_selector.substr(i, j - i));
				out.anchored = out.anchored || depth == 0;
				i = j - 1;
			}
		}
	}
	return out;
}

// The selector list split at its top-level commas.
Vector<String> split_list(const String &p_prelude) {
	Vector<String> parts;
	int depth = 0;
	char32_t quote = 0;
	int start = 0;
	for (int i = 0; i < p_prelude.length(); i++) {
		const char32_t c = p_prelude[i];
		if (quote) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth = MAX(0, depth - 1);
		} else if (c == ',' && depth == 0) {
			parts.push_back(p_prelude.substr(start, i - start));
			start = i + 1;
		}
	}
	parts.push_back(p_prelude.substr(start));
	return parts;
}

void collect_names(const HtmlSourceTree &p_tree, int p_node, HashSet<String> &r_names) {
	const HtmlSourceNode &n = p_tree.get(p_node);
	for (const HtmlSourceNode::Attr &a : n.attributes) {
		if (a.name == "id" && !a.value.is_empty()) {
			r_names.insert("#" + a.value);
		} else if (a.name == "class") {
			for (const String &c : a.value.split(" ", false)) {
				r_names.insert("." + c.strip_edges());
			}
		} else if (a.name.begins_with("bind:class.") || a.name.begins_with("class:")) {
			const String rest = a.name.begins_with("class:") ? a.name.substr(6) : a.name.substr(11);
			r_names.insert("." + rest.get_slice(".", 0));
		}
	}
}

void collect_subtree(const HtmlSourceTree &p_tree, int p_node, HashSet<String> &r_names, HashSet<int> &r_nodes) {
	r_nodes.insert(p_node);
	if (p_tree.get(p_node).type == HtmlSourceNode::ELEMENT) {
		collect_names(p_tree, p_node, r_names);
	}
	for (int c : p_tree.get(p_node).children) {
		collect_subtree(p_tree, c, r_names, r_nodes);
	}
}

// The method a handler calls: "on_back" or "buy(item.id)" -> "buy". Empty for anything else.
String handler_method(const String &p_value, int &r_args) {
	const String v = p_value.strip_edges();
	int i = 0;
	while (i < v.length() && (is_ident_char(v[i]) && v[i] != '-')) {
		i++;
	}
	if (i == 0 || (v[0] >= '0' && v[0] <= '9')) {
		return String();
	}
	r_args = 0;
	if (i == v.length()) {
		return v;
	}
	if (v[i] != '(' || !v.ends_with(")")) {
		return String();
	}
	const String inner = v.substr(i + 1, v.length() - i - 2).strip_edges();
	if (!inner.is_empty()) {
		r_args = split_list(inner).size();
	}
	return v.substr(0, i);
}

} // namespace

String ComponentExtract::check_tag(const String &p_tag) {
	if (p_tag.is_empty()) {
		return "Give the component a name, like my-card.";
	}
	static const char *const RESERVED[] = { "annotation-xml", "color-profile", "font-face", "font-face-src", "font-face-uri", "font-face-format", "font-face-name", "missing-glyph", nullptr };
	for (int i = 0; RESERVED[i]; i++) {
		if (p_tag == RESERVED[i]) {
			return vformat("%s is a name the standard keeps. Choose another.", p_tag);
		}
	}
	if (p_tag[0] < 'a' || p_tag[0] > 'z') {
		return "A component's name starts with a lower case letter.";
	}
	for (int i = 0; i < p_tag.length(); i++) {
		const char32_t c = p_tag[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
			return "A component's name has lower case letters, digits and hyphens only.";
		}
	}
	if (!p_tag.contains("-")) {
		return "A component's name needs a hyphen, like my-card, so it cannot clash with a standard element.";
	}
	if (p_tag.ends_with("-")) {
		return "A component's name cannot end in a hyphen.";
	}
	return String();
}

String ComponentExtract::suggest_tag(const HtmlSourceTree &p_tree, int p_node) {
	String base;
	if (p_tree.is_valid_node(p_node)) {
		const HtmlSourceNode &n = p_tree.get(p_node);
		const HtmlSourceNode::Attr *cls = n.find_attribute("class");
		const HtmlSourceNode::Attr *id = n.find_attribute("id");
		if (cls && !cls->value.strip_edges().is_empty()) {
			base = cls->value.strip_edges().split(" ", false)[0];
		} else if (id && !id->value.is_empty()) {
			base = id->value;
		} else {
			base = n.tag;
		}
	}
	String clean;
	for (int i = 0; i < base.length(); i++) {
		const char32_t c = base.to_lower()[i];
		clean += String::chr((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '-');
	}
	while (clean.contains("--")) {
		clean = clean.replace("--", "-");
	}
	clean = clean.trim_prefix("-").trim_suffix("-");
	if (clean.is_empty()) {
		clean = "box";
	}
	return clean.begins_with("my-") ? clean : "my-" + clean;
}

ComponentExtractResult ComponentExtract::make(const String &p_page_text, const HtmlSourceTree &p_tree, int p_node, const String &p_tag, const String &p_folder, const String &p_page_file, const Vector<ComponentSheet> &p_sheets) {
	ComponentExtractResult r;
	r.tag = p_tag;
	r.error = check_tag(p_tag);
	if (!r.error.is_empty()) {
		return r;
	}
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type != HtmlSourceNode::ELEMENT) {
		r.error = "Select an element to make a component of.";
		return r;
	}
	const HtmlSourceNode &root = p_tree.get(p_node);
	if (root.tag == "html" || root.tag == "body" || root.tag == "head") {
		r.error = "The page's html, head and body cannot be a component. Select an element inside the body.";
		return r;
	}
	String error;
	Vector<int> one;
	one.push_back(p_node);
	const Vector<String> markups = DesignerPatch::extract(p_page_text, p_tree, one, &error);
	if (!error.is_empty() || markups.size() != 1) {
		r.error = error.is_empty() ? String("The element's markup could not be read.") : error;
		return r;
	}
	const String eol = SourceText::detect_eol(p_page_text);
	const String markup = markups[0];

	// What the selection uses, and what the rest of the page does.
	HashSet<String> inside, outside;
	HashSet<int> inside_nodes;
	collect_subtree(p_tree, p_node, inside, inside_nodes);
	Vector<int> elements;
	p_tree.get_elements(elements);
	for (int e : elements) {
		if (!inside_nodes.has(e)) {
			collect_names(p_tree, e, outside);
		}
	}

	// The handlers and bindings of the markup.
	for (int e : elements) {
		if (!inside_nodes.has(e)) {
			continue;
		}
		for (const HtmlSourceNode::Attr &a : p_tree.get(e).attributes) {
			if (a.name.begins_with("on:")) {
				int args = 0;
				const String m = handler_method(a.value, args);
				if (!m.is_empty()) {
					const String entry = vformat("%s/%d", m, args);
					bool seen = false;
					for (const String &h : r.handlers) {
						seen = seen || h.begins_with(m + "/");
					}
					if (!seen) {
						r.handlers.push_back(entry);
					}
				}
			} else if (a.name.begins_with("bind:")) {
				r.bindings++;
			}
		}
	}
	{
		const String text = p_page_text.substr(root.span.begin, root.span.end - root.span.begin);
		r.bindings += text.count("{{");
	}

	// The rules that only the selection uses, taken out of each linked sheet (last first, so the earlier spans stay true).
	Vector<String> moved;
	for (const ComponentSheet &sheet : p_sheets) {
		CssStyleSheetData data;
		CssSourceScanner::scan(sheet.text, data);
		Vector<int> take;
		for (int index : data.top_level) {
			const CssRule &rule = data.rules[index];
			if (rule.type != CSS_RULE_STYLE || !rule.nested_rules.is_empty() || !rule.span.is_valid()) {
				continue;
			}
			const String prelude = CssSourceScanner::get_prelude_text(sheet.text, rule);
			bool ok = !prelude.is_empty();
			bool used_inside = false;
			for (const String &part : split_list(prelude)) {
				const SelectorNames names = names_of(part);
				ok = ok && names.usable && names.anchored;
				for (const String &name : names.names) {
					ok = ok && !outside.has(name);
					used_inside = used_inside || inside.has(name);
				}
			}
			if (ok && used_inside) {
				take.push_back(index);
			}
		}
		if (take.is_empty()) {
			continue;
		}
		String text = sheet.text;
		Vector<String> pieces;
		for (int k = take.size() - 1; k >= 0; k--) {
			const CssRule &rule = data.rules[take[k]];
			pieces.insert(0, sheet.text.substr(rule.span.begin, rule.span.end - rule.span.begin));
			r.moved_selectors.insert(0, CssSourceScanner::get_prelude_text(sheet.text, rule).replace("\n", " ").strip_edges());
			String err;
			const Vector<SourceEdit> edits = CssSourcePatcher::remove_rule(text, data, take[k], &err);
			if (!err.is_empty()) {
				r.error = err;
				return r;
			}
			text = SourceText::apply_edits(text, edits);
		}
		for (const String &p : pieces) {
			moved.push_back(p);
		}
		if (sheet.shared) {
			r.copied_rules += pieces.size();
			continue;
		}
		DesignerWrite w;
		w.file = sheet.file;
		w.old_text = sheet.text;
		w.new_text = text;
		r.sheet_writes.push_back(w);
	}
	r.moved_rules = moved.size();

	r.html_file = p_folder.path_join(p_tag + ".html");
	r.css_file = p_folder.path_join(p_tag + ".css");
	r.script_file = p_folder.path_join(p_tag + ".gd");
	r.html_text = vformat("<link rel=\"stylesheet\" href=\"%s.css\">%s%s%s%s", p_tag, eol, eol, markup, eol);
	if (moved.is_empty()) {
		r.css_text = vformat("/* The styles of <%s>. They apply inside it and nowhere else. */%s", p_tag, eol);
	} else {
		String css;
		for (const String &m : moved) {
			css += (css.is_empty() ? "" : eol) + m + eol;
		}
		r.css_text = css;
	}
	String script = vformat("extends HtmlComponent%s## <%s>, made from the page %s.%s## `host` is the element; the template's on: handlers call the methods of this script.%s## An @export variable is an attribute: `@export var title := \"\"` is <%s title=\"...\">.%s%s%s", eol, p_tag, p_page_file.get_file(), eol, eol, p_tag, eol, eol, eol);
	script += vformat("%sfunc _ready(_host_element: HtmlElement) -> void:%s\tpass%s", eol, eol, eol);
	for (const String &h : r.handlers) {
		const String name = h.get_slice("/", 0);
		const int args = h.get_slice("/", 1).to_int();
		String params;
		for (int i = 0; i < args; i++) {
			params += (i ? ", " : "") + vformat("_arg%d", i);
		}
		script += vformat("%s%sfunc %s(%s) -> void:%s\tpass%s", eol, eol, name, params, eol, eol);
	}
	r.script_text = script;

	// The page: the selection is the new element.
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(root.span.begin, root.span.end, vformat("<%s></%s>", p_tag, p_tag)));
	r.page_text = SourceText::apply_edits(p_page_text, edits);
	r.page_offset = root.span.begin;
	return r;
}

} // namespace HtmlUI
