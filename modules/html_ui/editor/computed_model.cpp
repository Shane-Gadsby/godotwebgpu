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
			if (bool(decl.get("disabled", false)) || !css_declaration_sets_property(decl.get("property", String()), p_property)) {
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

Array ComputedModel::build_rows(const Dictionary &p_computed, const Array &p_default, const Array &p_sections, const String &p_filter, bool p_show_all) {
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
		row["traces"] = traces;
		rows.push_back(row);
	}
	return rows;
}

} // namespace HtmlUI
