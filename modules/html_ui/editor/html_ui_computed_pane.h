/**************************************************************************/
/*  html_ui_computed_pane.h                                               */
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

#include "computed_model.h"

#include "core/templates/hash_set.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/gui/box_container.h"

class CheckBox;
class LineEdit;
class OptionButton;
class Tree;
class TreeItem;

// The Computed pane of the UI main screen and of the debugger's HTML UI tab, as the browsers' dev tools draw it: a filter and "Show all",
// then every computed property with its value (the ones at their initial value only when "Show all" is ticked, or a declaration sets
// them), each of which opens to the declarations that set it, the winner first, overridden ones struck through, with the rule's file and
// line. "Group" lists the properties under Layout, Text, Appearance, Animation and Other, and the sort menu puts the ones a declaration
// sets above the rest.
// Choosing a declaration asks the host to show that rule in the Styles pane. What it shows comes from ComputedModel (computed_model.h);
// the host hands it the page's computed values and the sections of its Styles pane.
//
//   rule_requested(rule_key: String, file: String, line: int)   a declaration of a property was chosen (double click, or Enter)
class HtmlUIComputedPane : public VBoxContainer {
	GDCLASS(HtmlUIComputedPane, VBoxContainer);

	LineEdit *filter = nullptr;
	CheckBox *show_all = nullptr;
	CheckBox *group = nullptr;
	OptionButton *sort = nullptr;
	Tree *tree = nullptr;

	Dictionary computed;
	Array defaults;
	Array sections;
	HashSet<String> collapsed_groups; // The category headings the user closed.
	HashSet<String> expanded; // The properties the user opened: they stay open when the values refresh.
	Array rows; // What the tree shows (ComputedModel::build_rows()).
	bool rebuilding = false;

	void _rebuild();
	void _filter_changed(const String &p_text);
	void _show_all_toggled(bool p_on);
	void _group_toggled(bool p_on);
	void _sort_selected(int p_index);
	void _draw_strike(Object *p_item, const Rect2 &p_rect, int p_column);
	TreeItem *_find_property_item(const String &p_property) const;
	static bool _is_property_item(TreeItem *p_item);
	void _item_collapsed(Object *p_item);
	void _item_activated();

protected:
	static void _bind_methods();

public:
	// The page's computed values (a {property: value} dictionary), the properties among them at their initial value, and the
	// Styles pane's sections (StyleModel::build_sections()).
	void set_data(const Dictionary &p_computed, const Array &p_default, const Array &p_sections);
	void clear();
	Tree *get_tree() const { return tree; }

	// What the pane shows, one line per row, for the tests: `property: value` for a property (` default` when it is at its initial
	// value) and, when grouping, `== Category ==` before a category's first property, and `    selector | location | value | flags` for each declaration under an open property (flags: struck, inherited
	// from ..., important).
	Vector<String> describe_rows() const;
	// The tests do what a user does: type in the filter, tick Show all, open a property, choose a declaration under it.
	void test_set_filter(const String &p_text);
	void test_set_show_all(bool p_on);
	void test_set_group(bool p_on);
	void test_set_sort(HtmlUI::ComputedModel::Sort p_sort);
	// Whether the declaration under an open property is drawn struck through (an overridden one is), for the tests.
	bool test_is_struck(const String &p_property, int p_index) const;
	bool test_expand(const String &p_property, bool p_open = true);
	// Chooses the p_index-th declaration of an open property (emits rule_requested). False when there is none.
	bool test_activate(const String &p_property, int p_index);

	HtmlUIComputedPane();
};
