/**************************************************************************/
/*  lang_web_types.cpp                                                    */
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

#include "lang_web_types.h"

#include "core/io/json.h"

namespace HtmlUI {

String LangWebTypes::project_relative(const String &p_res_path) {
	return p_res_path.begins_with("res://") ? p_res_path.substr(6) : p_res_path;
}

// ---- Web-Types ----

static void put_docs(Dictionary &r_item, const String &p_description, const String &p_url) {
	if (!p_description.is_empty()) {
		r_item["description"] = p_description;
	}
	if (!p_url.is_empty()) {
		r_item["doc-url"] = p_url;
	}
}

static Dictionary web_types_attribute(const LangDialectAttribute &p_attribute) {
	Dictionary a;
	a["name"] = p_attribute.name;
	put_docs(a, p_attribute.description, p_attribute.doc_url);
	if (!p_attribute.pattern.is_empty()) {
		a["pattern"] = p_attribute.pattern;
		a["doc-hide-pattern"] = true;
	}
	if (p_attribute.hidden) {
		a["hide-from-completion"] = true;
	}
	if (p_attribute.flag) {
		Dictionary value;
		value["kind"] = "no-value";
		a["value"] = value;
	}
	return a;
}

// The path to a res:// file from a res:// folder: `res://.godot/html_ui` and `res://components/a.html` give `../../components/a.html`.
static String relative_path(const String &p_from_folder, const String &p_file) {
	const Vector<String> from = p_from_folder.substr(6).split("/", false);
	const Vector<String> to = p_file.substr(6).split("/", false);
	int common = 0;
	while (common < from.size() && common < to.size() - 1 && from[common] == to[common]) {
		common++;
	}
	String out;
	for (int i = common; i < from.size(); i++) {
		out += "../";
	}
	for (int i = common; i < to.size(); i++) {
		out += (i > common ? "/" : "") + to[i];
	}
	return out;
}

static Dictionary web_types_element(const LangDialectElement &p_element, const String &p_folder) {
	Dictionary e;
	e["name"] = p_element.name;
	put_docs(e, p_element.description, p_element.doc_url);
	Array attributes;
	for (const LangDialectAttribute &a : p_element.attributes) {
		attributes.push_back(web_types_attribute(a));
	}
	if (p_element.is_component) {
		// A component's script names some of the attributes it reads, not all of them (a template reads any through `bind:attr`, and
		// a component with no script reads none): any other attribute is fine.
		Dictionary any;
		any["name"] = "Any attribute";
		any["pattern"] = ".+";
		any["doc-hide-pattern"] = true;
		any["hide-from-completion"] = true;
		any["priority"] = "lowest";
		attributes.push_back(any);

		Dictionary sections;
		String slots;
		for (const String &slot : p_element.slots) {
			slots += (slots.is_empty() ? "" : ", ") + String("`") + (slot.is_empty() ? String("default") : slot) + "`";
		}
		if (!slots.is_empty()) {
			sections["Slots"] = slots;
		}
		sections["Template"] = "`" + LangWebTypes::project_relative(p_element.source_file) + "`";
		// Go to Declaration on the tag lands in the template, at its start (the path is from the folder of this file).
		if (p_folder.begins_with("res://") && p_element.source_file.begins_with("res://")) {
			Dictionary source;
			source["file"] = relative_path(p_folder, p_element.source_file);
			source["offset"] = 0;
			e["source"] = source;
		}
		if (!p_element.script_file.is_empty()) {
			sections["Script"] = "`" + LangWebTypes::project_relative(p_element.script_file) + "`";
		}
		e["description-sections"] = sections;
	}
	e["attributes"] = attributes;
	return e;
}

static Dictionary web_types_css_item(const LangDialectCssItem &p_item) {
	Dictionary i;
	i["name"] = p_item.name;
	put_docs(i, p_item.description, p_item.doc_url);
	if (!p_item.pattern.is_empty()) {
		i["pattern"] = p_item.pattern;
		i["doc-hide-pattern"] = true;
		i["hide-from-completion"] = true;
	}
	if (p_item.arguments) {
		i["arguments"] = true;
	}
	return i;
}

String LangWebTypes::generate_web_types(const LangDialect &p_dialect, const LangWebTypesOptions &p_options) {
	Array elements;
	for (const LangDialectElement &e : p_dialect.elements) {
		elements.push_back(web_types_element(e, p_options.folder));
	}
	Array attributes;
	for (const LangDialectAttribute &a : p_dialect.attributes) {
		attributes.push_back(web_types_attribute(a));
	}
	Dictionary html;
	html["elements"] = elements;
	html["attributes"] = attributes;

	Array properties;
	for (const LangDialectCssItem &i : p_dialect.properties) {
		properties.push_back(web_types_css_item(i));
	}
	Array pseudo_classes;
	for (const LangDialectCssItem &i : p_dialect.pseudo_classes) {
		pseudo_classes.push_back(web_types_css_item(i));
	}
	Array pseudo_elements;
	for (const LangDialectCssItem &i : p_dialect.pseudo_elements) {
		pseudo_elements.push_back(web_types_css_item(i));
	}
	Dictionary css;
	css["properties"] = properties;
	css["pseudo-classes"] = pseudo_classes;
	css["pseudo-elements"] = pseudo_elements;

	Dictionary contributions;
	contributions["html"] = html;
	contributions["css"] = css;

	Dictionary root;
	root["$schema"] = "https://json.schemastore.org/web-types";
	root["name"] = p_options.name;
	root["version"] = p_options.version;
	root["description-markup"] = "markdown";
	root["contributions"] = contributions;
	return JSON::stringify(root, "\t") + "\n";
}

// ---- VS Code custom data ----

static Dictionary markdown(const String &p_text) {
	Dictionary d;
	d["kind"] = "markdown";
	d["value"] = p_text;
	return d;
}

static Array references(const String &p_url) {
	Array refs;
	if (!p_url.is_empty()) {
		Dictionary r;
		r["name"] = "HTML UI documentation";
		r["url"] = p_url;
		refs.push_back(r);
	}
	return refs;
}

static Dictionary vscode_attribute(const LangDialectAttribute &p_attribute) {
	Dictionary a;
	a["name"] = p_attribute.name;
	if (!p_attribute.description.is_empty()) {
		a["description"] = markdown(p_attribute.description);
	}
	if (!p_attribute.doc_url.is_empty()) {
		a["references"] = references(p_attribute.doc_url);
	}
	return a;
}

String LangWebTypes::generate_html_custom_data(const LangDialect &p_dialect) {
	Array tags;
	for (const LangDialectElement &e : p_dialect.elements) {
		Dictionary tag;
		tag["name"] = e.name;
		tag["description"] = markdown(e.description);
		Array attributes;
		for (const LangDialectAttribute &a : e.attributes) {
			attributes.push_back(vscode_attribute(a));
		}
		tag["attributes"] = attributes;
		if (!e.doc_url.is_empty()) {
			tag["references"] = references(e.doc_url);
		}
		tags.push_back(tag);
	}
	// Custom data has names, not patterns: the ones that match a family (`on:<event>`) are left to the names beside them.
	Array global;
	for (const LangDialectAttribute &a : p_dialect.attributes) {
		if (a.pattern.is_empty()) {
			global.push_back(vscode_attribute(a));
		}
	}
	Dictionary root;
	root["version"] = 1.1;
	root["tags"] = tags;
	root["globalAttributes"] = global;
	return JSON::stringify(root, "\t") + "\n";
}

static Dictionary vscode_css_item(const String &p_name, const LangDialectCssItem &p_item) {
	Dictionary d;
	d["name"] = p_name;
	if (!p_item.description.is_empty()) {
		d["description"] = markdown(p_item.description);
	}
	if (!p_item.doc_url.is_empty()) {
		d["references"] = references(p_item.doc_url);
	}
	return d;
}

String LangWebTypes::generate_css_custom_data(const LangDialect &p_dialect) {
	Array properties;
	for (const LangDialectCssItem &i : p_dialect.properties) {
		if (i.pattern.is_empty()) {
			properties.push_back(vscode_css_item(i.name, i));
		}
	}
	Array pseudo_classes;
	for (const LangDialectCssItem &i : p_dialect.pseudo_classes) {
		pseudo_classes.push_back(vscode_css_item(":" + i.name + (i.arguments ? "()" : ""), i));
	}
	Array pseudo_elements;
	for (const LangDialectCssItem &i : p_dialect.pseudo_elements) {
		pseudo_elements.push_back(vscode_css_item("::" + i.name, i));
	}
	Dictionary root;
	root["version"] = 1.1;
	root["properties"] = properties;
	root["pseudoClasses"] = pseudo_classes;
	root["pseudoElements"] = pseudo_elements;
	return JSON::stringify(root, "\t") + "\n";
}

} // namespace HtmlUI
