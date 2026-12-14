/**************************************************************************/
/*  html_ui_computed_pane.cpp                                             */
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

#include "html_ui_computed_pane.h"

#include "computed_model.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/check_box.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/tree.h"

namespace {

// Column 0 the property (or the rule's selector), 1 its value (or the declared text), 2 where (a rule's file and line).
enum {
	COLUMN_NAME = 0,
	COLUMN_VALUE = 1,
	COLUMN_WHERE = 2,
};

// What a declaration under a property says: `margin: 4px 8px` when it is a shorthand, the value alone when it is the property itself.
String declared_text(const String &p_property, const Dictionary &p_trace) {
	String text = p_trace.get("value", String());
	if (bool(p_trace.get("important", false))) {
		text += " !important";
	}
	const String declared = p_trace.get("declared", String());
	return declared.to_lower() == p_property ? text : declared + ": " + text;
}

} // namespace

HtmlUIComputedPane::HtmlUIComputedPane() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	filter = memnew(LineEdit);
	filter->set_placeholder(TTR("Filter"));
	filter->set_clear_button_enabled(true);
	filter->set_h_size_flags(SIZE_EXPAND_FILL);
	filter->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIComputedPane::_filter_changed));
	bar->add_child(filter);
	show_all = memnew(CheckBox);
	show_all->set_text(TTR("Show all"));
	show_all->set_tooltip_text(TTR("Also list the properties that still have their initial value."));
	show_all->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIComputedPane::_show_all_toggled));
	bar->add_child(show_all);
	group = memnew(CheckBox);
	group->set_text(TTR("Group"));
	group->set_tooltip_text(TTR("List the properties under Layout, Text, Appearance, Animation and Other."));
	group->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIComputedPane::_group_toggled));
	bar->add_child(group);
	sort = memnew(OptionButton);
	sort->add_item(TTR("Sort by name"), HtmlUI::ComputedModel::SORT_NAME);
	sort->add_item(TTR("Set ones first"), HtmlUI::ComputedModel::SORT_SET_FIRST);
	sort->set_tooltip_text(TTR("Sort by property name, or list the properties a declaration sets above the rest."));
	sort->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIComputedPane::_sort_selected));
	bar->add_child(sort);

	tree = memnew(Tree);
	tree->set_columns(3);
	tree->set_hide_root(true);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->set_column_expand_ratio(COLUMN_NAME, 3);
	tree->set_column_expand_ratio(COLUMN_VALUE, 3);
	tree->set_column_expand_ratio(COLUMN_WHERE, 2);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->connect("item_collapsed", callable_mp(this, &HtmlUIComputedPane::_item_collapsed));
	tree->connect("item_activated", callable_mp(this, &HtmlUIComputedPane::_item_activated));
	add_child(tree);
}

void HtmlUIComputedPane::_bind_methods() {
	ADD_SIGNAL(MethodInfo("rule_requested", PropertyInfo(Variant::STRING, "rule_key"), PropertyInfo(Variant::STRING, "file"), PropertyInfo(Variant::INT, "line")));
}

void HtmlUIComputedPane::set_data(const Dictionary &p_computed, const Array &p_default, const Array &p_sections) {
	computed = p_computed;
	defaults = p_default;
	sections = p_sections;
	_rebuild();
}

void HtmlUIComputedPane::clear() {
	set_data(Dictionary(), Array(), Array());
}

void HtmlUIComputedPane::_filter_changed(const String &p_text) {
	_rebuild();
}

void HtmlUIComputedPane::_show_all_toggled(bool p_on) {
	_rebuild();
}

void HtmlUIComputedPane::_group_toggled(bool p_on) {
	_rebuild();
}

void HtmlUIComputedPane::_sort_selected(int p_index) {
	_rebuild();
}

// A property row, as against a category heading (String metadata "#group:Layout") or a declaration under a property (Dictionary).
bool HtmlUIComputedPane::_is_property_item(TreeItem *p_item) {
	const Variant meta = p_item->get_metadata(0);
	return meta.get_type() == Variant::STRING && !String(meta).begins_with("#group:");
}

TreeItem *HtmlUIComputedPane::_find_property_item(const String &p_property) const {
	TreeItem *root = tree->get_root();
	for (TreeItem *top = root ? root->get_first_child() : nullptr; top; top = top->get_next()) {
		if (_is_property_item(top)) {
			if (String(top->get_metadata(0)) == p_property) {
				return top;
			}
			continue;
		}
		for (TreeItem *item = top->get_first_child(); item; item = item->get_next()) {
			if (_is_property_item(item) && String(item->get_metadata(0)) == p_property) {
				return item;
			}
		}
	}
	return nullptr;
}

// A declaration that loses is struck through, as in Chrome's Computed tab: a line over its selector, its value and its file.
void HtmlUIComputedPane::_draw_strike(Object *p_item, const Rect2 &p_rect, int p_column) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || item->get_text(p_column).is_empty()) {
		return;
	}
	Ref<Font> font = tree->get_theme_font(SceneStringName(font), SNAME("Tree"));
	const int font_size = tree->get_theme_font_size(SceneStringName(font_size), SNAME("Tree"));
	const float pad = tree->get_theme_constant(SNAME("h_separation"), SNAME("Tree"));
	const float width = MIN(font->get_string_size(item->get_text(p_column), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x, MAX(0.0f, p_rect.size.x - pad));
	const float y = p_rect.position.y + p_rect.size.y * 0.5f - 1.5f * EDSCALE;
	const Color color = tree->get_theme_color(SceneStringName(font_color), SNAME("Tree")) * Color(1, 1, 1, 0.75);
	tree->draw_line(Point2(p_rect.position.x + pad, y), Point2(p_rect.position.x + pad + width, y), color, MAX(1.0f, EDSCALE));
}

void HtmlUIComputedPane::_item_collapsed(Object *p_item) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (rebuilding || !item) {
		return;
	}
	const Variant meta = item->get_metadata(0);
	if (meta.get_type() == Variant::STRING && String(meta).begins_with("#group:")) {
		const String name = String(meta).substr(7);
		if (item->is_collapsed()) {
			collapsed_groups.insert(name);
		} else {
			collapsed_groups.erase(name);
		}
		return;
	}
	if (!_is_property_item(item)) {
		return;
	}
	const String property = item->get_metadata(0);
	if (item->is_collapsed()) {
		expanded.erase(property);
	} else {
		expanded.insert(property);
	}
}

void HtmlUIComputedPane::_rebuild() {
	rebuilding = true;
	tree->clear();
	TreeItem *root = tree->create_item();
	// A filter that matches a declaration's selector opens nothing by itself: it narrows the properties by name and value, as in Chrome.
	HtmlUI::ComputedModel::Options options;
	options.show_all = show_all->is_pressed();
	options.group = group->is_pressed();
	options.sort = HtmlUI::ComputedModel::Sort(sort->get_selected_id());
	rows = HtmlUI::ComputedModel::build_rows(computed, defaults, sections, filter->get_text(), options);
	const Color dim = tree->get_theme_color(SceneStringName(font_color), SNAME("Tree")) * Color(1, 1, 1, 0.55);
	TreeItem *heading = nullptr;
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		const String property = row["property"];
		TreeItem *parent = root;
		const String category = row.get("group", String());
		if (!category.is_empty()) {
			if (!heading || String(heading->get_metadata(0)) != "#group:" + category) {
				heading = tree->create_item(root);
				heading->set_text(COLUMN_NAME, category);
				heading->set_metadata(0, "#group:" + category);
				heading->set_custom_color(COLUMN_NAME, dim);
				heading->set_selectable(COLUMN_NAME, false);
				heading->set_selectable(COLUMN_VALUE, false);
				heading->set_selectable(COLUMN_WHERE, false);
				heading->set_collapsed(collapsed_groups.has(category));
			}
			parent = heading;
		}
		TreeItem *item = tree->create_item(parent);
		item->set_text(COLUMN_NAME, property);
		item->set_text(COLUMN_VALUE, row["value"]);
		item->set_metadata(0, property);
		if (bool(row["is_default"])) {
			item->set_custom_color(COLUMN_NAME, dim);
			item->set_custom_color(COLUMN_VALUE, dim);
		}
		const Array traces = row["traces"];
		for (int t = 0; t < traces.size(); t++) {
			const Dictionary trace = traces[t];
			TreeItem *child = tree->create_item(item);
			if (bool(trace.get("overridden", false))) {
				// A custom cell calls the draw callback (the strike) before it draws its text; the mode is set first, as it clears the text.
				for (int column : { COLUMN_NAME, COLUMN_VALUE, COLUMN_WHERE }) {
					child->set_cell_mode(column, TreeItem::CELL_MODE_CUSTOM);
					child->set_custom_draw_callback(column, callable_mp(this, &HtmlUIComputedPane::_draw_strike).bind(column));
				}
			}
			String where = trace.get("location", String());
			String name = trace.get("selector", String());
			if (bool(trace.get("inherited", false))) {
				name += " (inherited from " + String(trace.get("from", String())) + ")";
			}
			child->set_text(COLUMN_NAME, name);
			child->set_text(COLUMN_VALUE, declared_text(property, trace));
			child->set_text(COLUMN_WHERE, where);
			child->set_metadata(0, trace);
			child->set_tooltip_text(COLUMN_WHERE, String(trace.get("file", String())));
			if (bool(trace.get("overridden", false))) {
				child->set_custom_color(COLUMN_NAME, dim);
				child->set_custom_color(COLUMN_VALUE, dim);
				child->set_custom_color(COLUMN_WHERE, dim);
				child->set_tooltip_text(COLUMN_NAME, TTR("Overridden by a declaration that wins over this one."));
			}
		}
		item->set_collapsed(!expanded.has(property));
	}
	rebuilding = false;
}

void HtmlUIComputedPane::_item_activated() {
	TreeItem *item = tree->get_selected();
	if (!item || item->get_metadata(0).get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary trace = item->get_metadata(0);
	emit_signal(SNAME("rule_requested"), trace.get("rule_key", String()), trace.get("file", String()), trace.get("line", 0));
}

// ---- Tests ----

Vector<String> HtmlUIComputedPane::describe_rows() const {
	Vector<String> out;
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		const String property = row["property"];
		const String category = row.get("group", String());
		if (!category.is_empty() && (i == 0 || String(Dictionary(rows[i - 1]).get("group", String())) != category)) {
			out.push_back("== " + category + " ==");
		}
		out.push_back(vformat("%s: %s%s", property, String(row["value"]), bool(row["is_default"]) ? " default" : ""));
		if (!expanded.has(property)) {
			continue;
		}
		const Array traces = row["traces"];
		for (int t = 0; t < traces.size(); t++) {
			const Dictionary trace = traces[t];
			String flags;
			if (bool(trace.get("overridden", false))) {
				flags += " struck";
			}
			if (bool(trace.get("inherited", false))) {
				flags += " inherited from " + String(trace.get("from", String()));
			}
			out.push_back(vformat("    %s | %s | %s |%s", String(trace.get("selector", String())), String(trace.get("location", String())), declared_text(property, trace), flags));
		}
	}
	return out;
}

void HtmlUIComputedPane::test_set_filter(const String &p_text) {
	filter->set_text(p_text);
	_filter_changed(p_text);
}

void HtmlUIComputedPane::test_set_show_all(bool p_on) {
	show_all->set_pressed_no_signal(p_on);
	_show_all_toggled(p_on);
}

void HtmlUIComputedPane::test_set_group(bool p_on) {
	group->set_pressed_no_signal(p_on);
	_group_toggled(p_on);
}

void HtmlUIComputedPane::test_set_sort(HtmlUI::ComputedModel::Sort p_sort) {
	sort->select(sort->get_item_index(p_sort));
	_sort_selected(sort->get_selected());
}

bool HtmlUIComputedPane::test_is_struck(const String &p_property, int p_index) const {
	TreeItem *item = _find_property_item(p_property);
	TreeItem *child = item ? item->get_child(p_index) : nullptr;
	return child && child->get_custom_draw_callback(COLUMN_NAME).is_valid();
}

bool HtmlUIComputedPane::test_expand(const String &p_property, bool p_open) {
	for (int i = 0; i < rows.size(); i++) {
		if (String(Dictionary(rows[i])["property"]) == p_property) {
			if (p_open) {
				expanded.insert(p_property);
			} else {
				expanded.erase(p_property);
			}
			_rebuild();
			return true;
		}
	}
	return false;
}

bool HtmlUIComputedPane::test_activate(const String &p_property, int p_index) {
	TreeItem *item = _find_property_item(p_property);
	TreeItem *child = item ? item->get_child(p_index) : nullptr;
	if (!child) {
		return false;
	}
	child->select(COLUMN_NAME);
	_item_activated();
	return true;
}
