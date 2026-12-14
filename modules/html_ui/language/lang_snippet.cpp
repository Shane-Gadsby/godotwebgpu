/**************************************************************************/
/*  lang_snippet.cpp                                                      */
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

#include "lang_snippet.h"

#include "core/io/json.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

namespace HtmlUI {

// ---- Reindenting ----

LangSnippet lang_snippet_reindent(const LangSnippet &p_snippet, const String &p_line_indent, const String &p_indent_unit) {
	const String &text = p_snippet.text;
	const int n = text.length();
	Vector<int> map;
	map.resize(n + 1);
	String out;
	int i = 0;
	while (i < n) {
		if (i == 0 || text[i - 1] == '\n') {
			if (i > 0 && text[i] != '\n') {
				out += p_line_indent;
			}
			map.write[i] = out.length();
			while (i < n && text[i] == '\t') {
				out += p_indent_unit;
				i++;
				map.write[i] = out.length();
			}
			if (i >= n) {
				break;
			}
		}
		out += text[i];
		i++;
		map.write[i] = out.length();
	}
	map.write[n] = out.length();

	LangSnippet result;
	result.text = out;
	result.exit = p_snippet.exit < 0 ? -1 : map[CLAMP(p_snippet.exit, 0, n)];
	for (const LangSnippetField &field : p_snippet.fields) {
		LangSnippetField f;
		f.name = field.name;
		for (const LangRange &r : field.ranges) {
			f.ranges.push_back(LangRange(map[CLAMP(r.begin, 0, n)], map[CLAMP(r.end, 0, n)]));
		}
		result.fields.push_back(f);
	}
	return result;
}

String lang_snippet_preview(const LangSnippet &p_snippet, int p_max_lines) {
	// Tabs are shown as spaces: a label draws them as nothing.
	const Vector<String> lines = p_snippet.text.replace("\t", "    ").split("\n");
	String out;
	for (int i = 0; i < lines.size() && i < p_max_lines; i++) {
		out += (i > 0 ? "\n" : "") + lines[i];
	}
	if (lines.size() > p_max_lines) {
		out += "\n...";
	}
	return out;
}

// ---- Templates ----

String LangTemplate::get_default(const String &p_name) const {
	for (const LangTemplateVariable &v : variables) {
		if (v.name == p_name) {
			return v.default_value;
		}
	}
	return String();
}

const char *lang_template_context_name(LangTemplateContext p_context) {
	switch (p_context) {
		case TEMPLATE_HTML:
			return "html";
		case TEMPLATE_CSS_SHEET:
			return "css-sheet";
		case TEMPLATE_CSS_BLOCK:
			return "css-block";
		default:
			return "all";
	}
}

static bool is_name_start(char32_t c) {
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool is_name_char(char32_t c) {
	return is_name_start(c) || (c >= '0' && c <= '9');
}

LangSnippet lang_template_expand(const LangTemplate &p_template, const String &p_selection) {
	const String &text = p_template.text;
	const int n = text.length();
	LangSnippet snippet;
	HashMap<String, int> field_of;
	String out;
	int i = 0;
	while (i < n) {
		const char32_t c = text[i];
		if (c != '$') {
			out += c;
			i++;
			continue;
		}
		if (i + 1 < n && text[i + 1] == '$') {
			out += '$';
			i += 2;
			continue;
		}
		int j = i + 1;
		if (j < n && is_name_start(text[j])) {
			while (j < n && is_name_char(text[j])) {
				j++;
			}
		}
		if (j == i + 1 || j >= n || text[j] != '$') {
			out += '$'; // Not a variable: a dollar sign.
			i++;
			continue;
		}
		const String name = text.substr(i + 1, j - i - 1);
		i = j + 1;
		if (name == "END") {
			if (snippet.exit < 0) {
				snippet.exit = out.length();
			}
			continue;
		}
		if (name == "SELECTION") {
			// The lines of a selection after the first sit under the first, which is where the template put it.
			const int line_begin = out.rfind_char('\n') + 1;
			int indent_end = line_begin;
			while (indent_end < out.length() && (out[indent_end] == ' ' || out[indent_end] == '\t')) {
				indent_end++;
			}
			const String indent = out.substr(line_begin, indent_end - line_begin);
			Vector<String> selected = p_selection.replace("\r", "").split("\n", true);
			for (int k = 0; k < selected.size(); k++) {
				out += (k > 0 ? (selected[k].is_empty() ? String("\n") : "\n" + indent) : String()) + selected[k];
			}
			continue;
		}
		const String value = p_template.get_default(name);
		HashMap<String, int>::Iterator it = field_of.find(name);
		const LangRange range(out.length(), out.length() + value.length());
		out += value;
		if (it) {
			snippet.fields.write[it->value].ranges.push_back(range);
		} else {
			LangSnippetField field;
			field.name = name;
			field.ranges.push_back(range);
			field_of[name] = snippet.fields.size();
			snippet.fields.push_back(field);
		}
	}
	snippet.text = out;
	return snippet;
}

// ---- The templates that ship ----

static LangTemplate make_template(const char *p_abbreviation, const char *p_description, uint32_t p_contexts, const char *p_text, const Vector<LangTemplateVariable> &p_variables = Vector<LangTemplateVariable>()) {
	LangTemplate t;
	t.abbreviation = p_abbreviation;
	t.description = p_description;
	t.contexts = p_contexts;
	t.text = String::utf8(p_text);
	t.variables = p_variables;
	t.builtin = true;
	return t;
}

static Vector<LangTemplateVariable> vars(std::initializer_list<const char *> p_pairs) {
	Vector<LangTemplateVariable> out;
	auto it = p_pairs.begin();
	while (it != p_pairs.end()) {
		LangTemplateVariable v;
		v.name = *it++;
		v.default_value = it != p_pairs.end() ? String::utf8(*it++) : String();
		out.push_back(v);
	}
	return out;
}

const Vector<LangTemplate> &lang_builtin_templates() {
	static Mutex build_lock; // Built by whichever thread asks first; held to the end, so nobody reads half.
	MutexLock lock(build_lock);
	static Vector<LangTemplate> templates;
	if (!templates.is_empty()) {
		return templates;
	}
	templates.push_back(make_template("htmlview", "A page for an HtmlView: document, head with a style sheet link, body", TEMPLATE_HTML,
			"<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n\t<meta charset=\"utf-8\">\n\t<title>$TITLE$</title>\n\t<link rel=\"stylesheet\" href=\"$STYLE$\">\n</head>\n<body>\n\t$END$\n</body>\n</html>",
			vars({ "TITLE", "Page", "STYLE", "ui.css" })));
	templates.push_back(make_template("component", "A component file: a template with its own style", TEMPLATE_HTML,
			"<div class=\"$NAME$\">\n\t<slot></slot>\n</div>\n\n<style>\n\t.$NAME$ {\n\t\t$END$\n\t}\n</style>",
			vars({ "NAME", "component" })));
	templates.push_back(make_template("bindfor", "A list: one copy of the template for each item", TEMPLATE_HTML,
			"<template bind:for=\"$ITEM$ in $LIST$\" bind:key=\"$ITEM$.$KEY$\">\n\t$END$\n</template>",
			vars({ "ITEM", "item", "LIST", "items", "KEY", "id" })));
	templates.push_back(make_template("bindif", "Shown only while a condition holds", TEMPLATE_HTML,
			"<template bind:if=\"$CONDITION$\">\n\t$END$\n</template>",
			vars({ "CONDITION", "visible" })));
	templates.push_back(make_template("slot", "A named slot", TEMPLATE_HTML,
			"<slot name=\"$NAME$\">$END$</slot>",
			vars({ "NAME", "icon" })));
	templates.push_back(make_template("button", "A button that calls a handler", TEMPLATE_HTML,
			"<button class=\"$CLASS$\" on:click=\"$HANDLER$\">$LABEL$</button>$END$",
			vars({ "CLASS", "btn", "HANDLER", "_on_pressed", "LABEL", "OK" })));
	templates.push_back(make_template("media", "A media query with a rule inside", TEMPLATE_CSS_SHEET,
			"@media ($FEATURE$: $VALUE$) {\n\t$SELECTOR$ {\n\t\t$END$\n\t}\n}",
			vars({ "FEATURE", "min-width", "VALUE", "600px", "SELECTOR", ".panel" })));
	templates.push_back(make_template("keyframes", "A keyframes animation from one state to another", TEMPLATE_CSS_SHEET,
			"@keyframes $NAME$ {\n\tfrom {\n\t\t$FROM$\n\t}\n\tto {\n\t\t$TO$\n\t}\n}$END$",
			vars({ "NAME", "fade-in", "FROM", "opacity: 0;", "TO", "opacity: 1;" })));
	templates.push_back(make_template("fontface", "A font face from a file", TEMPLATE_CSS_SHEET,
			"@font-face {\n\tfont-family: \"$NAME$\";\n\tsrc: url($PATH$);\n}$END$",
			vars({ "NAME", "My Font", "PATH", "fonts/my-font.ttf" })));
	templates.push_back(make_template("root", "Custom properties on the root", TEMPLATE_CSS_SHEET,
			":root {\n\t--$NAME$: $VALUE$;\n\t$END$\n}",
			vars({ "NAME", "accent", "VALUE", "#4080ff" })));
	templates.push_back(make_template("flexrule", "A rule for a flex container", TEMPLATE_CSS_SHEET,
			".$NAME$ {\n\tdisplay: flex;\n\tflex-direction: $DIRECTION$;\n\tgap: $GAP$;\n\talign-items: $ALIGN$;\n\tjustify-content: $JUSTIFY$;\n\t$END$\n}",
			vars({ "NAME", "row", "DIRECTION", "row", "GAP", "8px", "ALIGN", "center", "JUSTIFY", "flex-start" })));
	templates.push_back(make_template("gridrule", "A rule for a grid container", TEMPLATE_CSS_SHEET,
			".$NAME$ {\n\tdisplay: grid;\n\tgrid-template-columns: $COLUMNS$;\n\tgap: $GAP$;\n\t$END$\n}",
			vars({ "NAME", "grid", "COLUMNS", "repeat(3, 1fr)", "GAP", "8px" })));
	templates.push_back(make_template("flexbox", "Declarations of a flex container", TEMPLATE_CSS_BLOCK,
			"display: flex;\nflex-direction: $DIRECTION$;\ngap: $GAP$;\nalign-items: $ALIGN$;\njustify-content: $JUSTIFY$;\n$END$",
			vars({ "DIRECTION", "row", "GAP", "8px", "ALIGN", "center", "JUSTIFY", "flex-start" })));
	templates.push_back(make_template("gridbox", "Declarations of a grid container", TEMPLATE_CSS_BLOCK,
			"display: grid;\ngrid-template-columns: $COLUMNS$;\ngap: $GAP$;\n$END$",
			vars({ "COLUMNS", "repeat(3, 1fr)", "GAP", "8px" })));
	templates.push_back(make_template("transition", "A transition on one property", TEMPLATE_CSS_BLOCK,
			"transition: $PROPERTY$ $DURATION$ $EASING$;$END$",
			vars({ "PROPERTY", "opacity", "DURATION", "0.2s", "EASING", "ease-out" })));
	// The ones that wrap the selection (Surround with Live Template).
	templates.push_back(make_template("wrapdiv", "Surround the selection with a div", TEMPLATE_HTML,
			"<div class=\"$CLASS$\">\n\t$SELECTION$\n</div>$END$",
			vars({ "CLASS", "box" })));
	templates.push_back(make_template("wrapif", "Surround the selection so it shows only while a condition holds", TEMPLATE_HTML,
			"<template bind:if=\"$CONDITION$\">\n\t$SELECTION$\n</template>$END$",
			vars({ "CONDITION", "visible" })));
	templates.push_back(make_template("wrapmedia", "Surround the rules with a media query", TEMPLATE_CSS_SHEET,
			"@media ($FEATURE$: $VALUE$) {\n\t$SELECTION$\n}$END$",
			vars({ "FEATURE", "min-width", "VALUE", "600px" })));
	templates.push_back(make_template("wraprule", "Surround the declarations with a rule", TEMPLATE_CSS_BLOCK,
			"$SELECTOR$ {\n\t$SELECTION$\n}$END$",
			vars({ "SELECTOR", "&:hover" })));
	return templates;
}

// ---- The user's file ----

static uint32_t context_bit(const String &p_name) {
	if (p_name == "html") {
		return TEMPLATE_HTML;
	}
	if (p_name == "css-sheet" || p_name == "css") {
		return TEMPLATE_CSS_SHEET | (p_name == "css" ? (uint32_t)TEMPLATE_CSS_BLOCK : 0u);
	}
	if (p_name == "css-block") {
		return TEMPLATE_CSS_BLOCK;
	}
	if (p_name == "all") {
		return TEMPLATE_ALL;
	}
	return 0;
}

static bool valid_abbreviation(const String &p_abbreviation) {
	if (p_abbreviation.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_abbreviation.length(); i++) {
		const char32_t c = p_abbreviation[i];
		if (!(is_name_char(c) || c == '-' || c == ':' || c == '.' || c == '!')) {
			return false;
		}
	}
	return true;
}

bool lang_templates_parse_json(const String &p_json, Vector<LangTemplate> &r_templates, Vector<String> &r_disabled, String &r_error) {
	JSON json;
	if (json.parse(p_json) != OK) {
		r_error = vformat("line %d: %s", json.get_error_line(), json.get_error_message());
		return false;
	}
	const Variant data = json.get_data();
	if (data.get_type() != Variant::DICTIONARY) {
		r_error = "the file must hold an object with a \"templates\" array";
		return false;
	}
	const Dictionary root = data;
	const Variant list = root.get("templates", Variant());
	if (list.get_type() != Variant::ARRAY) {
		r_error = "\"templates\" must be an array";
		return false;
	}
	const Array entries = list;
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].get_type() != Variant::DICTIONARY) {
			r_error = vformat("template %d is not an object", i + 1);
			return false;
		}
		const Dictionary entry = entries[i];
		const String abbreviation = String(entry.get("abbreviation", ""));
		if (!valid_abbreviation(abbreviation)) {
			r_error = vformat("template %d: \"abbreviation\" is missing or has a character other than letters, digits and - _ : . !", i + 1);
			return false;
		}
		if (bool(entry.get("disabled", false))) {
			r_disabled.push_back(abbreviation);
			continue;
		}
		LangTemplate t;
		t.abbreviation = abbreviation;
		t.description = String(entry.get("description", ""));
		const Variant text = entry.get("text", Variant());
		if (text.get_type() == Variant::STRING) {
			t.text = text;
		} else if (text.get_type() == Variant::ARRAY) {
			const Array lines = text;
			for (int l = 0; l < lines.size(); l++) {
				t.text += (l > 0 ? "\n" : "") + String(lines[l]);
			}
		} else {
			r_error = vformat("template \"%s\": \"text\" must be a string or an array of lines", abbreviation);
			return false;
		}
		t.contexts = 0;
		const Variant contexts = entry.get("contexts", Variant());
		if (contexts.get_type() == Variant::ARRAY) {
			const Array names = contexts;
			for (int c = 0; c < names.size(); c++) {
				const uint32_t bit = context_bit(String(names[c]));
				if (bit == 0) {
					r_error = vformat("template \"%s\": unknown context \"%s\" (html, css-sheet, css-block or all)", abbreviation, String(names[c]));
					return false;
				}
				t.contexts |= bit;
			}
		}
		if (t.contexts == 0) {
			t.contexts = TEMPLATE_ALL;
		}
		const Variant variables = entry.get("variables", Variant());
		if (variables.get_type() == Variant::DICTIONARY) {
			const Dictionary dict = variables;
			for (const Variant &key : dict.get_key_list()) {
				LangTemplateVariable v;
				v.name = String(key);
				v.default_value = String(dict[key]);
				t.variables.push_back(v);
			}
		}
		r_templates.push_back(t);
	}
	return true;
}

String lang_templates_to_json(const Vector<LangTemplate> &p_templates) {
	Array entries;
	for (const LangTemplate &t : p_templates) {
		Dictionary entry;
		entry["abbreviation"] = t.abbreviation;
		entry["description"] = t.description;
		Array contexts;
		for (const LangTemplateContext c : { TEMPLATE_HTML, TEMPLATE_CSS_SHEET, TEMPLATE_CSS_BLOCK }) {
			if (t.contexts & c) {
				contexts.push_back(lang_template_context_name(c));
			}
		}
		entry["contexts"] = contexts;
		Array lines;
		for (const String &line : t.text.split("\n")) {
			lines.push_back(line);
		}
		entry["text"] = lines;
		Dictionary variables;
		for (const LangTemplateVariable &v : t.variables) {
			variables[v.name] = v.default_value;
		}
		if (!variables.is_empty()) {
			entry["variables"] = variables;
		}
		entries.push_back(entry);
	}
	Dictionary root;
	root["templates"] = entries;
	return JSON::stringify(root, "\t", false) + "\n";
}

void lang_templates_layer(Vector<LangTemplate> &r_user, Vector<String> &r_disabled, const Vector<LangTemplate> &p_over_user, const Vector<String> &p_over_disabled) {
	Vector<LangTemplate> kept;
	for (const LangTemplate &under : r_user) {
		bool replaced = false;
		for (const LangTemplate &over : p_over_user) {
			if (over.abbreviation == under.abbreviation && (over.contexts & under.contexts) != 0) {
				replaced = true;
				break;
			}
		}
		if (!replaced) {
			kept.push_back(under);
		}
	}
	kept.append_array(p_over_user);
	r_user = kept;
	for (const String &name : p_over_disabled) {
		if (!r_disabled.has(name)) {
			r_disabled.push_back(name);
		}
	}
}

Vector<LangTemplate> lang_templates_merge(const Vector<LangTemplate> &p_user, const Vector<String> &p_disabled) {
	Vector<LangTemplate> out;
	for (const LangTemplate &builtin : lang_builtin_templates()) {
		bool removed = p_disabled.has(builtin.abbreviation);
		for (const LangTemplate &user : p_user) {
			if (user.abbreviation == builtin.abbreviation && (user.contexts & builtin.contexts) != 0) {
				removed = true;
				break;
			}
		}
		if (!removed) {
			out.push_back(builtin);
		}
	}
	out.append_array(p_user);
	return out;
}

} // namespace HtmlUI
