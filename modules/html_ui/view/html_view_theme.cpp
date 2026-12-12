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

#include "html_view.h"

#include "../theme/theme_stylesheet.h"

#include "core/templates/hash_set.h"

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

// The --theme-* names the page spells out.
String HtmlView::_make_theme_variable_source() {
	HashSet<String> names;
	_collect_theme_names(html_source, names);
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet != (theme_variables_sheet.is_valid() ? &theme_variables_sheet->get_data() : nullptr)) {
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
	const String source = _make_theme_variable_source();
	if (source.is_empty() && theme_variables_sheet.is_null()) {
		return;
	}
	if (theme_variables_sheet.is_null()) {
		theme_variables_sheet.instantiate();
	}
	if (theme_variables_sheet->get_source() != source) {
		theme_variables_sheet->set_source(source);
	}
	StyleSheetEntry e;
	e.sheet = &theme_variables_sheet->get_data();
	e.origin = ORIGIN_USER_AGENT;
	e.order = -1;
	sheet_entries.push_back(e);
}
