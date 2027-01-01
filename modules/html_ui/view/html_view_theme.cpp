/**************************************************************************/
/*  html_view_theme.cpp                                                   */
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

#include "../theme/theme_stylesheet.h"
#include "html_system_env.h"
#include "html_view.h"

#include "core/templates/hash_set.h"
#include "scene/main/window.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"

// The project theme's items as CSS custom properties: var(--theme-Button-font_color) reads the font_color of Button the way a
// native Button in this view's place would (this view's theme, then its ancestors', the project theme, the default theme), so a
// page and the Controls around it can share one source of style. Names are --theme-<Type>-<item>; the dashes of the item are
// underscores in the theme (--theme-Button-font-color works too). A colour is written as a colour, a constant or a font size as
// px. Only the names a style sheet or the document spells out are made, as a user agent sheet below every author rule, so an
// author rule `:root { --theme-Button-font_color: red }` still wins and a page that does not use any pays for nothing.

using namespace HtmlUI;

static void _collect_theme_names(const String &p_text, HashSet<String> &r_names) {
	static const String prefix = "--theme-";
	int pos = 0;
	while ((pos = p_text.find(prefix, pos)) >= 0) {
		int end = pos + prefix.length();
		while (end < p_text.length() && (is_ascii_alphanumeric_char(p_text[end]) || p_text[end] == '_' || p_text[end] == '-')) {
			end++;
		}
		if (end > pos + prefix.length()) {
			r_names.insert(p_text.substr(pos, end - pos));
		}
		pos = end;
	}
}

// Every custom property name (`--name`) in a text.
static void _collect_custom_property_names(const String &p_text, HashSet<String> &r_names) {
	int pos = 0;
	while ((pos = p_text.find("--", pos)) >= 0) {
		int end = pos + 2;
		while (end < p_text.length() && (is_ascii_alphanumeric_char(p_text[end]) || p_text[end] == '_' || p_text[end] == '-')) {
			end++;
		}
		if (end > pos + 2) {
			r_names.insert(p_text.substr(pos, end - pos));
		}
		pos = end;
	}
}

// The names the page spells out: its markup and every sheet of it but the ones made here.
void HtmlView::_collect_variable_mentions(HashSet<String> &r_names) const {
	_collect_custom_property_names(html_source, r_names);
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet != (theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr) && e.sheet != (style_overrides_sheet.is_valid() ? &style_overrides_sheet->get_data() : nullptr)) {
			_collect_custom_property_names(e.sheet->source, r_names);
		}
	}
}

// The values a page reads from the themes: `defaults` for the custom properties it spells out that a Theme's sheet or a value set at
// runtime has (below every rule of the page), `overrides` for the values set at runtime (above them).
void HtmlView::_make_style_variable_sources(const HashSet<String> &p_names, String &r_defaults, String &r_overrides) const {
	r_defaults = String();
	r_overrides = String();
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db || !is_inside_tree()) {
		return;
	}
	HashMap<String, String> overrides;
	db->get_style_variable_overrides_in_scope(this, overrides);
	Vector<String> names;
	for (const String &n : p_names) {
		if (!n.begins_with("--theme-")) {
			names.push_back(n);
		}
	}
	names.sort();
	String defaults;
	for (const String &name : names) {
		ThemeDB::StyleVariable variable;
		if (!overrides.has(name) && db->find_style_variable(this, name, variable) && !variable.text.is_empty()) {
			defaults += "\t" + name + ": " + variable.text + ";\n";
		}
	}
	if (!defaults.is_empty()) {
		r_defaults = ":root {\n" + defaults + "}\n";
	}
	Vector<String> override_names;
	for (const KeyValue<String, String> &E : overrides) {
		override_names.push_back(E.key);
	}
	override_names.sort();
	String important;
	for (const String &name : override_names) {
		important += "\t" + name + ": " + overrides[name] + " !important;\n";
	}
	if (!important.is_empty()) {
		r_overrides = ":root {\n" + important + "}\n";
	}
}

void HtmlView::_on_theme_variant_changed(const String &p_variant) {
	SystemEnvironment::invalidate(); // the system's colour scheme may be what moved the variant
	queue_update();
}

void HtmlView::set_theme_variant(const String &p_variant) {
	const String variant = p_variant.strip_edges();
	if (variant == theme_variant) {
		return;
	}
	theme_variant = variant;
	queue_update();
}

// The variant of the nearest Theme above the page that names one, the page's own first. Windows and Controls are the nodes that
// carry a Theme; the project's own variant (ThemeDB) is what is left when none does.
String HtmlView::_get_effective_theme_variant() const {
	if (!theme_variant.is_empty()) {
		return theme_variant;
	}
	for (const Node *n = this; n; n = n->get_parent()) {
		Ref<Theme> theme;
		if (const Control *c = Object::cast_to<Control>(n)) {
			theme = c->get_theme();
		} else if (const Window *w = Object::cast_to<Window>(n)) {
			theme = w->get_theme();
		}
		if (theme.is_valid() && !theme->get_stylesheet_variant().is_empty()) {
			return theme->get_stylesheet_variant();
		}
	}
	return ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_effective_theme_variant() : String();
}

PackedStringArray HtmlView::get_theme_variants() const {
	HashSet<String> names;
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet != (theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr) && e.sheet != (style_overrides_sheet.is_valid() ? &style_overrides_sheet->get_data() : nullptr)) {
			ThemeStylesheet::collect_variants(*e.sheet, names);
		}
	}
	Vector<String> sorted;
	for (const String &name : names) {
		sorted.push_back(name);
	}
	sorted.sort();
	PackedStringArray out;
	for (const String &name : sorted) {
		out.push_back(name);
	}
	return out;
}

void HtmlView::collect_font_faces(Vector<StylesheetFontFace> &r_faces) const {
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet != (theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr) && e.sheet != (style_overrides_sheet.is_valid() ? &style_overrides_sheet->get_data() : nullptr) && e.sheet->source.contains("@font-face")) {
			StylesheetVariables::scan_font_faces(*e.sheet, e.sheet->source_path.is_empty() ? _document_path() : e.sheet->source_path, r_faces);
		}
	}
}

// What ThemeDB::get_theme_variants() adds for the pages on screen.
void HtmlView::collect_page_theme_variants(HashSet<String> &r_variants) {
	for (const HtmlView *view : get_live_views()) {
		for (const String &name : view->get_theme_variants()) {
			r_variants.insert(name);
		}
	}
}

void HtmlView::_on_root_font_scale_changed(float p_scale) {
	queue_update();
}

// The variant in force is the data-theme of the root element, so the page's own `[data-theme="dark"]` rules answer to it with the
// Theme's. The page's own value comes back when no variant is set.
String HtmlView::_sync_theme_variant_attribute() {
	const String want = _get_effective_theme_variant();
	const NodeId root = dom.get_document_element();
	if (root == INVALID_NODE) {
		return want;
	}
	static const StringName attribute("data-theme");
	seen_theme_variant = want;
	if (want.is_empty()) {
		if (variant_attr_applied) {
			if (variant_attr_had_author) {
				dom.set_attribute(root, attribute, variant_attr_author);
			} else {
				dom.remove_attribute(root, attribute);
			}
			variant_attr_applied = false;
		}
		return want;
	}
	const String *current = dom.get_attribute(root, attribute);
	if (!variant_attr_applied) {
		variant_attr_had_author = current != nullptr;
		variant_attr_author = current ? *current : String();
		variant_attr_applied = true;
	}
	if (!current || *current != want) {
		dom.set_attribute(root, attribute, want);
	}
	return want;
}

void HtmlView::_on_style_variable_changed(const String &p_name, const Ref<Theme> &p_theme) {
	if (!is_inside_tree()) {
		return;
	}
	if (!style_variables_used) {
		// Nothing the page spells out was given by a theme before: a value just set may be the first.
		HashMap<String, String> overrides;
		if (ThemeDB::get_singleton()) {
			ThemeDB::get_singleton()->get_style_variable_overrides_in_scope(this, overrides);
		}
		if (overrides.is_empty()) {
			return;
		}
	}
	sheets_dirty.note_edit(); // the two sheets of values are made again; the rules that differ say what restyles
	queue_update();
}

// The --theme-* names the page spells out.
String HtmlView::_make_theme_variable_source() {
	HashSet<String> names;
	_collect_theme_names(html_source, names);
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet != (theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr) && e.sheet != (style_overrides_sheet.is_valid() ? &style_overrides_sheet->get_data() : nullptr)) {
			_collect_theme_names(e.sheet->source, names);
		}
	}
	theme_variables_used = !names.is_empty();
	theme_variables_pending = false;
	if (names.is_empty()) {
		return String();
	}
	if (!is_inside_tree()) {
		// The theme a control reads is the one it is styled by in the tree: ask again when it enters.
		theme_variables_pending = true;
		return String();
	}
	Vector<String> sorted;
	for (const String &n : names) {
		sorted.push_back(n);
	}
	sorted.sort();
	String out = ":root {\n";
	for (const String &name : sorted) {
		const String rest = name.substr(8);
		const int dash = rest.find_char('-');
		if (dash <= 0 || dash + 1 >= rest.length()) {
			continue;
		}
		const StringName type = rest.substr(0, dash);
		const StringName item = rest.substr(dash + 1).replace("-", "_");
		String value;
		// An item the default theme knows says what it is; any other is a colour or a constant a theme of the project made, or a
		// font size (a name that ends in _size: has_theme_font_size() is true for every name, the default size answers it).
		Theme::DataType kind = Theme::DATA_TYPE_COLOR;
		bool known = ThemeStylesheet::get_item_kind(type, item, kind);
		if (!known) {
			if (has_theme_color(item, type)) {
				kind = Theme::DATA_TYPE_COLOR;
			} else if (has_theme_constant(item, type)) {
				kind = Theme::DATA_TYPE_CONSTANT;
			} else if (String(item).ends_with("_size") && has_theme_font_size(item, type)) {
				kind = Theme::DATA_TYPE_FONT_SIZE;
			} else {
				continue;
			}
		}
		if (kind == Theme::DATA_TYPE_COLOR) {
			value = "#" + get_theme_color(item, type).to_html(true);
		} else if (kind == Theme::DATA_TYPE_CONSTANT) {
			value = itos(get_theme_constant(item, type)) + "px";
		} else if (kind == Theme::DATA_TYPE_FONT_SIZE) {
			value = itos(get_theme_font_size(item, type)) + "px";
		}
		if (!value.is_empty()) {
			out += "\t" + name + ": " + value + ";\n";
		}
	}
	out += "}\n";
	return out;
}

void HtmlView::_sync_theme_variables() {
	String source = _make_theme_variable_source();
	HashSet<String> mentions;
	_collect_variable_mentions(mentions);
	String defaults, overrides;
	_make_style_variable_sources(mentions, defaults, overrides);
	variable_mentions = mentions;
	variable_defaults_seen = defaults;
	variable_overrides_seen = overrides;
	style_variables_used = !defaults.is_empty() || !overrides.is_empty();
	bool mentioned = false;
	for (const String &name : mentions) {
		mentioned = mentioned || !name.begins_with("--theme-");
	}
	style_variables_used = style_variables_used || mentioned;
	style_variables_pending = mentioned && !is_inside_tree();
	source += defaults;
	if (!source.is_empty() || theme_variables_sheet.is_valid()) {
		if (theme_variables_sheet.is_null()) {
			theme_variables_sheet.instantiate();
		}
		if (theme_variables_sheet->get_source() != source) {
			theme_variables_sheet->set_source(source);
		}
		StyleSheetEntry e;
		e.sheet = &theme_variables_sheet->get_data();
		e.owner = theme_variables_sheet->get_data_owner();
		e.origin = ORIGIN_USER_AGENT;
		e.order = -1;
		sheet_entries.push_back(e);
	}
	if (!overrides.is_empty() || style_overrides_sheet.is_valid()) {
		if (style_overrides_sheet.is_null()) {
			style_overrides_sheet.instantiate();
		}
		if (style_overrides_sheet->get_source() != overrides) {
			style_overrides_sheet->set_source(overrides);
		}
		StyleSheetEntry e;
		e.sheet = &style_overrides_sheet->get_data();
		e.owner = style_overrides_sheet->get_data_owner();
		e.origin = ORIGIN_AUTHOR;
		e.order = 1 << 30;
		sheet_entries.push_back(e);
	}
}
