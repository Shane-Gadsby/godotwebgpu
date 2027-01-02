/**************************************************************************/
/*  lang_docs.cpp                                                         */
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

#include "lang_docs.h"

#include "../css/css_types.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"
#include "lang_dialect.h"
#include "lang_docs_data.h"

namespace HtmlUI {

static const LangDocsData::NameRow media_feature_rows[] = {
	{ "width", "<length>", "The width of the view. Most often written `min-width` or `max-width`.", LANG_SUPPORT_SUPPORTED, "" },
	{ "height", "<length>", "The height of the view. Most often written `min-height` or `max-height`.", LANG_SUPPORT_SUPPORTED, "" },
	{ "aspect-ratio", "<ratio>", "The width to height ratio of the view.", LANG_SUPPORT_SUPPORTED, "" },
	{ "orientation", "portrait | landscape", "Whether the view is taller than it is wide.", LANG_SUPPORT_SUPPORTED, "" },
	{ "resolution", "<resolution>", "The pixel density of the screen.", LANG_SUPPORT_SUPPORTED, "" },
	{ "prefers-color-scheme", "light | dark", "Whether the player prefers a light or a dark look.", LANG_SUPPORT_SUPPORTED, "" },
	{ "prefers-reduced-motion", "no-preference | reduce", "Whether the player asked for less motion.", LANG_SUPPORT_SUPPORTED, "" },
	{ "hover", "none | hover", "Whether the main input can hover over elements.", LANG_SUPPORT_SUPPORTED, "" },
	{ "any-hover", "none | hover", "Whether any input can hover over elements.", LANG_SUPPORT_SUPPORTED, "" },
	{ "pointer", "none | coarse | fine", "How precise the main pointing device is.", LANG_SUPPORT_SUPPORTED, "" },
	{ "any-pointer", "none | coarse | fine", "How precise the most precise pointing device is.", LANG_SUPPORT_SUPPORTED, "" },
	{ "input", "keyboard | mouse | gamepad | touch", "The kind of device the player last used: this engine's extension, so a style sheet can show gamepad prompts.", LANG_SUPPORT_EXTENSION, "" },
};

static String lower(const String &p_text) {
	return p_text.to_lower();
}

static String doc_url_for(const String &p_anchor = String()) {
	return LangCatalog::get_docs_url(String("tutorials/ui/html_ui/supported_css.html") + p_anchor);
}

String LangDocs::support_label(LangSupport p_support) {
	switch (p_support) {
		case LANG_SUPPORT_SUPPORTED:
			return "Supported";
		case LANG_SUPPORT_PARTIAL:
			return "Partly supported";
		case LANG_SUPPORT_UNSUPPORTED:
			return "Not supported";
		case LANG_SUPPORT_EXTENSION:
			return "Godot extension";
	}
	return String();
}

String LangDocs::get_property_anchor(LangDocCategory p_category) {
	switch (p_category) {
		case LANG_CATEGORY_LAYOUT:
			return "#properties";
		case LANG_CATEGORY_FLEX_GRID:
			return "#properties";
		case LANG_CATEGORY_PAINTING:
			return "#properties";
		case LANG_CATEGORY_TEXT:
			return "#properties";
		case LANG_CATEGORY_COUNTERS:
			return "#counters-and-list-numbering";
		case LANG_CATEGORY_ANIMATION:
			return "#properties";
		case LANG_CATEGORY_GODOT:
			return "#godot-properties";
		default:
			return String();
	}
}

String LangDocs::get_property_doc_url(LangDocCategory p_category) {
	return doc_url_for(get_property_anchor(p_category));
}

template <typename T, int N>
static const T *find_row(const T (&p_rows)[N], const String &p_name, bool p_case_sensitive = false) {
	for (int i = 0; i < N; i++) {
		if (p_case_sensitive ? p_name == p_rows[i].name : p_name.nocasecmp_to(p_rows[i].name) == 0) {
			return &p_rows[i];
		}
	}
	return nullptr;
}

static LangDocEntry entry_from_row(const LangDocsData::NameRow &p_row, const String &p_url) {
	LangDocEntry e;
	e.found = true;
	e.name = p_row.name;
	e.syntax = p_row.syntax;
	e.description = p_row.description;
	e.support = (LangSupport)p_row.support;
	e.support_note = p_row.note;
	e.doc_url = p_url;
	return e;
}

LangDocEntry LangDocs::get_property(const String &p_name) {
	LangDocEntry e;
	const String name = p_name.begins_with("--") ? p_name : lower(p_name);
	if (name.is_empty() || name.begins_with("--")) {
		return e;
	}
	LangDialect::PropertyFacts facts;
	const bool engine_has = LangDialect::get_property_facts(name, facts);
	const String canonical = engine_has ? facts.canonical_name : name;
	const LangDocsData::PropertyRow *row = nullptr;
	for (const LangDocsData::PropertyRow &r : LangDocsData::property_rows) {
		if (canonical == r.name) {
			row = &r;
			break;
		}
	}
	if (!row) {
		if (engine_has) {
			// A property of properties.json with no row: a test fails; the card still says what the table knows.
			e.found = true;
			e.name = canonical;
			e.description = "A property of this engine's style system.";
		} else {
			return e;
		}
	} else {
		e.found = true;
		e.name = row->name;
		e.syntax = row->syntax;
		e.description = row->description;
		e.support = (LangSupport)row->support;
		e.support_note = row->note;
		e.doc_url = get_property_doc_url((LangDocCategory)row->category);
	}
	if (canonical.begins_with("-godot-")) {
		const LangNameDoc catalog = LangCatalog::get_css_doc(LANG_CSS_PROPERTY, canonical);
		if (!catalog.description.is_empty()) {
			e.description = catalog.description;
		} else if (e.description.is_empty()) {
			e.description = "A property of this engine, not part of CSS.";
		}
		if (!catalog.doc_url.is_empty()) {
			e.doc_url = catalog.doc_url;
		}
		e.support = LANG_SUPPORT_EXTENSION;
	}
	if (engine_has) {
		e.initial = facts.initial;
		e.inherited = facts.inherited;
		e.animation = facts.animation;
		e.is_shorthand = facts.is_shorthand;
		e.longhands = facts.longhands;
		if (name != canonical) {
			e.alias_of = canonical;
		}
		// The engine's table says whether the property exists: a row cannot call a property it has "not supported".
		if (e.support == LANG_SUPPORT_UNSUPPORTED) {
			e.support = LANG_SUPPORT_SUPPORTED;
			e.support_note = String();
		}
	} else {
		// Not in the table, so the cascade ignores it whatever its row says (a row that says otherwise is a test failure, task 743).
		e.support = LANG_SUPPORT_UNSUPPORTED;
		if (e.support_note.is_empty()) {
			e.support_note = "Not supported: the declaration is ignored.";
		}
	}
	return e;
}

Vector<String> LangDocs::get_documented_properties() {
	Vector<String> names;
	for (const StringName &n : css_get_supported_properties()) {
		names.push_back(n);
	}
	for (const LangDocsData::PropertyRow &r : LangDocsData::property_rows) {
		if (r.support == LANG_SUPPORT_UNSUPPORTED) {
			names.push_back(r.name);
		}
	}
	return names;
}

bool LangDocs::is_documented_property(const String &p_name) {
	return get_property(p_name).found;
}

bool LangDocs::is_global_keyword(const String &p_keyword) {
	const String k = lower(p_keyword);
	return k == "inherit" || k == "initial" || k == "unset" || k == "revert" || k == "revert-layer";
}

static bool property_in_list(const String &p_list, const String &p_property) {
	if (p_list == "*") {
		return false;
	}
	int from = 0;
	while (from <= p_list.length()) {
		int comma = p_list.find_char(',', from);
		if (comma < 0) {
			comma = p_list.length();
		}
		if (p_list.substr(from, comma - from) == p_property) {
			return true;
		}
		from = comma + 1;
	}
	return false;
}

LangDocEntry LangDocs::get_keyword(const String &p_property, const String &p_keyword) {
	LangDocEntry e;
	const String keyword = lower(p_keyword);
	String property = lower(p_property);
	// An alias or a longhand's shorthand shares the words of the property it stands for.
	LangDialect::PropertyFacts facts;
	if (!property.is_empty() && LangDialect::get_property_facts(property, facts)) {
		property = facts.canonical_name;
	}
	const LangDocsData::ValueRow *generic = nullptr;
	for (const LangDocsData::ValueRow &r : LangDocsData::value_rows) {
		if (keyword != r.keyword) {
			continue;
		}
		if (!property.is_empty() && property_in_list(r.properties, property)) {
			e.found = true;
			e.name = keyword;
			e.description = r.description;
			return e;
		}
		if (String(r.properties) == "*") {
			generic = &r;
		}
	}
	if (generic) {
		e.found = true;
		e.name = keyword;
		e.description = generic->description;
	}
	return e;
}

LangDocEntry LangDocs::get_unit(const String &p_unit) {
	const LangDocsData::NameRow *row = find_row(LangDocsData::unit_rows, p_unit, true);
	if (!row) {
		row = find_row(LangDocsData::unit_rows, lower(p_unit), true);
	}
	return row ? entry_from_row(*row, doc_url_for("#units-and-values")) : LangDocEntry();
}

LangDocEntry LangDocs::get_function(const String &p_name) {
	const LangDocsData::NameRow *row = find_row(LangDocsData::function_rows, p_name);
	return row ? entry_from_row(*row, doc_url_for("#units-and-values")) : LangDocEntry();
}

LangDocEntry LangDocs::get_pseudo_class(const String &p_name) {
	const String name = lower(p_name);
	if (name.begins_with("-godot-")) {
		const LangNameDoc doc = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_CLASS, name);
		LangDocEntry e;
		e.found = true;
		e.name = name;
		e.description = doc.description.is_empty() ? String("A state of this engine's own, not part of CSS.") : doc.description;
		e.support = LANG_SUPPORT_EXTENSION;
		e.doc_url = doc.doc_url.is_empty() ? doc_url_for("#godot-properties") : doc.doc_url;
		if (name == "-godot-device") {
			e.syntax = ":-godot-device( keyboard | mouse | gamepad | touch | xbox | playstation | switch | generic )";
		}
		return e;
	}
	const LangDocsData::NameRow *row = find_row(LangDocsData::pseudo_class_rows, name, true);
	if (!row) {
		return LangDocEntry();
	}
	LangDocEntry e = entry_from_row(*row, doc_url_for("#selectors"));
	if (name == "visited") {
		e.support = LANG_SUPPORT_PARTIAL;
		e.support_note = "It is recognised but never matches, as browsers do to stop pages spying on history.";
	}
	return e;
}

LangDocEntry LangDocs::get_pseudo_element(const String &p_name) {
	const String name = lower(p_name);
	if (name.begins_with("-godot-")) {
		const LangNameDoc doc = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_ELEMENT, name);
		LangDocEntry e;
		e.found = true;
		e.name = name;
		e.description = doc.description;
		e.support = LANG_SUPPORT_EXTENSION;
		e.doc_url = doc.doc_url;
		return e;
	}
	const LangDocsData::NameRow *row = find_row(LangDocsData::pseudo_element_rows, name, true);
	return row ? entry_from_row(*row, doc_url_for("#selectors")) : LangDocEntry();
}

LangDocEntry LangDocs::get_at_rule(const String &p_name) {
	const LangDocsData::NameRow *row = find_row(LangDocsData::at_rule_rows, p_name);
	return row ? entry_from_row(*row, doc_url_for("#at-rules")) : LangDocEntry();
}

LangDocEntry LangDocs::get_combinator(const String &p_combinator) {
	const LangDocsData::NameRow *row = find_row(LangDocsData::combinator_rows, p_combinator, true);
	if (!row) {
		return LangDocEntry();
	}
	LangDocEntry e = entry_from_row(*row, doc_url_for("#selectors"));
	e.name = String(row->syntax) + " combinator";
	e.syntax = row->name;
	return e;
}

LangDocEntry LangDocs::get_media_feature(const String &p_name) {
	String name = lower(p_name);
	if (name.begins_with("min-")) {
		name = name.substr(4);
	} else if (name.begins_with("max-")) {
		name = name.substr(4);
	}
	const LangDocsData::NameRow *row = find_row(media_feature_rows, name, true);
	return row ? entry_from_row(*row, doc_url_for("#at-rules")) : LangDocEntry();
}

LangDocEntry LangDocs::get_media_value(const String &p_feature, const String &p_value) {
	String feature = lower(p_feature);
	if (feature.begins_with("min-") || feature.begins_with("max-")) {
		feature = feature.substr(4);
	}
	const String value = lower(p_value);
	for (const LangDocsData::ValueRow &r : LangDocsData::media_value_rows) {
		if (value == r.keyword && property_in_list(r.properties, feature)) {
			LangDocEntry e;
			e.found = true;
			e.name = value;
			e.description = r.description;
			e.doc_url = doc_url_for("#at-rules");
			return e;
		}
	}
	return LangDocEntry();
}

LangDocEntry LangDocs::get_media_word(const String &p_word) {
	const LangDocsData::NameRow *row = find_row(LangDocsData::media_word_rows, lower(p_word), true);
	return row ? entry_from_row(*row, doc_url_for("#at-rules")) : LangDocEntry();
}

LangDocEntry LangDocs::get_element(const String &p_tag) {
	const String tag = lower(p_tag);
	for (const LangElementInfo &info : LangCatalog::get_elements()) {
		if (info.name == tag) {
			LangDocEntry e;
			e.found = true;
			e.name = tag;
			e.description = info.description;
			e.support = LANG_SUPPORT_EXTENSION;
			e.doc_url = info.doc_url;
			return e;
		}
	}
	const LangDocsData::NameRow *row = find_row(LangDocsData::element_rows, tag, true);
	return row ? entry_from_row(*row, LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_html.html")) : LangDocEntry();
}

LangDocEntry LangDocs::get_attribute(const String &p_tag, const String &p_name) {
	const String name = lower(p_name);
	const String tag = lower(p_tag);
	// The dialect's attributes of an element, then those of any element.
	for (const LangElementInfo &info : LangCatalog::get_elements()) {
		if (info.name == tag) {
			for (const LangNameDoc &a : info.attributes) {
				if (a.name == name) {
					LangDocEntry e;
					e.found = true;
					e.name = name;
					e.description = a.description;
					e.support = LANG_SUPPORT_EXTENSION;
					e.doc_url = a.doc_url;
					return e;
				}
			}
		}
	}
	for (const LangNameDoc &a : LangCatalog::get_global_attributes()) {
		if (a.name == name) {
			LangDocEntry e;
			e.found = true;
			e.name = name;
			e.description = a.description;
			e.support = LANG_SUPPORT_EXTENSION;
			e.doc_url = a.doc_url;
			return e;
		}
	}
	const LangDocsData::NameRow *row = find_row(LangDocsData::attribute_rows, name, true);
	if (!row && name.begins_with("data-")) {
		row = find_row(LangDocsData::attribute_rows, "data-", true);
	}
	if (!row && name.begins_with("aria-")) {
		row = find_row(LangDocsData::attribute_rows, "aria-", true);
	}
	if (!row) {
		return LangDocEntry();
	}
	LangDocEntry e = entry_from_row(*row, LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_html.html"));
	if (name.begins_with("data-") || name.begins_with("aria-")) {
		e.name = name;
	}
	return e;
}

template <typename T, int N>
static Vector<String> names_of(const T (&p_rows)[N]) {
	Vector<String> out;
	for (int i = 0; i < N; i++) {
		out.push_back(p_rows[i].name);
	}
	return out;
}

Vector<String> LangDocs::get_documented_functions() {
	return names_of(LangDocsData::function_rows);
}

Vector<String> LangDocs::get_documented_pseudo_classes() {
	return names_of(LangDocsData::pseudo_class_rows);
}

Vector<String> LangDocs::get_documented_pseudo_elements() {
	return names_of(LangDocsData::pseudo_element_rows);
}

Vector<String> LangDocs::get_documented_at_rules() {
	return names_of(LangDocsData::at_rule_rows);
}

Vector<String> LangDocs::get_documented_elements() {
	return names_of(LangDocsData::element_rows);
}

Vector<String> LangDocs::get_documented_property_rows() {
	return names_of(LangDocsData::property_rows);
}

Vector<String> LangDocs::get_documented_media_features() {
	return names_of(media_feature_rows);
}

} // namespace HtmlUI
