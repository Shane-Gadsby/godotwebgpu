/**************************************************************************/
/*  stylesheet_link_editor.cpp                                            */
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

#include "stylesheet_link_editor.h"

#include "../style/css_values.h"
#include "../theme/theme_stylesheet.h"
#include "stylesheet_colors.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "core/variant/typed_array.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/node.h"
#include "scene/resources/style_box_flat.h"

using namespace HtmlUI;

// ---- The list ----

StylesheetLinkPopup::StylesheetLinkPopup() {
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_custom_minimum_size(Size2(380, 320) * EDSCALE);
	add_child(box);

	filter = memnew(LineEdit);
	filter->set_placeholder(TTR("Filter"));
	filter->set_clear_button_enabled(true);
	filter->connect(SceneStringName(text_changed), callable_mp(this, &StylesheetLinkPopup::_rebuild).unbind(1));
	box->add_child(filter);

	tree = memnew(Tree);
	tree->set_columns(2);
	tree->set_hide_root(true);
	tree->set_column_expand_ratio(0, 3);
	tree->set_column_expand_ratio(1, 2);
	tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->connect("item_mouse_selected", callable_mp(this, &StylesheetLinkPopup::_item_clicked));
	tree->connect("item_activated", callable_mp(this, &StylesheetLinkPopup::_item_activated));
	tree->connect("button_clicked", callable_mp(this, &StylesheetLinkPopup::_tree_button));
	box->add_child(tree);

	note = memnew(Label);
	note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	note->hide();
	box->add_child(note);

	HBoxContainer *row = memnew(HBoxContainer);
	box->add_child(row);
	unlink = memnew(Button);
	unlink->set_text(TTR("Unlink"));
	unlink->connect(SceneStringName(pressed), callable_mp(this, &StylesheetLinkPopup::_unlink_pressed));
	row->add_child(unlink);
	open_rule = memnew(Button);
	open_rule->set_text(TTR("Go to Definition"));
	open_rule->connect(SceneStringName(pressed), callable_mp(this, &StylesheetLinkPopup::_open_current));
	row->add_child(open_rule);
}

void StylesheetLinkPopup::_bind_methods() {
	ADD_SIGNAL(MethodInfo("link_picked", PropertyInfo(Variant::STRING, "expression")));
	ADD_SIGNAL(MethodInfo("unlink_requested"));
}

void StylesheetLinkPopup::setup(LinkKind p_kind, const Vector<LinkCandidate> &p_candidates, const String &p_current_expression, const String &p_current_value) {
	kind = p_kind;
	candidates = p_candidates;
	current_expression = p_current_expression;
	current_value_text = p_current_value;
	const bool linked = !current_expression.is_empty();
	unlink->set_visible(linked);
	open_rule->set_visible(linked);
	if (linked) {
		unlink->set_text(vformat(TTR("Unlink (keep %s)"), current_value_text));
		unlink->set_tooltip_text(TTR("Stops following the variable. The property keeps the value it has now and can be edited."));
	}
	filter->set_text(String());
	_rebuild();
}

void StylesheetLinkPopup::focus_filter() {
	filter->grab_focus();
}

void StylesheetLinkPopup::_rebuild() {
	tree->clear();
	TreeItem *root = tree->create_item();
	const String needle = filter->get_text().strip_edges();
	const Ref<Texture2D> open_icon = tree->get_editor_theme_icon(SNAME("ExternalLink"));
	TreeItem *category = nullptr;
	String category_file;
	int shown = 0;
	TreeItem *current = nullptr;
	for (int i = 0; i < candidates.size(); i++) {
		const LinkCandidate &c = candidates[i];
		if (!needle.is_empty() && !c.label.containsn(needle) && !c.value_text.containsn(needle) && !c.detail.containsn(needle)) {
			continue;
		}
		if (!category || category_file != c.file) {
			category = tree->create_item(root);
			category->set_text(0, c.file.begins_with("res://") ? c.file.trim_prefix("res://") : c.file);
			category->set_tooltip_text(0, c.file);
			category->set_selectable(0, false);
			category->set_selectable(1, false);
			category->set_custom_color(0, tree->get_theme_color(SNAME("font_disabled_color"), SNAME("Editor")));
			category_file = c.file;
		}
		TreeItem *item = tree->create_item(category);
		item->set_text(0, c.is_face ? vformat("@font-face  %s", c.label) : c.label);
		String value = c.value_text;
		if (!c.is_face && !c.detail.is_empty() && c.detail.remove_char(' ') != c.value_text.remove_char(' ')) {
			value += "  =  " + c.detail;
		}
		item->set_text(1, value);
		item->set_text_overrun_behavior(1, TextServer::OVERRUN_TRIM_ELLIPSIS);
		item->set_metadata(0, i);
		String tip = vformat("%s\n%s\n%s:%d", c.is_face ? c.name : c.expression, value, c.file, c.line);
		if (!c.selector.is_empty()) {
			tip += "\n" + c.selector;
		}
		if (c.converted) {
			tip += "\n" + TTR("Converted: 1em and 1rem are 16 px, 1pt is 1.333 px; other units as CSS defines them.");
		}
		item->set_tooltip_text(0, tip);
		item->set_tooltip_text(1, tip);
		item->add_button(1, open_icon, 0, false, TTR("Open the file at the rule"));
		if (!current_expression.is_empty() && StylesheetLinks::parse_expression(current_expression).expression == StylesheetLinks::parse_expression(c.expression).expression) {
			item->set_custom_bg_color(0, tree->get_theme_color(SNAME("accent_color"), SNAME("Editor")) * Color(1, 1, 1, 0.25));
			current = item;
		}
		shown++;
	}
	if (current) {
		tree->scroll_to_item(current);
	}
	if (shown == 0) {
		note->set_text(candidates.is_empty() ? vformat(TTR("No variable in the project's style sheets fits a %s field."), StylesheetLinks::kind_name(kind)) : TTR("Nothing matches the filter."));
		note->show();
	} else {
		note->hide();
	}
}

void StylesheetLinkPopup::_pick(TreeItem *p_item) {
	if (!p_item || p_item->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	const int index = p_item->get_metadata(0);
	if (index < 0 || index >= candidates.size()) {
		return;
	}
	hide();
	// Linking rebuilds the inspector row this list belongs to, and so frees the list: not while its own tree is still emitting.
	call_deferred(SNAME("emit_signal"), SNAME("link_picked"), candidates[index].expression);
}

void StylesheetLinkPopup::_item_clicked(const Vector2 &p_position, int p_button) {
	if (p_button == (int)MouseButton::LEFT) {
		_pick(tree->get_selected());
	}
}

void StylesheetLinkPopup::_item_activated() {
	_pick(tree->get_selected());
}

void StylesheetLinkPopup::_tree_button(Object *p_item, int p_column, int p_id, int p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || item->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index >= 0 && index < candidates.size()) {
		_open(candidates[index].file, candidates[index].line, candidates[index].column);
	}
}

void StylesheetLinkPopup::_unlink_pressed() {
	hide();
	call_deferred(SNAME("emit_signal"), SNAME("unlink_requested"));
}

void StylesheetLinkPopup::_open_current() {
	const LinkTarget target = StylesheetLinks::parse_expression(current_expression);
	for (const LinkCandidate &c : candidates) {
		if (StylesheetLinks::parse_expression(c.expression).expression == target.expression) {
			_open(c.file, c.line, c.column);
			return;
		}
	}
	// A variable of another kind than the field takes any more (the value was edited by hand in the sheet): look it up directly.
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (colors && !target.variable.is_empty()) {
		const StylesheetVariable *v = colors->get_index().find_variable(target.variable, String());
		if (v) {
			_open(v->file, v->line, v->column);
		}
	}
}

void StylesheetLinkPopup::_open(const String &p_file, int p_line, int p_column) {
	StylesheetLinkEditor::open_at(p_file, p_line, p_column);
}

// ---- The button ----

// The value of a property or of a component of a vector (`position:x`).
static Variant _value_of(const Object *p_object, const String &p_name) {
	if (!p_name.contains_char(':')) {
		return p_object->get(p_name);
	}
	Vector<StringName> names;
	for (const String &part : p_name.split(":")) {
		names.push_back(part);
	}
	bool valid = false;
	return p_object->get_indexed(names, &valid);
}

static String _value_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return String::num((double)p_value, 3);
		case Variant::COLOR:
			return StylesheetVariables::color_to_css(p_value);
		case Variant::OBJECT: {
			Ref<Font> font = p_value;
			if (font.is_valid()) {
				const SystemFont *system = Object::cast_to<SystemFont>(font.ptr());
				if (system) {
					return String(", ").join(system->get_font_names());
				}
				return font->get_path().get_file();
			}
			return TTR("none");
		}
		default:
			return String(p_value);
	}
}

void StylesheetLinkButton::_bind_methods() {
}

void StylesheetLinkButton::setup(Object *p_object, const PropertyInfo &p_info, LinkKind p_kind, const String &p_expression, bool p_chip, Object *p_owner, const String &p_owner_key) {
	chip = p_chip;
	object_id = p_object->get_instance_id();
	owner_id = p_owner ? p_owner->get_instance_id() : ObjectID();
	owner_key = p_owner_key;
	info = p_info;
	kind = p_kind;
	expression = p_expression;
	set_flat(true);
	set_focus_mode(FOCUS_NONE);
	set_theme_type_variation("FlatButton");
	set_clip_text(true);
	if (chip) {
		set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		set_h_size_flags(SIZE_EXPAND_FILL);
	} else if (info.name.contains_char(':')) {
		// A component's button is a letter (x, y): wide enough to read, and not as tall as the vector's rows.
		set_clip_text(false);
		set_custom_minimum_size(Size2(22 * EDSCALE, 0));
		set_v_size_flags(SIZE_SHRINK_CENTER);
	}
	connect(SceneStringName(pressed), callable_mp(this, &StylesheetLinkButton::_open_popup));
	popup = memnew(StylesheetLinkPopup);
	popup->connect("link_picked", callable_mp(this, &StylesheetLinkButton::_picked));
	popup->connect("unlink_requested", callable_mp(this, &StylesheetLinkButton::_unlinked));
	add_child(popup);
	_update();
}

void StylesheetLinkButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_ENTER_TREE: {
			_update();
		} break;

		case NOTIFICATION_PROCESS: {
			// The linked value moves when the style sheet does: the line under the row and the tooltip follow it.
			Object *object = ObjectDB::get_instance(object_id);
			if (object) {
				const String now = _value_text(_value_of(object, info.name));
				if (now != shown_value) {
					shown_value = now;
					_update();
				}
			}
		} break;
	}
}

void StylesheetLinkButton::_update() {
	if (!popup || updating) {
		return;
	}
	if (Object *current = ObjectDB::get_instance(object_id)) {
		shown_value = _value_text(_value_of(current, info.name));
	}
	updating = true; // Setting a theme override notifies a theme change, which asks for this again.
	// A component of a vector (`position:x`) has a button of its own, named by the component.
	const String component = info.name.contains_char(':') ? info.name.get_slicec(':', info.name.get_slice_count(":") - 1) : String();
	set_button_icon(chip || !component.is_empty() ? Ref<Texture2D>() : get_editor_theme_icon(SNAME("Theme")));
	set_flat(expression.is_empty() || chip);
	set_process(!expression.is_empty());
	Object *object = ObjectDB::get_instance(object_id);
	if (expression.is_empty() || !object) {
		set_text(component);
		set_modulate(Color(1, 1, 1, 0.5));
		remove_theme_color_override(SNAME("font_color"));
		remove_theme_style_override(SNAME("normal"));
		set_tooltip_text(vformat(TTR("Link to a style sheet variable: the property follows it instead of holding a value.\n%d fit."), StylesheetLinkEditor::get_candidates(kind).size()));
		updating = false;
		return;
	}
	const LinkTarget target = StylesheetLinks::parse_expression(expression);
	// A component's line starts with its name: `x: var(--gap)  =  12`.
	set_text(chip ? vformat("%s%s  =  %s", component.is_empty() ? String() : component + ": ", target.expression, _value_text(_value_of(object, info.name))) : component);
	set_modulate(Color(1, 1, 1, 1));
	if (!chip) {
		// A tinted plate behind the icon: the one mark a font's row has, which has no line under it.
		Ref<StyleBoxFlat> plate;
		plate.instantiate();
		plate->set_bg_color(get_theme_color(SNAME("accent_color"), SNAME("Editor")) * Color(1, 1, 1, 0.35));
		plate->set_corner_radius_all(3);
		plate->set_content_margin_all(2);
		add_theme_style_override(SNAME("normal"), plate);
	}
	add_theme_color_override(SNAME("font_color"), get_theme_color(SNAME("accent_color"), SNAME("Editor")));

	String tip = vformat(TTR("Linked to %s"), target.expression);
	Variant value;
	StylesheetLinks::Source source = StylesheetLinks::SOURCE_NONE;
	String why;
	const bool resolved = StylesheetLinks::resolve_value(object, info, expression, value, &source, &why);
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (colors && !target.variable.is_empty()) {
		const StylesheetVariable *v = colors->get_index().find_variable(target.variable, String());
		if (v) {
			tip += vformat("  (%s:%d)", v->file, v->line);
		}
	}
	Color warning = get_theme_color(SNAME("warning_color"), SNAME("Editor"));
	if (!resolved) {
		tip += "\n" + vformat(TTR("Not followed: %s. The property keeps its saved value (%s)."), why, _value_text(_value_of(object, info.name)));
		add_theme_color_override(SNAME("font_color"), warning);
	} else {
		tip += "\n" + vformat(TTR("Value: %s"), _value_text(value));
		if (source == StylesheetLinks::SOURCE_EDITOR) {
			tip += "\n" + TTR("Followed in the editor only: no Theme in scope has this variable, so a running game keeps the saved value. Set the style sheet as a Theme's stylesheet to follow it there too.");
			add_theme_color_override(SNAME("font_color"), warning);
		} else {
			tip += "\n" + TTR("Follows the style sheet in the editor and in a running game.");
		}
	}
	tip += "\n" + TTR("Click for the list of variables, Unlink and Go to Definition.");
	set_tooltip_text(tip);
	updating = false;
}

void StylesheetLinkButton::_open_popup() {
	Object *object = ObjectDB::get_instance(object_id);
	if (!object) {
		return;
	}
	popup->setup(kind, StylesheetLinkEditor::get_candidates(kind), expression, _value_text(_value_of(object, info.name)));
	const Vector2i at = Vector2i(get_screen_position()) + Vector2i(0, (int)get_size().y);
	popup->popup(Rect2i(at, Size2i(0, 0)));
	popup->focus_filter();
}

void StylesheetLinkButton::_picked(const String &p_expression) {
	if (Object *owner = ObjectDB::get_instance(owner_id)) {
		StylesheetLinkEditor::set_link_with_undo(owner, owner_key, p_expression);
		return;
	}
	Object *object = ObjectDB::get_instance(object_id);
	if (object) {
		StylesheetLinkEditor::set_link_with_undo(object, info.name, p_expression);
	}
}

void StylesheetLinkButton::_unlinked() {
	if (Object *owner = ObjectDB::get_instance(owner_id)) {
		StylesheetLinkEditor::set_link_with_undo(owner, owner_key, String());
		return;
	}
	Object *object = ObjectDB::get_instance(object_id);
	if (object) {
		StylesheetLinkEditor::set_link_with_undo(object, info.name, String());
	}
}

// ---- The editor ----

static HashMap<int, Vector<LinkCandidate>> &_candidate_cache() {
	static HashMap<int, Vector<LinkCandidate>> cache;
	return cache;
}

static uint32_t _signature = 0;

const Vector<LinkCandidate> &StylesheetLinkEditor::get_candidates(LinkKind p_kind) {
	HashMap<int, Vector<LinkCandidate>> &cache = _candidate_cache();
	HashMap<int, Vector<LinkCandidate>>::Iterator it = cache.find((int)p_kind);
	if (it) {
		return it->value;
	}
	Vector<LinkCandidate> list;
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (colors) {
		list = StylesheetLinks::list_candidates(colors->get_index(), p_kind);
	}
	return cache.insert((int)p_kind, list)->value;
}

static uint32_t _compute_signature() {
	uint32_t hash = 0;
	for (int k = LINK_LENGTH; k <= LINK_FONT; k++) {
		hash = hash * 3 + (StylesheetLinkEditor::get_candidates((LinkKind)k).is_empty() ? 0 : 1);
	}
	return hash;
}

void StylesheetLinkEditor::_index_changed() {
	_candidate_cache().clear();
	StylesheetLinks::notify_variables_changed();
	// The buttons exist only where something fits: the rows are made again when that changed for some kind of field.
	const uint32_t signature = _compute_signature();
	if (signature != _signature) {
		_signature = signature;
		EditorInspector *inspector = InspectorDock::get_inspector_singleton();
		if (inspector) {
			inspector->update_tree();
		}
	}
}

void StylesheetLinkEditor::_connect_index() {
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (!colors) {
		return;
	}
	const Callable callable = callable_mp_static(&StylesheetLinkEditor::_index_changed);
	if (!colors->is_connected("variables_changed", callable)) {
		colors->connect("variables_changed", callable);
	}
}

bool StylesheetLinkEditor::_fallback_find_variable(const String &p_name, String &r_text) {
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (!colors) {
		return false;
	}
	CssTokenList tokens;
	if (!colors->get_index().resolve_tokens(p_name, String(), tokens)) {
		return false;
	}
	r_text = css_serialize_tokens(tokens).strip_edges();
	return true;
}

void StylesheetLinkEditor::_fallback_font_faces(Vector<StylesheetFontFace> &r_faces) {
	EditorStylesheetColors *colors = EditorStylesheetColors::get_singleton();
	if (colors) {
		r_faces.append_array(colors->get_index().get_font_faces());
	}
}

void StylesheetLinkEditor::_decorate(EditorProperty *p_editor, Object *p_object, const PropertyInfo &p_info) {
	if (!p_editor || !p_object) {
		return;
	}
	if (!Object::cast_to<::Node>(p_object) && !Object::cast_to<Resource>(p_object)) {
		return;
	}
	if (Object::cast_to<EditorSettings>(p_object) || (p_info.usage & PROPERTY_USAGE_READ_ONLY) || p_info.name.begins_with("metadata/")) {
		return;
	}
	if (p_info.type == Variant::VECTOR2 || p_info.type == Variant::VECTOR3 || p_info.type == Variant::VECTOR4 || p_info.type == Variant::VECTOR2I || p_info.type == Variant::VECTOR3I || p_info.type == Variant::VECTOR4I) {
		_decorate_components(p_editor, p_object, p_info);
		return;
	}
	const LinkKind kind = StylesheetLinks::kind_for_property(p_info.type, p_info.hint, p_info.hint_string, p_info.name);
	if (kind == LINK_NONE) {
		return;
	}
	String link = StylesheetLinks::get_link(p_object, p_info.name);
	Object *link_owner = nullptr;
	String link_owner_key;
	if (link.is_empty()) {
		// A script can link a property of a sub-resource through the node that holds it (`material_override:albedo_color`): the link is
		// the node's, and the sub-resource's own row is that property too.
		// (A resource's own section is an inspector inside the node's, so every inspector above the row is asked.)
		for (::Node *parent = p_editor->get_parent(); parent && link.is_empty(); parent = parent->get_parent()) {
			if (EditorInspector *inspector = Object::cast_to<EditorInspector>(parent)) {
				Object *edited = inspector->get_edited_object();
				link = StylesheetLinks::get_link_through(edited, p_object, p_info.name, &link_owner_key);
				if (!link.is_empty()) {
					link_owner = edited;
				}
			}
		}
	}
	if (link.is_empty() && get_candidates(kind).is_empty()) {
		return;
	}
	StylesheetLinkButton *button = memnew(StylesheetLinkButton);
	button->setup(p_object, p_info, kind, link, false, link_owner, link_owner_key);
	p_editor->add_inline_control(button, EditorProperty::INLINE_CONTROL_RIGHT);
	if (!link.is_empty()) {
		// The inspector is narrow: the variable's name goes on a line under the row except a font's row (its bottom editor is the sub-resource's), and the label takes the accent colour either way.
		if (kind != LINK_FONT && !p_editor->get_bottom_editor()) {
			StylesheetLinkButton *chip = memnew(StylesheetLinkButton);
			chip->setup(p_object, p_info, kind, link, true, link_owner, link_owner_key);
			p_editor->add_child(chip);
			p_editor->set_bottom_editor(chip);
		}
		const Color accent = p_editor->get_theme_color(SNAME("accent_color"), SNAME("Editor"));
		p_editor->add_theme_color_override(SNAME("readonly_color"), accent);
		p_editor->add_theme_color_override(SNAME("property_color"), accent);
		// Its value is the variable's: changing it here would be undone by the next edit of the sheet.
		p_editor->set_read_only(true);
	}
}

// A vector row has one button for each component that can follow a variable (x, y, z, w), named by the component: a position's x can
// follow `--gap` while its y keeps its value. The components are linked by their path (`position:x`).
void StylesheetLinkEditor::_decorate_components(EditorProperty *p_editor, Object *p_object, const PropertyInfo &p_info) {
	const bool ints = p_info.type == Variant::VECTOR2I || p_info.type == Variant::VECTOR3I || p_info.type == Variant::VECTOR4I;
	int count = 2;
	if (p_info.type == Variant::VECTOR3 || p_info.type == Variant::VECTOR3I) {
		count = 3;
	} else if (p_info.type == Variant::VECTOR4 || p_info.type == Variant::VECTOR4I) {
		count = 4;
	}
	static const char *names[] = { "x", "y", "z", "w" };
	bool any_linked = false;
	Vector<int> linked_components;
	Vector<String> linked_expressions;
	for (int i = 0; i < count; i++) {
		PropertyInfo component = p_info;
		component.type = ints ? Variant::INT : Variant::FLOAT;
		component.name = p_info.name + ":" + names[i];
		const LinkKind kind = StylesheetLinks::kind_for_property(component.type, component.hint, component.hint_string, component.name);
		if (kind == LINK_NONE) {
			return; // a vector of metres, a size, a rotation in radians: no component fits
		}
		const String link = StylesheetLinks::get_link(p_object, component.name);
		if (link.is_empty() && get_candidates(kind).is_empty()) {
			return;
		}
		StylesheetLinkButton *button = memnew(StylesheetLinkButton);
		button->setup(p_object, component, kind, link, false, nullptr, String());
		p_editor->add_inline_control(button, EditorProperty::INLINE_CONTROL_RIGHT);
		if (!link.is_empty()) {
			any_linked = true;
			linked_components.push_back(i);
			linked_expressions.push_back(link);
		}
	}
	if (!any_linked) {
		return;
	}
	const Color accent = p_editor->get_theme_color(SNAME("accent_color"), SNAME("Editor"));
	p_editor->add_theme_color_override(SNAME("property_color"), accent);
	// A linked component reads as read-only, as a linked row does (its value is the variable's: an edit here would be undone by the next
	// edit of the sheet); the others stay editable. The row's spin sliders are its components in order.
	TypedArray<::Node> sliders = p_editor->find_children("*", "EditorSpinSlider", true, false);
	for (int index : linked_components) {
		if (index < sliders.size()) {
			if (EditorSpinSlider *slider = Object::cast_to<EditorSpinSlider>(static_cast<Object *>(sliders[index]))) {
				slider->set_read_only(true);
				slider->add_theme_color_override(SNAME("label_color"), accent);
			}
		}
	}
	// The line under the row names each linked component's variable and value, unless the row already has a bottom editor (the wide
	// layout of a Vector3 has: its buttons are named by their component instead).
	if (!p_editor->get_bottom_editor()) {
		VBoxContainer *chips = memnew(VBoxContainer);
		for (int i = 0; i < linked_components.size(); i++) {
			PropertyInfo component = p_info;
			component.type = ints ? Variant::INT : Variant::FLOAT;
			component.name = p_info.name + ":" + names[linked_components[i]];
			const LinkKind kind = StylesheetLinks::kind_for_property(component.type, component.hint, component.hint_string, component.name);
			StylesheetLinkButton *chip = memnew(StylesheetLinkButton);
			chip->setup(p_object, component, kind, linked_expressions[i], true, nullptr, String());
			chips->add_child(chip);
		}
		p_editor->add_child(chips);
		p_editor->set_bottom_editor(chips);
	}
}

void StylesheetLinkEditor::open_at(const String &p_file, int p_line, int p_column) {
	if (p_file.is_empty() || !ScriptEditor::get_singleton()) {
		return;
	}
	Ref<Resource> res = ScriptEditor::get_singleton()->open_file(p_file);
	if (res.is_valid()) {
		ScriptEditor::get_singleton()->edit(res, p_line - 1, p_column - 1, true);
	}
}

void StylesheetLinkEditor::set_link_with_undo(Object *p_object, const String &p_property, const String &p_expression) {
	ERR_FAIL_NULL(p_object);
	EditorUndoRedoManager *undo = EditorUndoRedoManager::get_singleton();
	ERR_FAIL_NULL(undo);
	const bool unlink = p_expression.strip_edges().is_empty();
	const LinkTarget target = StylesheetLinks::parse_expression(p_expression);
	ERR_FAIL_COND(!unlink && !target.valid());

	PropertyInfo info;
	{
		List<PropertyInfo> list;
		p_object->get_property_list(&list);
		for (const PropertyInfo &pi : list) {
			if (pi.name == p_property) {
				info = pi;
				break;
			}
		}
	}

	// A component of a vector (`position:x`) is not a property: its value is set through the vector.
	String value_property = p_property;
	String component;
	if (info.name.is_empty() && p_property.get_slice_count(":") == 2) {
		value_property = p_property.get_slicec(':', 0);
		component = p_property.get_slicec(':', 1);
		List<PropertyInfo> list;
		p_object->get_property_list(&list);
		for (const PropertyInfo &pi : list) {
			if (pi.name == value_property) {
				info = pi;
				info.type = pi.type == Variant::VECTOR2I || pi.type == Variant::VECTOR3I || pi.type == Variant::VECTOR4I ? Variant::INT : Variant::FLOAT;
				info.name = p_property;
				break;
			}
		}
	}

	Dictionary meta;
	if (p_object->has_meta(StylesheetLinks::META_NAME)) {
		meta = Dictionary(p_object->get_meta(StylesheetLinks::META_NAME)).duplicate();
	}
	const Variant previous_meta = p_object->has_meta(StylesheetLinks::META_NAME) ? p_object->get_meta(StylesheetLinks::META_NAME) : Variant();
	if (unlink) {
		meta.erase(p_property);
	} else {
		meta[p_property] = target.expression;
	}
	const Variant new_meta = meta.is_empty() ? Variant() : Variant(meta);

	// A property that is an override of a theme item is "unset" without its override: undoing to that state removes the override.
	const bool is_override = p_property.begins_with("theme_override_");
	Variant previous_value = p_object->get(value_property);
	if (is_override && !(info.usage & PROPERTY_USAGE_CHECKED)) {
		previous_value = Variant();
	}
	Variant new_value = p_object->get(value_property);
	if (!unlink) {
		Variant resolved;
		if (StylesheetLinks::resolve_value(p_object, info, target.expression, resolved)) {
			if (component.is_empty()) {
				new_value = resolved;
			} else {
				bool valid = false;
				new_value.set_named(component, resolved, valid); // the vector with this component the variable's
			}
		}
	}

	undo->create_action(unlink ? TTR("Unlink from Style Sheet Variable") : TTR("Link to Style Sheet Variable"), UndoRedo::MERGE_DISABLE, p_object);
	undo->add_do_property(p_object, "metadata/_stylesheet_links", new_meta);
	undo->add_undo_property(p_object, "metadata/_stylesheet_links", previous_meta);

	// 262's own link of a Control's colour, constant and font size overrides.
	const String kind_word = p_property.get_slicec('/', 0).trim_prefix("theme_override_");
	if (Object::cast_to<Control>(p_object) && (kind_word == "colors" || kind_word == "constants" || kind_word == "font_sizes")) {
		const Dictionary previous_links = p_object->get("theme_override_links");
		Dictionary links = previous_links.duplicate();
		const String key = kind_word + "/" + p_property.get_slicec('/', 1);
		if (unlink) {
			links.erase(key);
		} else if (!target.variable.is_empty()) {
			links[key] = target.expression;
		}
		undo->add_do_property(p_object, "theme_override_links", links);
		undo->add_undo_property(p_object, "theme_override_links", previous_links);
	}
	undo->add_do_property(p_object, value_property, new_value);
	undo->add_undo_property(p_object, value_property, previous_value);
	undo->add_do_method(p_object, "notify_property_list_changed");
	undo->add_undo_method(p_object, "notify_property_list_changed");
	undo->commit_action();
}

void StylesheetLinkEditor::install() {
	if (installed) {
		return;
	}
	installed = true;
	StylesheetLinks::Fallback fallback;
	fallback.find_variable = &StylesheetLinkEditor::_fallback_find_variable;
	fallback.get_font_faces = &StylesheetLinkEditor::_fallback_font_faces;
	StylesheetLinks::set_fallback(fallback);
	EditorInspector::property_editor_decorator = &StylesheetLinkEditor::_decorate;
	// After EditorStylesheetColors::create(), which the editor plugin asks for first.
	callable_mp_static(&StylesheetLinkEditor::_connect_index).call_deferred();
}

void StylesheetLinkEditor::uninstall() {
	if (!installed) {
		return;
	}
	installed = false;
	if (EditorInspector::property_editor_decorator == &StylesheetLinkEditor::_decorate) {
		EditorInspector::property_editor_decorator = nullptr;
	}
	_candidate_cache().clear();
}
