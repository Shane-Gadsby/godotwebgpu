/**************************************************************************/
/*  computed_model.cpp                                                    */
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

#include "computed_model.h"

#include "../style/css_values.h"

#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"

namespace HtmlUI {

namespace {

Dictionary make_trace(const Dictionary &p_rule, const Dictionary &p_decl, bool p_inherited, const String &p_from, bool p_overridden) {
	Dictionary t;
	t["selector"] = p_rule.get("selector", String());
	t["location"] = p_rule.get("location", String());
	t["file"] = p_rule.get("file", String());
	const int decl_line = p_decl.get("line", 0);
	t["line"] = decl_line > 0 && decl_line < (1 << 20) ? decl_line : int(p_rule.get("line", 0));
	t["rule_key"] = p_rule.get("key", String());
	t["kind"] = p_rule.get("kind", String());
	t["declared"] = p_decl.get("property", String());
	t["value"] = p_decl.get("value", String());
	t["important"] = p_decl.get("important", false);
	t["overridden"] = p_overridden;
	t["inherited"] = p_inherited;
	t["from"] = p_from;
	return t;
}

// The section's declarations that set the property, in the order the pane lists them (strongest first).
void collect(const Dictionary &p_section, const String &p_property, Array &r_out) {
	const bool inherited = p_section.get("inherited", false);
	const String from = String(p_section.get("title", String())).trim_prefix("Inherited from ");
	const Array rules = p_section.get("rules", Array());
	for (int r = 0; r < rules.size(); r++) {
		const Dictionary rule = rules[r];
		const Array decls = rule.get("decls", Array());
		for (int d = 0; d < decls.size(); d++) {
			const Dictionary decl = decls[d];
			if (bool(decl.get("disabled", false)) || bool(decl.get("invalid", false)) || !css_declaration_sets_property(decl.get("property", String()), p_property)) {
				continue;
			}
			r_out.push_back(make_trace(rule, decl, inherited, inherited ? from : String(), bool(decl.get("overridden", false))));
		}
	}
}

} // namespace

Array ComputedModel::traces_for(const String &p_property, const Array &p_sections) {
	Array own;
	Array inherited;
	for (int i = 0; i < p_sections.size(); i++) {
		const Dictionary section = p_sections[i];
		if (bool(section.get("inherited", false))) {
			if (inherited.is_empty()) { // The nearest ancestor that sets it wins.
				collect(section, p_property, inherited);
			}
		} else {
			collect(section, p_property, own);
		}
	}
	Array out;
	if (!own.is_empty()) {
		// The strongest declaration that nothing beats is the one that gives the value; the rest are struck. A shorthand is
		// "overridden" only when every longhand of it loses, so the first one not overridden is the winner for this property.
		int winner = 0;
		for (int i = 0; i < own.size(); i++) {
			if (!bool(Dictionary(own[i]).get("overridden", false))) {
				winner = i;
				break;
			}
		}
		for (int i = 0; i < own.size(); i++) {
			Dictionary t = own[i];
			t["overridden"] = i != winner;
			out.push_back(t);
		}
		// The winner first.
		if (winner != 0) {
			Variant w = out[winner];
			out.remove_at(winner);
			out.insert(0, w);
		}
	} else if (!p_property.begins_with("--") && css_property_name_is_inherited(p_property)) {
		for (int i = 0; i < inherited.size(); i++) {
			out.push_back(inherited[i]);
		}
	}
	return out;
}

Vector<String> ComputedModel::get_categories() {
	Vector<String> out;
	out.push_back("Layout");
	out.push_back("Text");
	out.push_back("Appearance");
	out.push_back("Animation");
	out.push_back("Other");
	return out;
}

String ComputedModel::category_of(const String &p_property) {
	static const char *const layout_prefixes[] = { "display", "position", "top", "right", "bottom", "left", "inset", "float", "clear", "width", "height", "min-", "max-", "margin", "padding", "box-sizing", "flex", "grid", "align-", "justify-", "place-", "gap", "row-gap", "column-gap", "order", "overflow", "z-index", "aspect-ratio", "columns", "column-", "contain", "container", "content-visibility", "anchor", "position-", "visibility", "writing-mode", "direction", "inline-size", "block-size", "scroll-", "object-", "isolation", nullptr };
	static const char *const text_prefixes[] = { "font", "text-", "line-", "letter-spacing", "word-", "white-space", "hyphens", "tab-size", "=color", "quotes", "unicode-bidi", "vertical-align", "list-style", "counter-", "caret", "-godot-text", "initial-letter", "hanging-punctuation", "overflow-wrap", "-webkit-text", "ruby-", "line-break", "=content", nullptr };
	static const char *const animation_prefixes[] = { "animation", "transition", "will-change", "view-transition", "offset", "motion", nullptr };
	static const char *const appearance_prefixes[] = { "background", "border", "outline", "opacity", "box-shadow", "filter", "backdrop-filter", "mix-blend-mode", "transform", "perspective", "rotate", "scale", "translate", "clip", "mask", "cursor", "appearance", "pointer-events", "user-select", "accent-color", "fill", "stroke", "shape-", "image-rendering", "-godot-", "backface-visibility", "=color-scheme", "scrollbar", nullptr };
	const String name = p_property.to_lower();
	// "flex" takes flex-grow and the rest of its family, "align-" everything that starts so, "=color" the property itself only.
	const auto matches = [&](const char *const *p_list) {
		for (int i = 0; p_list[i]; i++) {
			const String entry = p_list[i];
			if (entry.begins_with("=")) {
				if (name == entry.substr(1)) {
					return true;
				}
			} else if (entry.ends_with("-") ? name.begins_with(entry) : (name == entry || name.begins_with(entry + "-"))) {
				return true;
			}
		}
		return false;
	};
	// The more specific tables first: "text-align" is Text, "border-width" is Appearance, "overflow-wrap" is Text.
	if (matches(animation_prefixes)) {
		return "Animation";
	}
	if (matches(text_prefixes)) {
		return "Text";
	}
	if (matches(layout_prefixes)) {
		return "Layout";
	}
	if (matches(appearance_prefixes)) {
		return "Appearance";
	}
	return "Other";
}

Array ComputedModel::build_rows(const Dictionary &p_computed, const Array &p_default, const Array &p_sections, const String &p_filter, bool p_show_all) {
	Options options;
	options.show_all = p_show_all;
	return build_rows(p_computed, p_default, p_sections, p_filter, options);
}

Array ComputedModel::build_rows(const Dictionary &p_computed, const Array &p_default, const Array &p_sections, const String &p_filter, const Options &p_options) {
	const bool p_show_all = p_options.show_all;
	HashSet<String> defaults;
	for (int i = 0; i < p_default.size(); i++) {
		defaults.insert(p_default[i]);
	}
	const String needle = p_filter.strip_edges().to_lower();
	Array keys = p_computed.keys();
	keys.sort();
	Array rows;
	for (int i = 0; i < keys.size(); i++) {
		const String property = keys[i];
		const String value = p_computed[property];
		if (!needle.is_empty() && !property.to_lower().contains(needle) && !value.to_lower().contains(needle)) {
			continue;
		}
		const Array traces = traces_for(property, p_sections);
		const bool is_default = defaults.has(property);
		if (is_default && !p_show_all && traces.is_empty()) {
			continue;
		}
		Dictionary row;
		row["property"] = property;
		row["value"] = value;
		row["is_default"] = is_default;
		row["group"] = p_options.group ? category_of(property) : String();
		row["traces"] = traces;
		rows.push_back(row);
	}
	if (p_options.sort == SORT_SET_FIRST || p_options.group) {
		// A stable sort over the name order the rows came in: the category (when grouping), then the set ones (when asked).
		const Vector<String> categories = get_categories();
		struct RowLess {
			Vector<String> categories;
			bool set_first = false;
			bool group = false;
			bool operator()(const Dictionary &a, const Dictionary &b) const {
				if (group) {
					const int ca = categories.find(String(a["group"])), cb = categories.find(String(b["group"]));
					if (ca != cb) {
						return ca < cb;
					}
				}
				if (set_first) {
					const bool sa = !Array(a["traces"]).is_empty(), sb = !Array(b["traces"]).is_empty();
					if (sa != sb) {
						return sa;
					}
				}
				return String(a["property"]) < String(b["property"]);
			}
		};
		Vector<Dictionary> list;
		for (int i = 0; i < rows.size(); i++) {
			list.push_back(rows[i]);
		}
		SortArray<Dictionary, RowLess> sorter{ RowLess{ categories, p_options.sort == SORT_SET_FIRST, p_options.group } };
		sorter.sort(list.ptrw(), list.size());
		rows.clear();
		for (const Dictionary &d : list) {
			rows.push_back(d);
		}
	}
	return rows;
}

} // namespace HtmlUI
