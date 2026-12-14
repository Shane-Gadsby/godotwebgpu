/**************************************************************************/
/*  computed_model.h                                                      */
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

#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// What the Computed pane shows, as the browsers' dev tools do: every computed property with its value, the ones still at their initial
// value hidden until "Show all", a filter, and under each property the declarations that set it with where each is, the one that wins
// first. Built from the page's computed values and the Styles pane's sections (style_model.h), so the two panes agree on every rule,
// location and what is switched off. Plain dictionaries and no scene types, so the unit tests drive it; the pane that draws it is
// html_ui_computed_pane.h, shared by the UI main screen and the debugger tab.
//
//   row    {property, value, is_default, group (the category's name, "" when ungrouped), traces: [trace]}
//   trace  {selector, location (the label: "app.css:12"), file, line, rule_key (the Styles pane's key of the rule), declared (the
//           property as written: "margin" for a shorthand that sets margin-top), value (as written), important, overridden (a
//           declaration that loses for this property), inherited, from ("div#outer.wrap" for an inherited trace), kind}

namespace HtmlUI {

class ComputedModel {
public:
	// How the rows are ordered. Chrome's Computed tab sorts by name and can group by category; the engine's also puts what a declaration
	// sets above what is only inherited or at its initial value.
	enum Sort {
		SORT_NAME, // by property name
		SORT_SET_FIRST, // properties a declaration sets first (by name), then the rest (by name)
	};
	struct Options {
		bool show_all = false;
		bool group = false; // Layout, Text, Appearance, Animation, Other: the rows of one category together under its name
		Sort sort = SORT_NAME;
	};

	// The category a property is listed under when grouping: "Layout", "Text", "Appearance", "Animation" or "Other".
	static String category_of(const String &p_property);
	static Vector<String> get_categories();

	// p_computed: HtmlView.get_computed_styles() of the element. p_default: HtmlView.get_default_computed_properties() (the names whose
	// value is the initial one). p_sections: StyleModel::build_sections() of the same element. p_filter: a substring of the property name
	// or the value, any case. Sorted by property name. A property at its initial value shows only with p_show_all, unless a declaration
	// sets it (the user wrote it, so they want to see it).
	static Array build_rows(const Dictionary &p_computed, const Array &p_default, const Array &p_sections, const String &p_filter, bool p_show_all);
	static Array build_rows(const Dictionary &p_computed, const Array &p_default, const Array &p_sections, const String &p_filter, const Options &p_options);

	// The declarations (not switched off) of the sections that set p_property for the element, strongest first. An inherited
	// property takes the nearest ancestor's only, and only when no declaration of the element's own sets it.
	static Array traces_for(const String &p_property, const Array &p_sections);
};

} // namespace HtmlUI
