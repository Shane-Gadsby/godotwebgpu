/**************************************************************************/
/*  html_ui_element_inspector.cpp                                         */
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

#ifdef TOOLS_ENABLED

#include "html_ui_element_inspector.h"

#include "../style/stylesheet_variables.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/scene_string_names.h"

using namespace HtmlUI;

typedef HtmlUIElementProperties Props;

// What the Text, Box, Layout and Look groups hold, in the order the Inspector shows them. A beginner's words on the left; the CSS property
// on the right. A value that the style attribute does not say is the one the page computed, so the row shows what the element looks like now
// and a change writes only the one declaration.
static const Props::StyleSpec STYLE_SPECS[] = {
	// Text.
	{ "text/color", "Text Color", "color", "color", Props::KIND_COLOR, "" },
	{ "text/font_size", "Font Size", "font-size", "font-size", Props::KIND_LENGTH, "" },
	{ "text/font_weight", "Weight", "font-weight", "font-weight", Props::KIND_ENUM, "normal,bold,100,200,300,400,500,600,700,800,900" },
	{ "text/font_style", "Style", "font-style", "font-style", Props::KIND_ENUM, "normal,italic" },
	{ "text/align", "Align", "text-align", "text-align", Props::KIND_ENUM, "left,center,right,justify" },
	{ "text/line_height", "Line Height", "line-height", "line-height", Props::KIND_LENGTH, "" },
	{ "text/font_family", "Font", "font-family", "font-family", Props::KIND_TEXT, "" },
	// Box.
	{ "box/width", "Width", "width", "width", Props::KIND_LENGTH, "" },
	{ "box/height", "Height", "height", "height", Props::KIND_LENGTH, "" },
	{ "box/padding_top", "Padding Top", "padding-top", "padding-top", Props::KIND_LENGTH, "" },
	{ "box/padding_right", "Padding Right", "padding-right", "padding-right", Props::KIND_LENGTH, "" },
	{ "box/padding_bottom", "Padding Bottom", "padding-bottom", "padding-bottom", Props::KIND_LENGTH, "" },
	{ "box/padding_left", "Padding Left", "padding-left", "padding-left", Props::KIND_LENGTH, "" },
	{ "box/margin_top", "Margin Top", "margin-top", "margin-top", Props::KIND_LENGTH, "" },
	{ "box/margin_right", "Margin Right", "margin-right", "margin-right", Props::KIND_LENGTH, "" },
	{ "box/margin_bottom", "Margin Bottom", "margin-bottom", "margin-bottom", Props::KIND_LENGTH, "" },
	{ "box/margin_left", "Margin Left", "margin-left", "margin-left", Props::KIND_LENGTH, "" },
	// Layout.
	{ "layout/display", "Display", "display", "display", Props::KIND_ENUM, "block,inline,inline-block,flex,inline-flex,grid,none" },
	{ "layout/position", "Position", "position", "position", Props::KIND_ENUM, "static,relative,absolute,fixed,sticky" },
	{ "layout/direction", "Direction", "flex-direction", "flex-direction", Props::KIND_ENUM, "row,column,row-reverse,column-reverse" },
	{ "layout/justify", "Justify Content", "justify-content", "justify-content", Props::KIND_ENUM, "flex-start,center,flex-end,space-between,space-around,space-evenly" },
	{ "layout/align_items", "Align Items", "align-items", "align-items", Props::KIND_ENUM, "stretch,flex-start,center,flex-end,baseline" },
	{ "layout/wrap", "Wrap", "flex-wrap", "flex-wrap", Props::KIND_ENUM, "nowrap,wrap,wrap-reverse" },
	{ "layout/gap", "Gap", "row-gap", "gap", Props::KIND_LENGTH, "" },
	{ "layout/overflow", "Overflow", "overflow-x", "overflow", Props::KIND_ENUM, "visible,hidden,scroll,auto" },
	// Look.
	{ "look/background_color", "Background", "background-color", "background-color", Props::KIND_COLOR, "" },
	{ "look/opacity", "Opacity", "opacity", "opacity", Props::KIND_NUMBER, "0,1,0.01" },
	{ "look/border_width", "Border Width", "border-top-width", "border-width", Props::KIND_LENGTH, "" },
	{ "look/border_style", "Border Style", "border-top-style", "border-style", Props::KIND_ENUM, "none,solid,dashed,dotted,double" },
	{ "look/border_color", "Border Color", "border-top-color", "border-color", Props::KIND_COLOR, "" },
	{ "look/border_radius", "Corner Radius", "border-top-left-radius", "border-radius", Props::KIND_LENGTH, "" },
	{ "look/box_shadow", "Shadow", "box-shadow", "box-shadow", Props::KIND_TEXT, "" },
};
static const int STYLE_SPEC_COUNT = sizeof(STYLE_SPECS) / sizeof(STYLE_SPECS[0]);

static const char *const RAW = "raw_attributes/";

// ---- The object ----

const Props::StyleSpec *Props::style_specs(int &r_count) {
	r_count = STYLE_SPEC_COUNT;
	return STYLE_SPECS;
}

const Props::StyleSpec *Props::_find_style(const String &p_path) {
	for (int i = 0; i < STYLE_SPEC_COUNT; i++) {
		if (p_path == STYLE_SPECS[i].path) {
			return &STYLE_SPECS[i];
		}
	}
	return nullptr;
}

bool Props::has_element() const {
	return host && host->element_node() >= 0;
}

static const char *COMPONENT = "component/";

// What a variable of the type holds before anything is set (0, false, "", a zero vector...).
static Variant _default_of(Variant::Type p_type) {
	Variant out;
	Callable::CallError ce;
	Variant::construct(p_type, out, nullptr, 0, ce);
	return out;
}

const Vector<ComponentExport> &Props::_get_exports() const {
	if (!exports_valid) {
		exports = host ? host->element_component_exports() : Vector<ComponentExport>();
		exports_valid = true;
	}
	return exports;
}

// The exported variable a property path stands for, when its text can be an attribute (an Object or a Callable cannot).
const ComponentExport *Props::_find_export(const String &p_path) const {
	if (!p_path.begins_with(COMPONENT)) {
		return nullptr;
	}
	const String name = p_path.substr(String(COMPONENT).length());
	for (const ComponentExport &e : _get_exports()) {
		if (String(e.name) == name && ComponentProps::is_text_type(e)) {
			return &e;
		}
	}
	return nullptr;
}

// The attribute as the page spells it (`max_hp` or `max-hp`), the kebab-case name when the page does not have it yet.
String Props::_export_attribute(const ComponentExport &p_export) const {
	for (const String &name : host->element_attribute_names()) {
		if (ComponentProps::normalise_attribute(name) == p_export.attribute) {
			return name;
		}
	}
	return p_export.attribute;
}

String Props::_style_value(const StyleSpec &p_spec) const {
	bool is_set = false;
	const String inline_value = host->element_style_inline(p_spec.write, is_set);
	if (is_set) {
		return inline_value;
	}
	if (!computed_valid) {
		computed = host->element_computed_styles();
		computed_valid = true;
	}
	const String value = computed.get(p_spec.read, String());
	if (p_spec.kind == KIND_COLOR && !value.is_empty()) {
		Color color;
		if (StylesheetVariables::parse_color_text(value, color)) {
			return StylesheetVariables::color_to_css(color);
		}
	}
	return value;
}

bool Props::_get(const StringName &p_name, Variant &r_ret) const {
	if (!has_element()) {
		return false;
	}
	const String n = p_name;
	if (n == "element/id" || n == "element/class") {
		r_ret = host->element_attribute(n.substr(8));
		return true;
	}
	if (n == "text/content") {
		String text;
		if (host->element_own_text(text)) {
			r_ret = text;
			return true;
		}
		return false;
	}
	if (n.begins_with(RAW)) {
		const String attribute = n.substr(String(RAW).length());
		r_ret = attribute == "_add" ? String() : host->element_attribute(attribute);
		return true;
	}
	if (const ComponentExport *ex = _find_export(n)) {
		// The attribute's text in the variable's type; the script's default while the page does not say.
		const String attribute = _export_attribute(*ex);
		if (host->element_attribute_names().has(attribute)) {
			Variant value;
			String what, fix;
			if (ComponentProps::from_text(*ex, host->element_attribute(attribute), value, what, fix)) {
				r_ret = value;
				return true;
			}
		}
		r_ret = ex->has_default ? ex->default_value : _default_of(ex->is_variant ? Variant::STRING : ex->type);
		return true;
	}
	if (const StyleSpec *spec = _find_style(n)) {
		r_ret = _style_value(*spec);
		return true;
	}
	return false;
}

bool Props::_set(const StringName &p_name, const Variant &p_value) {
	if (!has_element()) {
		return false;
	}
	const String n = p_name;
	const String value = p_value;
	if (n == "element/id") {
		const String v = value.strip_edges();
		if (v.is_empty()) {
			host->element_remove_attribute("id", TTR("Remove id"));
		} else {
			host->element_set_attribute("id", v, TTR("Set id"));
		}
		return true;
	}
	if (n == "element/class") {
		const String v = value.strip_edges().replace("\t", " ").replace("\n", " ");
		Vector<String> parts = v.split(" ", false);
		const String joined = String(" ").join(parts);
		if (joined.is_empty()) {
			host->element_remove_attribute("class", TTR("Remove classes"));
		} else {
			host->element_set_attribute("class", joined, TTR("Set classes"));
		}
		return true;
	}
	if (n == "text/content") {
		host->element_set_text(value, TTR("Set element text"));
		return true;
	}
	if (n.begins_with(RAW)) {
		const String attribute = n.substr(String(RAW).length());
		if (attribute == "style" && value.strip_edges().is_empty()) {
			if (host->element_attribute_names().has("style")) {
				host->element_remove_attribute(attribute, vformat(TTR("Remove attribute %s"), attribute));
			}
		} else if (attribute != "_add") {
			host->element_set_attribute(attribute, value, vformat(TTR("Set attribute %s"), attribute));
		}
		return true;
	}
	if (const ComponentExport *ex = _find_export(n)) {
		const String attribute = _export_attribute(*ex);
		const bool present = host->element_attribute_names().has(attribute);
		// The script's default is what no attribute says: setting it takes the attribute out of the page.
		const bool is_default = ex->has_default && ex->default_value.get_type() == p_value.get_type() && ex->default_value == p_value;
		if (is_default) {
			if (present) {
				host->element_remove_attribute(attribute, vformat(TTR("Remove attribute %s"), attribute));
			}
		} else {
			host->element_set_attribute(attribute, ComponentProps::to_text(*ex, p_value), vformat(TTR("Set attribute %s"), attribute));
		}
		return true;
	}
	if (const StyleSpec *spec = _find_style(n)) {
		host->element_set_style(spec->write, value.strip_edges(), vformat(TTR("Set %s"), TTR(spec->label)));
		return true;
	}
	return false;
}

void Props::_get_property_list(List<PropertyInfo> *p_list) const {
	if (!has_element()) {
		return;
	}
	const uint32_t usage = PROPERTY_USAGE_EDITOR;
	p_list->push_back(PropertyInfo(Variant::STRING, "element/id", PROPERTY_HINT_NONE, vformat("html:%d", KIND_TEXT), usage));
	p_list->push_back(PropertyInfo(Variant::STRING, "element/class", PROPERTY_HINT_NONE, vformat("html:%d", KIND_TEXT), usage));
	// A component's exported variables, as the Inspector shows a node's exports: each in its own type, with its enum or range.
	for (const ComponentExport &e : _get_exports()) {
		if (ComponentProps::is_text_type(e)) {
			const Variant::Type type = e.is_variant ? Variant::STRING : e.type;
			p_list->push_back(PropertyInfo(type, String(COMPONENT) + String(e.name), e.is_variant ? PROPERTY_HINT_NONE : e.hint, e.is_variant ? String() : e.hint_string, usage));
		}
	}
	String text;
	const bool has_text = host->element_own_text(text);
	for (int i = 0; i < STYLE_SPEC_COUNT; i++) {
		const StyleSpec &s = STYLE_SPECS[i];
		if (i == 0 && has_text) {
			p_list->push_back(PropertyInfo(Variant::STRING, "text/content", PROPERTY_HINT_NONE, vformat("html:%d", KIND_TEXT), usage));
		}
		p_list->push_back(PropertyInfo(Variant::STRING, s.path, PROPERTY_HINT_NONE, vformat("html:%d", s.kind), usage));
	}
	// The style attribute is always the first raw row, there or not, so writing the first style declaration does not change the rows
	// (the Inspector would build them again under the hand that is editing one).
	p_list->push_back(PropertyInfo(Variant::STRING, String(RAW) + "style", PROPERTY_HINT_NONE, vformat("html:%d", KIND_ATTRIBUTE), usage));
	const PackedStringArray names = host->element_attribute_names();
	for (const String &name : names) {
		if (name == "id" || name == "class" || name == "style") {
			continue;
		}
		p_list->push_back(PropertyInfo(Variant::STRING, String(RAW) + name, PROPERTY_HINT_NONE, vformat("html:%d", KIND_ATTRIBUTE), usage));
	}
	p_list->push_back(PropertyInfo(Variant::STRING, String(RAW) + "_add", PROPERTY_HINT_NONE, vformat("html:%d", KIND_ADD_ATTRIBUTE), usage));
}

bool Props::_property_can_revert(const StringName &p_name) const {
	if (!has_element()) {
		return false;
	}
	if (const ComponentExport *ex = _find_export(p_name)) {
		return host->element_attribute_names().has(_export_attribute(*ex));
	}
	const StyleSpec *spec = _find_style(p_name);
	if (!spec) {
		return false;
	}
	bool is_set = false;
	(void)host->element_style_inline(spec->write, is_set);
	return is_set;
}

bool Props::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (const ComponentExport *ex = _find_export(p_name)) {
		r_property = ex->has_default ? ex->default_value : _default_of(ex->is_variant ? Variant::STRING : ex->type);
		return true; // Setting the default takes the attribute out.
	}
	if (!_find_style(p_name)) {
		return false;
	}
	r_property = String(); // An empty value takes the declaration out of the style attribute.
	return true;
}

String Props::_get_editor_name() const {
	return host && host->element_node() >= 0 ? host->element_label() : String("Element");
}

bool Props::get_kind_of(const String &p_path, Kind &r_kind, String &r_options) const {
	r_options = String();
	if (p_path == "element/id" || p_path == "element/class" || p_path == "text/content") {
		r_kind = KIND_TEXT;
		return true;
	}
	if (p_path.begins_with(RAW)) {
		r_kind = p_path == String(RAW) + "_add" ? KIND_ADD_ATTRIBUTE : KIND_ATTRIBUTE;
		return true;
	}
	if (const StyleSpec *spec = _find_style(p_path)) {
		r_kind = spec->kind;
		r_options = spec->options;
		return true;
	}
	return false;
}

String Props::get_label_of(const String &p_path) const {
	if (p_path == "element/id") {
		return TTR("Id");
	}
	if (p_path == "element/class") {
		return TTR("Classes");
	}
	if (p_path == "text/content") {
		return TTR("Text");
	}
	if (p_path == String(RAW) + "_add") {
		return TTR("Add Attribute");
	}
	if (p_path.begins_with(RAW)) {
		return p_path.substr(String(RAW).length()); // The attribute as it is written in the page.
	}
	if (const StyleSpec *spec = _find_style(p_path)) {
		return TTR(spec->label);
	}
	return String();
}

PackedStringArray Props::get_property_paths() const {
	PackedStringArray out;
	List<PropertyInfo> list;
	_get_property_list(&list);
	for (const PropertyInfo &p : list) {
		if (!(p.usage & PROPERTY_USAGE_CATEGORY)) {
			out.push_back(p.name);
		}
	}
	return out;
}

void Props::refresh() {
	computed_valid = false;
	exports_valid = false;
	String sig;
	if (has_element()) {
		sig = vformat("%d|", host->element_node());
		String text;
		sig += host->element_own_text(text) ? "t|" : "-|";
		for (const String &name : host->element_attribute_names()) {
			if (name != "style") {
				sig += name + ",";
			}
		}
		for (const ComponentExport &e : _get_exports()) {
			sig += "|" + String(e.name) + ":" + itos(e.type);
		}
	}
	if (sig != signature) {
		signature = sig;
		notify_property_list_changed(); // The rows themselves changed: the Inspector builds them again.
	}
}

void Props::add_attribute(const String &p_name, const String &p_value) {
	const String name = p_name.strip_edges().to_lower();
	if (!has_element() || name.is_empty()) {
		return;
	}
	host->element_set_attribute(name, p_value, vformat(TTR("Add attribute %s"), name));
}

void Props::remove_attribute(const String &p_name) {
	if (!has_element()) {
		return;
	}
	host->element_remove_attribute(p_name, vformat(TTR("Remove attribute %s"), p_name));
}

void Props::open_section(const String &p_section, bool p_open) {
	editor_set_section_unfold(p_section, p_open);
	notify_property_list_changed();
}

void Props::register_editor(const String &p_path, Object *p_editor) {
	editors[p_path] = p_editor->get_instance_id();
}

void Props::focus_property(const String &p_path) {
	pending_focus = p_path;
	if (editors.has(p_path)) {
		Object *editor = ObjectDB::get_instance(editors[p_path]);
		if (editor && Object::cast_to<Control>(editor)->is_inside_tree()) {
			editor->call("focus_field");
			pending_focus = String();
		}
	}
}

bool Props::take_pending_focus(const String &p_path) {
	if (pending_focus == p_path) {
		pending_focus = String();
		return true;
	}
	return false;
}

void Props::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_dont_undo_redo"), &Props::_dont_undo_redo);
	ClassDB::bind_method(D_METHOD("_get_editor_name"), &Props::_get_editor_name);
	ClassDB::bind_method(D_METHOD("_hide_script_from_inspector"), &Props::_hide_script_from_inspector);
	ClassDB::bind_method(D_METHOD("_hide_metadata_from_inspector"), &Props::_hide_metadata_from_inspector);
	ClassDB::bind_method(D_METHOD("open_section", "section", "open"), &Props::open_section);
}

HtmlUIElementProperties::HtmlUIElementProperties() {
	// The groups a beginner needs are open; the raw attributes are one fold away.
	editor_set_section_unfold("element", true, true);
	editor_set_section_unfold("text", true, true);
	editor_set_section_unfold("box", true, true);
	editor_set_section_unfold("layout", true, true);
	editor_set_section_unfold("look", true, true);
}

// ---- The editors ----

static String _number_text(double p_value) {
	String s = String::num(p_value, 4);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

// "12px", "50%", "1.5em": the number and the unit of a length written with one of the units the dropdown has.
static const char *const LENGTH_UNITS[] = { "px", "%", "em", "rem", "vw", "vh" };
static const int LENGTH_UNIT_COUNT = 6;

static bool _parse_length(const String &p_text, double &r_number, int &r_unit) {
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return false;
	}
	if (text == "0") {
		r_number = 0;
		r_unit = 0;
		return true;
	}
	for (int u = 0; u < LENGTH_UNIT_COUNT; u++) {
		const String unit = LENGTH_UNITS[u];
		if (text.ends_with(unit)) {
			const String number = text.substr(0, text.length() - unit.length());
			if (number.is_valid_float()) {
				r_number = number.to_float();
				r_unit = u;
				return true;
			}
		}
	}
	return false;
}

class HtmlUIPropertyEditor : public EditorProperty {
	GDCLASS(HtmlUIPropertyEditor, EditorProperty);

	Props::Kind kind;
	String options;
	bool updating = false;
	bool grabbing = false;
	bool picker_changed = false;
	Color picker_start;

	LineEdit *line = nullptr; // The text, the CSS text of a colour, a raw value, or a length that is not a number and a unit.
	LineEdit *name_line = nullptr; // Add attribute: the name.
	EditorSpinSlider *number = nullptr;
	OptionButton *dropdown = nullptr; // The unit of a length, or the words of an enum.
	ColorPickerButton *picker = nullptr;
	Button *button = nullptr; // Remove or Add.

	int custom_item = -1; // The dropdown's "custom" entry of a length.
	int auto_item = -1;

	String _current() const {
		return get_edited_property_value();
	}

	// One write: nothing when the field says what the page already has.
	void _commit(const String &p_text) {
		if (updating) {
			return;
		}
		if (p_text == _current()) {
			return;
		}
		emit_changed(get_edited_property(), p_text);
	}

	void _line_submitted(const String &p_text) {
		_commit(p_text);
	}

	void _line_left() {
		if (line) {
			_commit(line->get_text());
		}
	}

	// ---- Length ----
	void _length_number_changed(double) {
		if (!updating && !grabbing) {
			_commit_length();
		}
	}
	void _length_grabbed() { grabbing = true; }
	void _length_ungrabbed() {
		grabbing = false;
		_commit_length();
	}
	void _commit_length() {
		const int unit = dropdown->get_selected();
		if (unit < 0 || unit >= LENGTH_UNIT_COUNT) {
			return;
		}
		_commit(_number_text(number->get_value()) + LENGTH_UNITS[unit]);
	}
	void _length_unit_selected(int p_index) {
		if (updating) {
			return;
		}
		if (p_index == auto_item) {
			_commit("auto");
			return;
		}
		if (p_index == custom_item) {
			// Anything else CSS allows (calc(), var(), two values): the text itself.
			line->set_text(_current());
			line->show();
			number->hide();
			line->grab_focus();
			return;
		}
		line->hide();
		number->show();
		step_for_unit(p_index);
		_commit_length();
	}
	void step_for_unit(int p_unit) {
		const bool fine = p_unit == 2 || p_unit == 3;
		number->set_step(fine ? 0.01 : 0.1);
	}

	// ---- Enum ----
	void _enum_selected(int p_index) {
		_commit(dropdown->get_item_text(p_index));
	}

	// ---- Number ----
	void _number_changed(double) {
		if (!updating && !grabbing) {
			_commit(_number_text(number->get_value()));
		}
	}
	void _number_ungrabbed() {
		grabbing = false;
		_commit(_number_text(number->get_value()));
	}

	// ---- Colour ----
	void _picker_changed(const Color &p_color) {
		if (updating) {
			return;
		}
		picker_changed = true;
		updating = true;
		line->set_text(StylesheetVariables::color_to_css(p_color));
		updating = false;
	}
	void _picker_opening() {
		if (EditorNode::get_singleton()) {
			EditorNode::get_singleton()->setup_color_picker(picker->get_picker());
		}
		picker_changed = false;
		picker_start = picker->get_pick_color();
	}
	void _picker_closed() {
		if (picker_changed && !picker->get_pick_color().is_equal_approx(picker_start)) {
			_commit(StylesheetVariables::color_to_css(picker->get_pick_color()));
		}
		picker_changed = false;
	}
	void _picker_created() {
		picker->get_popup()->connect("about_to_popup", callable_mp(this, &HtmlUIPropertyEditor::_picker_opening));
		picker->connect("popup_closed", callable_mp(this, &HtmlUIPropertyEditor::_picker_closed), CONNECT_DEFERRED);
	}

	// ---- Attributes ----
	void _remove_pressed() {
		if (Props *props = Object::cast_to<Props>(get_edited_object())) {
			props->remove_attribute(String(get_edited_property()).substr(String(RAW).length()));
		}
	}
	void _add_pressed() {
		Props *props = Object::cast_to<Props>(get_edited_object());
		if (!props) {
			return;
		}
		const String name = name_line->get_text();
		if (name.strip_edges().is_empty()) {
			name_line->grab_focus();
			return;
		}
		const String value = line->get_text();
		name_line->clear();
		line->clear();
		props->add_attribute(name, value);
	}
	void _add_name_submitted(const String &) {
		line->grab_focus();
	}

	void _update_icons() {
		if (button && kind == Props::KIND_ATTRIBUTE) {
			button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		}
	}

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("focus_field"), &HtmlUIPropertyEditor::focus_field);
	}

	void _notification(int p_what) {
		if (p_what == NOTIFICATION_THEME_CHANGED || p_what == NOTIFICATION_ENTER_TREE) {
			_update_icons();
		}
	}

public:
	// Puts the caret in the field (Add Class...): for text, at the end after a space.
	void focus_field() {
		if (!line || !line->is_visible_in_tree()) {
			return;
		}
		if (kind == Props::KIND_TEXT) {
			const String text = line->get_text();
			if (!text.is_empty() && !text.ends_with(" ")) {
				line->set_text(text + " ");
			}
			line->grab_focus();
			line->set_caret_column(line->get_text().length());
		} else {
			line->grab_focus();
		}
	}

	virtual void update_property() override {
		const String value = kind == Props::KIND_ADD_ATTRIBUTE ? String() : _current();
		updating = true;
		switch (kind) {
			case Props::KIND_TEXT:
			case Props::KIND_ATTRIBUTE: {
				if (line->get_text() != value) {
					const int caret = line->get_caret_column();
					line->set_text(value);
					line->set_caret_column(caret);
				}
				line->set_tooltip_text(value);
			} break;
			case Props::KIND_LENGTH: {
				double n = 0;
				int unit = 0;
				// With no number beside it the dropdown takes the row.
				dropdown->set_h_size_flags(value == "auto" ? SIZE_EXPAND_FILL : SIZE_FILL);
				if (_parse_length(value, n, unit)) {
					line->hide();
					number->show();
					step_for_unit(unit);
					number->set_value_no_signal(n);
					dropdown->select(unit);
				} else if (value == "auto") {
					line->hide();
					number->hide();
					dropdown->select(auto_item);
				} else {
					number->hide();
					line->show();
					if (line->get_text() != value) {
						line->set_text(value);
					}
					dropdown->select(custom_item);
				}
			} break;
			case Props::KIND_COLOR: {
				if (line->get_text() != value) {
					line->set_text(value);
				}
				Color c;
				if (StylesheetVariables::parse_color_text(value, c)) {
					picker->set_pick_color(c);
				} else {
					picker->set_pick_color(Color(0, 0, 0, 0));
				}
			} break;
			case Props::KIND_ENUM: {
				int found = -1;
				for (int i = 0; i < dropdown->get_item_count(); i++) {
					if (dropdown->get_item_text(i) == value) {
						found = i;
					}
				}
				if (found < 0 && !value.is_empty()) {
					// A word the list does not have (inline-grid, revert): it is shown, so it is not lost.
					dropdown->add_item(value);
					found = dropdown->get_item_count() - 1;
				}
				dropdown->select(found);
			} break;
			case Props::KIND_NUMBER: {
				number->set_value_no_signal(value.is_empty() ? 1.0 : value.to_float());
			} break;
			case Props::KIND_ADD_ATTRIBUTE: {
			} break;
		}
		updating = false;
	}

	HtmlUIPropertyEditor(Props::Kind p_kind, const String &p_options) :
			kind(p_kind), options(p_options) {
		HBoxContainer *box = memnew(HBoxContainer);
		add_child(box);
		switch (kind) {
			case Props::KIND_TEXT:
			case Props::KIND_ATTRIBUTE: {
				line = memnew(LineEdit);
				line->set_h_size_flags(SIZE_EXPAND_FILL);
				box->add_child(line);
				add_focusable(line);
				line->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlUIPropertyEditor::_line_submitted));
				line->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIPropertyEditor::_line_left));
				if (kind == Props::KIND_ATTRIBUTE) {
					button = memnew(Button);
					button->set_flat(true);
					button->set_tooltip_text(TTR("Remove attribute"));
					box->add_child(button);
					button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIPropertyEditor::_remove_pressed));
				}
			} break;
			case Props::KIND_LENGTH: {
				number = memnew(EditorSpinSlider);
				number->set_h_size_flags(SIZE_EXPAND_FILL);
				number->set_min(-100000);
				number->set_max(100000);
				number->set_step(0.1);
				number->set_allow_greater(true);
				number->set_allow_lesser(true);
				number->set_flat(true);
				box->add_child(number);
				add_focusable(number);
				number->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIPropertyEditor::_length_number_changed));
				number->connect("grabbed", callable_mp(this, &HtmlUIPropertyEditor::_length_grabbed));
				number->connect("ungrabbed", callable_mp(this, &HtmlUIPropertyEditor::_length_ungrabbed));
				line = memnew(LineEdit);
				line->set_h_size_flags(SIZE_EXPAND_FILL);
				line->hide();
				box->add_child(line);
				add_focusable(line);
				line->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlUIPropertyEditor::_line_submitted));
				line->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIPropertyEditor::_line_left));
				dropdown = memnew(OptionButton);
				dropdown->set_fit_to_longest_item(false);
				for (int i = 0; i < LENGTH_UNIT_COUNT; i++) {
					dropdown->add_item(LENGTH_UNITS[i]);
				}
				auto_item = dropdown->get_item_count();
				dropdown->add_item("auto");
				custom_item = dropdown->get_item_count();
				dropdown->add_item(TTR("other"));
				box->add_child(dropdown);
				add_focusable(dropdown);
				dropdown->connect("item_selected", callable_mp(this, &HtmlUIPropertyEditor::_length_unit_selected));
			} break;
			case Props::KIND_COLOR: {
				picker = memnew(ColorPickerButton);
				picker->set_flat(true);
				picker->set_edit_alpha(true);
				picker->set_custom_minimum_size(Size2(32 * EDSCALE, 0));
				picker->set_tooltip_text(TTR("Pick a color"));
				box->add_child(picker);
				add_focusable(picker);
				picker->connect("color_changed", callable_mp(this, &HtmlUIPropertyEditor::_picker_changed));
				picker->connect("picker_created", callable_mp(this, &HtmlUIPropertyEditor::_picker_created), CONNECT_ONE_SHOT);
				line = memnew(LineEdit);
				line->set_h_size_flags(SIZE_EXPAND_FILL);
				line->set_placeholder("#rrggbb, red, var(--name)");
				box->add_child(line);
				add_focusable(line);
				line->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlUIPropertyEditor::_line_submitted));
				line->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIPropertyEditor::_line_left));
			} break;
			case Props::KIND_ENUM: {
				dropdown = memnew(OptionButton);
				dropdown->set_h_size_flags(SIZE_EXPAND_FILL);
				dropdown->set_clip_text(true);
				dropdown->set_fit_to_longest_item(false);
				for (const String &word : options.split(",", false)) {
					dropdown->add_item(word);
				}
				box->add_child(dropdown);
				add_focusable(dropdown);
				dropdown->connect("item_selected", callable_mp(this, &HtmlUIPropertyEditor::_enum_selected));
			} break;
			case Props::KIND_NUMBER: {
				const Vector<String> range = options.split(",");
				number = memnew(EditorSpinSlider);
				number->set_h_size_flags(SIZE_EXPAND_FILL);
				number->set_min(range.size() > 0 ? range[0].to_float() : 0);
				number->set_max(range.size() > 1 ? range[1].to_float() : 1);
				number->set_step(range.size() > 2 ? range[2].to_float() : 0.01);
				number->set_flat(true);
				box->add_child(number);
				add_focusable(number);
				number->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIPropertyEditor::_number_changed));
				number->connect("grabbed", callable_mp(this, &HtmlUIPropertyEditor::_length_grabbed));
				number->connect("ungrabbed", callable_mp(this, &HtmlUIPropertyEditor::_number_ungrabbed));
			} break;
			case Props::KIND_ADD_ATTRIBUTE: {
				name_line = memnew(LineEdit);
				name_line->set_h_size_flags(SIZE_EXPAND_FILL);
				name_line->set_stretch_ratio(0.8);
				name_line->set_placeholder(TTR("name"));
				box->add_child(name_line);
				add_focusable(name_line);
				name_line->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlUIPropertyEditor::_add_name_submitted));
				line = memnew(LineEdit);
				line->set_h_size_flags(SIZE_EXPAND_FILL);
				line->set_placeholder(TTR("value"));
				box->add_child(line);
				add_focusable(line);
				line->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlUIPropertyEditor::_line_submitted_add));
				button = memnew(Button);
				button->set_text(TTR("Add"));
				box->add_child(button);
				add_focusable(button);
				button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIPropertyEditor::_add_pressed));
			} break;
		}
	}

	void _line_submitted_add(const String &) {
		_add_pressed();
	}
};

// ---- The Inspector plugin ----

bool HtmlUIElementInspectorPlugin::can_handle(Object *p_object) {
	return Object::cast_to<HtmlUIElementProperties>(p_object) != nullptr;
}

bool HtmlUIElementInspectorPlugin::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	Props *props = Object::cast_to<Props>(p_object);
	if (!props || !p_hint_text.begins_with("html:")) {
		return false;
	}
	Props::Kind kind = Props::KIND_TEXT;
	String options;
	if (!props->get_kind_of(p_path, kind, options)) {
		return false;
	}
	HtmlUIPropertyEditor *editor = memnew(HtmlUIPropertyEditor(kind, options));
	add_property_editor(p_path, editor, false, props->get_label_of(p_path));
	props->register_editor(p_path, editor);
	if (props->take_pending_focus(p_path)) {
		callable_mp(editor, &HtmlUIPropertyEditor::focus_field).call_deferred();
	}
	return true;
}

#endif // TOOLS_ENABLED
