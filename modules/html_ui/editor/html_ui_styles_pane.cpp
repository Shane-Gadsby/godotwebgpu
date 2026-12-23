/**************************************************************************/
/*  html_ui_styles_pane.cpp                                               */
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

#include "html_ui_styles_pane.h"

#include "editor_html_language.h"
#include "html_ui_value_editors.h"
#include "style_tools.h"
#include "stylesheet_colors.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/animation/tween.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "servers/display/display_server.h"

namespace {

void unfocus(Control *p_control) {
	if (p_control && p_control->is_inside_tree()) {
		p_control->release_focus();
	}
}

void focus(Control *p_control) {
	if (p_control && p_control->is_inside_tree()) {
		p_control->grab_focus();
	}
}

bool dark_theme(const Control *p_control) {
	return p_control->get_theme_color(SceneStringName(font_color), SNAME("Label")).get_luminance() > 0.5f;
}

Color name_color(const Control *p_control) {
	return dark_theme(p_control) ? Color(0.55, 0.78, 1.0) : Color(0.1, 0.3, 0.7);
}

Color value_color(const Control *p_control) {
	return dark_theme(p_control) ? Color(0.95, 0.72, 0.5) : Color(0.65, 0.3, 0.05);
}

Color dim_color(const Control *p_control) {
	Color c = p_control->get_theme_color(SceneStringName(font_color), SNAME("Label"));
	c.a = 0.5f;
	return c;
}

} // namespace

// ---- The field ----

HtmlUIStyleField::HtmlUIStyleField() {
	set_flat(true);
	set_expand_to_text_length_enabled(true);
	set_select_all_on_focus(false);
	set_context_menu_enabled(false);
	add_theme_constant_override("minimum_character_width", 1);
}

Size2 HtmlUIStyleField::get_minimum_size() const {
	Size2 size = LineEdit::get_minimum_size();
	size.x = MIN(size.x, 280 * EDSCALE);
	return size;
}

void HtmlUIStyleField::set_strike(bool p_strike) {
	strike = p_strike;
	queue_redraw();
}

void HtmlUIStyleField::set_committed(const String &p_text) {
	committed = p_text;
}

void HtmlUIStyleField::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Once: an override raises THEME_CHANGED itself.
			if (styled) {
				break;
			}
			styled = true;
			Ref<StyleBoxEmpty> none;
			none.instantiate();
			none->set_content_margin_all(1);
			Ref<StyleBoxFlat> focus;
			focus.instantiate();
			focus->set_bg_color(Color(1, 1, 1, 0.07));
			focus->set_border_width(SIDE_BOTTOM, 1);
			focus->set_border_color(get_theme_color(SNAME("accent_color"), EditorStringName(Editor)));
			focus->set_content_margin_all(1);
			add_theme_style_override(SNAME("normal"), none);
			add_theme_style_override("read_only", none);
			add_theme_style_override("focus", focus);
		} break;
		case NOTIFICATION_DRAW: {
			if (strike && !get_text().is_empty()) {
				Ref<Font> font = get_theme_font(SceneStringName(font));
				const int fs = get_theme_font_size(SceneStringName(font_size));
				const Size2 ts = font->get_string_size(get_text(), HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
				const float y = Math::round(get_size().y * 0.5f);
				const float x = get_theme_stylebox(SNAME("normal"))->get_margin(SIDE_LEFT);
				draw_line(Point2(x, y), Point2(x + ts.x, y), get_theme_color(SceneStringName(font_color)), MAX(1.0f, EDSCALE));
			}
		} break;
	}
}

void HtmlUIStyleField::_bind_methods() {
	ADD_SIGNAL(MethodInfo("stepped"));
	ADD_SIGNAL(MethodInfo("tabbed", PropertyInfo(Variant::BOOL, "backwards")));
	ADD_SIGNAL(MethodInfo("completion_key", PropertyInfo(Variant::INT, "keycode"), PropertyInfo(Variant::BOOL, "shift")));
	ADD_SIGNAL(MethodInfo("completion_requested"));
}

bool HtmlUIStyleField::step(double p_amount) {
	int caret = get_caret_column();
	const String stepped = HtmlUI::StyleTools::step_value(get_text(), caret, p_amount, &caret);
	if (stepped == get_text()) {
		return false;
	}
	set_text(stepped);
	set_caret_column(caret);
	emit_signal("stepped");
	return true;
}

void HtmlUIStyleField::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && has_focus() && is_editable()) {
		const Key code = k->get_keycode();
		if (completion_open && (code == Key::UP || code == Key::DOWN || code == Key::PAGEUP || code == Key::PAGEDOWN || code == Key::TAB || code == Key::ENTER || code == Key::KP_ENTER || code == Key::ESCAPE)) {
			accept_event(); // First: the signal may rebuild the pane and take this field out of the tree.
			emit_signal(SNAME("completion_key"), int(code), k->is_shift_pressed());
			return;
		}
		if (code == Key::TAB && !k->is_ctrl_pressed() && !k->is_alt_pressed() && !k->is_meta_pressed()) {
			accept_event();
			emit_signal(SNAME("tabbed"), k->is_shift_pressed());
			return;
		}
		if (code == Key::SPACE && k->is_ctrl_pressed()) {
			accept_event();
			emit_signal(SNAME("completion_requested"));
			return;
		}
	}
	if (steppable && has_focus() && k.is_valid() && k->is_pressed() && (k->get_keycode() == Key::UP || k->get_keycode() == Key::DOWN)) {
		double amount = k->is_shift_pressed() ? 10.0 : (k->is_alt_pressed() ? 0.1 : (k->is_ctrl_pressed() || k->is_command_or_control_pressed() ? 100.0 : 1.0));
		if (k->get_keycode() == Key::DOWN) {
			amount = -amount;
		}
		accept_event(); // Before the step: it rebuilds the pane, which takes this field out of the tree and with it the viewport to say it in.
		step(amount);
		return;
	}
	if (k.is_valid() && k->is_pressed() && k->get_keycode() == Key::ESCAPE && has_focus()) {
		set_text(committed);
		release_focus();
		accept_event();
		return;
	}
	LineEdit::gui_input(p_event);
}

// ---- The pane ----

void HtmlUIStylesPane::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED && copy_all_button) {
		copy_all_button->set_button_icon(get_editor_theme_icon(SNAME("ActionCopy")));
	}
}

void HtmlUIStylesPane::_bind_methods() {
	// For the windowed test (tests/editor_commands): what the pane shows and which field has focus.
	ClassDB::bind_method(D_METHOD("describe_rows"), &HtmlUIStylesPane::describe_rows);
	ClassDB::bind_method(D_METHOD("describe_rules"), &HtmlUIStylesPane::describe_rules);
	ClassDB::bind_method(D_METHOD("get_sections"), &HtmlUIStylesPane::get_sections);
	ClassDB::bind_method(D_METHOD("get_focused_field"), &HtmlUIStylesPane::test_get_focus);
	ADD_SIGNAL(MethodInfo("style_op", PropertyInfo(Variant::DICTIONARY, "edit")));
	ADD_SIGNAL(MethodInfo("source_requested", PropertyInfo(Variant::STRING, "file"), PropertyInfo(Variant::INT, "line")));
	ADD_SIGNAL(MethodInfo("forced_state_changed", PropertyInfo(Variant::BOOL, "hover"), PropertyInfo(Variant::BOOL, "active"), PropertyInfo(Variant::BOOL, "focus")));
}

void HtmlUIStylesPane::clear_forced_state() {
	PopupMenu *popup = force_menu->get_popup();
	for (int i = 0; i < popup->get_item_count(); i++) {
		popup->set_item_checked(i, false);
	}
}

void HtmlUIStylesPane::_force_menu_pressed(int p_id) {
	PopupMenu *popup = force_menu->get_popup();
	const int index = popup->get_item_index(p_id);
	popup->set_item_checked(index, !popup->is_item_checked(index));
	emit_signal(SNAME("forced_state_changed"), popup->is_item_checked(popup->get_item_index(0)), popup->is_item_checked(popup->get_item_index(1)), popup->is_item_checked(popup->get_item_index(2)));
}

void HtmlUIStylesPane::test_set_forced_state(bool p_hover, bool p_active, bool p_focus) {
	PopupMenu *popup = force_menu->get_popup();
	popup->set_item_checked(popup->get_item_index(0), p_hover);
	popup->set_item_checked(popup->get_item_index(1), p_active);
	popup->set_item_checked(popup->get_item_index(2), p_focus);
	emit_signal(SNAME("forced_state_changed"), p_hover, p_active, p_focus);
}

// Copy puts text on the clipboard; the tests read it back from the returned string.
void HtmlUIStylesPane::_copy_rule(int p_block) {
	ERR_FAIL_INDEX(p_block, blocks.size());
	const String text = HtmlUI::StyleTools::rule_text(blocks[p_block]->rule);
	if (DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->clipboard_set(text);
	}
	set_status(TTR("Copied the rule."));
}

void HtmlUIStylesPane::_copy_all() {
	const String text = HtmlUI::StyleTools::own_declarations_text(sections);
	if (DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->clipboard_set(text);
	}
	set_status(TTR("Copied the declarations."));
}

HtmlUIStylesPane::HtmlUIStylesPane() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	filter = memnew(LineEdit);
	filter->set_placeholder(TTR("Filter"));
	filter->set_clear_button_enabled(true);
	filter->set_h_size_flags(SIZE_EXPAND_FILL);
	filter->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIStylesPane::_apply_filter).unbind(1));
	bar->add_child(filter);
	new_rule_button = memnew(Button);
	new_rule_button->set_text(TTR("+ New rule"));
	new_rule_button->set_tooltip_text(TTR("Add a style rule for the selected element to a stylesheet of the page. It is saved to the file as soon as it has a declaration."));
	new_rule_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_new_rule_pressed));
	bar->add_child(new_rule_button);
	source_toggle = memnew(Button);
	source_toggle->set_text(TTR("File"));
	source_toggle->set_toggle_mode(true);
	source_toggle->set_pressed(true);
	source_toggle->set_tooltip_text(TTR("Show the file the last edit was saved to."));
	source_toggle->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIStylesPane::_source_toggled));
	bar->add_child(source_toggle);
	copy_all_button = memnew(Button);
	copy_all_button->set_tooltip_text(TTR("Copy every declaration that applies to the selected element, as CSS."));
	copy_all_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_copy_all));
	bar->add_child(copy_all_button);
	force_menu = memnew(MenuButton);
	force_menu->set_text(":hov");
	force_menu->set_flat(false);
	force_menu->set_tooltip_text(TTR("Hold :hover, :active or :focus on the selected element, to see and edit the rules that only apply then. Selecting another element lets go."));
	PopupMenu *force_popup = force_menu->get_popup();
	force_popup->add_check_item(":hover", 0);
	force_popup->add_check_item(":active", 1);
	force_popup->add_check_item(":focus", 2);
	force_popup->connect(SceneStringName(id_pressed), callable_mp(this, &HtmlUIStylesPane::_force_menu_pressed));
	bar->add_child(force_menu);

	VSplitContainer *split = memnew(VSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);
	scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	split->add_child(scroll);
	VBoxContainer *vb = memnew(VBoxContainer);
	vb->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(vb);
	content = vb;

	VBoxContainer *src = memnew(VBoxContainer);
	src->set_custom_minimum_size(Size2(0, 100) * EDSCALE);
	split->add_child(src);
	source_box = src;
	source_label = memnew(Label);
	source_label->set_text(TTR("No edit saved yet."));
	source_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	src->add_child(source_label);
	source_view = memnew(CodeEdit);
	source_view->set_editable(false);
	source_view->set_v_size_flags(SIZE_EXPAND_FILL);
	source_view->set_draw_line_numbers(true);
	source_view->set_line_folding_enabled(false);
	src->add_child(source_view);

	status = memnew(Label);
	status->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	add_child(status);
}

HtmlUIStylesPane::~HtmlUIStylesPane() {
	for (Row *r : rows) {
		memdelete(r);
	}
	for (Block *b : blocks) {
		memdelete(b);
	}
}

void HtmlUIStylesPane::_source_toggled(bool p_on) {
	source_box->set_visible(p_on);
}

void HtmlUIStylesPane::set_status(const String &p_text, bool p_error) {
	status->set_text(p_text);
	status->add_theme_color_override(SceneStringName(font_color), p_error ? Color(1.0, 0.45, 0.4) : get_theme_color(SceneStringName(font_color), SNAME("Label")));
}

String HtmlUIStylesPane::get_status_text() const {
	return status->get_text();
}

void HtmlUIStylesPane::clear_source() {
	source_label->set_text(TTR("No edit saved yet."));
	source_view->set_text(String());
	highlighted_lines.clear();
}

void HtmlUIStylesPane::show_source(const String &p_file, const String &p_text, int p_from_line, int p_to_line) {
	source_label->set_text(p_file);
	if (source_view->get_text() != p_text) {
		source_view->set_text(p_text);
	}
	for (int line : highlighted_lines) {
		if (line < source_view->get_line_count()) {
			source_view->set_line_background_color(line, Color(0, 0, 0, 0));
		}
	}
	highlighted_lines.clear();
	if (p_from_line > 0) {
		for (int l = p_from_line; l <= MAX(p_from_line, p_to_line) && l <= source_view->get_line_count(); l++) {
			source_view->set_line_background_color(l - 1, Color(0.3, 0.6, 0.3, 0.35));
			highlighted_lines.push_back(l - 1);
		}
		source_view->set_caret_line(MIN(p_from_line - 1, source_view->get_line_count() - 1));
		source_view->center_viewport_to_caret();
	}
}

void HtmlUIStylesPane::show_source_at(const String &p_file, const String &p_text, int p_line) {
	show_source(p_file, p_text, p_line, p_line);
}

bool HtmlUIStylesPane::is_editing() const {
	for (const Row *r : rows) {
		if ((r->name && r->name->has_focus() && r->name->is_dirty()) || (r->value && r->value->has_focus() && r->value->is_dirty())) {
			return true;
		}
		if (r->is_new && r->name && (r->name->has_focus() || r->value->has_focus())) {
			return true;
		}
	}
	for (const Block *b : blocks) {
		if (b->selector_field && b->selector_field->has_focus()) {
			return true;
		}
	}
	return false;
}

void HtmlUIStylesPane::set_sections(const Array &p_sections) {
	if (is_editing()) {
		deferred_sections = p_sections;
		has_deferred = true;
		return;
	}
	has_deferred = false;
	sections = p_sections;
	_rebuild();
}

void HtmlUIStylesPane::_flush_deferred() {
	if (has_deferred && !is_editing()) {
		has_deferred = false;
		sections = deferred_sections;
		_rebuild();
	}
}

void HtmlUIStylesPane::_field_focus_exited() {
	if (has_deferred) {
		callable_mp(this, &HtmlUIStylesPane::_flush_deferred).call_deferred();
	}
}

void HtmlUIStylesPane::_clear() {
	for (Row *r : rows) {
		memdelete(r);
	}
	rows.clear();
	for (Block *b : blocks) {
		memdelete(b);
	}
	blocks.clear();
	while (content->get_child_count() > 0) {
		Node *c = content->get_child(0);
		content->remove_child(c);
		c->queue_free();
	}
}

void HtmlUIStylesPane::_add_section_title(const String &p_title) {
	Label *l = memnew(Label);
	l->set_text(p_title);
	l->add_theme_color_override(SceneStringName(font_color), dim_color(this));
	content->add_child(l);
}

HtmlUIStylesPane::Block *HtmlUIStylesPane::_block_for_key(const String &p_key) const {
	for (Block *b : blocks) {
		if (!b->is_new_rule && String(b->rule.get("key", String())) == p_key) {
			return b;
		}
	}
	return nullptr;
}

void HtmlUIStylesPane::_rebuild() {
	rebuilding = true;
	_complete_close();
	_clear();
	for (int s = 0; s < sections.size(); s++) {
		const Dictionary section = sections[s];
		const String title = section.get("title", String());
		const Array rules = section.get("rules", Array());
		if (!title.is_empty() && !rules.is_empty()) {
			_add_section_title(title);
		}
		for (int r = 0; r < rules.size(); r++) {
			_add_rule_block(rules[r]);
		}
	}
	rebuilding = false;
	_refresh_value_popup();
	_apply_filter();
	_apply_pending();
}

// Puts the focus where the last edit says it should come back to (the field that was being typed in, the next declaration, a blank row).
void HtmlUIStylesPane::_apply_pending() {
	if (!pending_rule_key.is_empty()) {
		Block *b = _block_for_key(pending_rule_key);
		if (b) {
			if (pending_new_row) {
				_add_pressed(blocks.find(b));
			} else if (pending_column != 0) {
				for (Row *row : rows) {
					if (row->rule.get("key", String()) == pending_rule_key && String(row->decl.get("property", String())) == pending_property) {
						HtmlUIStyleField *f = pending_column == 1 ? row->name : row->value;
						if (f) {
							focus(f);
							if (pending_caret >= 0) {
								f->set_caret_column(pending_caret);
							} else {
								f->select_all();
							}
						}
						break;
					}
				}
			}
		}
	}
	pending_rule_key = String();
	pending_property = String();
	pending_new_row = false;
	pending_column = 0;
	pending_caret = -1;
}

int HtmlUIStylesPane::_add_rule_block(const Dictionary &p_rule, bool p_new_rule) {
	Block *b = memnew(Block);
	b->rule = p_rule;
	b->is_new_rule = p_new_rule;
	b->selector = p_rule.get("selector", String());
	const int block_index = blocks.size();
	blocks.push_back(b);
	const bool ua = String(p_rule.get("kind", String())) == "ua";
	const bool editable = bool(p_rule.get("editable", false));

	VBoxContainer *box = memnew(VBoxContainer);
	box->add_theme_constant_override("separation", 0);
	content->add_child(box);
	b->box = box;
	HSeparator *sep = memnew(HSeparator);
	box->add_child(sep);

	// The at-rules the rule sits in (`@media (min-width: 640px) {`), above the selector as the dev tools show them.
	const Array conditions = p_rule.get("conditions", Array());
	for (int i = 0; i < conditions.size(); i++) {
		Label *cond = memnew(Label);
		cond->set_name(vformat("Condition%d", i));
		cond->set_text(String(conditions[i]) + " {");
		cond->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		cond->set_clip_text(true);
		cond->set_tooltip_text(String(conditions[i]));
		cond->add_theme_color_override(SceneStringName(font_color), dim_color(this));
		box->add_child(cond);
	}
	HBoxContainer *head = memnew(HBoxContainer);
	box->add_child(head);
	if (p_new_rule) {
		HtmlUIStyleField *sel = memnew(HtmlUIStyleField);
		sel->set_text(b->selector);
		sel->add_theme_color_override(SceneStringName(font_color), value_color(this));
		sel->set_placeholder(TTR("selector"));
		sel->set_h_size_flags(SIZE_EXPAND_FILL);
		head->add_child(sel);
		b->selector_field = sel;
		sel->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIStylesPane::_field_focus_exited));
	} else {
		Label *sel = memnew(Label);
		sel->set_text(b->selector);
		sel->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		sel->set_clip_text(true);
		sel->set_h_size_flags(SIZE_EXPAND_FILL);
		sel->set_tooltip_text(b->selector);
		sel->add_theme_color_override(SceneStringName(font_color), ua ? dim_color(this) : value_color(this));
		head->add_child(sel);
	}
	Label *open = memnew(Label);
	open->set_text("{");
	head->add_child(open);
	const String location = p_rule.get("location", String());
	if (!location.is_empty()) {
		Button *loc = memnew(Button);
		loc->set_flat(true);
		loc->set_text(location);
		loc->set_tooltip_text(String(p_rule.get("file", String())));
		loc->add_theme_color_override(SceneStringName(font_color), dim_color(this));
		const String file = p_rule.get("file", String());
		const int line = p_rule.get("line", 0);
		if (!file.is_empty() && !ua) {
			loc->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_location_pressed).bind(file, line));
		} else {
			loc->set_disabled(true);
		}
		head->add_child(loc);
	}
	if (editable && !p_new_rule) {
		Button *add = memnew(Button);
		add->set_flat(true);
		add->set_text("+");
		add->set_tooltip_text(TTR("Add a declaration to this rule."));
		add->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_add_pressed).bind(block_index));
		head->add_child(add);
	}
	if (!p_new_rule) {
		Button *copy = memnew(Button);
		copy->set_flat(true);
		copy->set_button_icon(get_editor_theme_icon(SNAME("ActionCopy")));
		copy->set_tooltip_text(TTR("Copy this rule as CSS."));
		copy->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_copy_rule).bind(block_index));
		head->add_child(copy);
	}

	VBoxContainer *rows_box = memnew(VBoxContainer);
	rows_box->add_theme_constant_override("separation", 0);
	box->add_child(rows_box);
	b->rows_parent = rows_box;
	const Array decls = p_rule.get("decls", Array());
	for (int i = 0; i < decls.size(); i++) {
		_add_row(b, decls[i], false);
	}
	// The closing brace, and on its right how many elements of the page the rule applies to (more than one: a shared rule).
	HBoxContainer *close = memnew(HBoxContainer);
	box->add_child(close);
	Label *brace = memnew(Label);
	brace->set_text("}");
	close->add_child(brace);
	const int used_by = p_rule.get("used_by", 0);
	if (used_by > 1) {
		Control *spacer = memnew(Control);
		spacer->set_h_size_flags(SIZE_EXPAND_FILL);
		close->add_child(spacer);
		Label *used = memnew(Label);
		used->set_text(vformat(TTR("%d elements"), used_by));
		used->set_tooltip_text(vformat(TTR("This rule applies to %d elements of the page."), used_by));
		used->add_theme_color_override(SceneStringName(font_color), dim_color(this));
		close->add_child(used);
	}
	b->closing = close;
	for (int i = conditions.size() - 1; i >= 0; i--) {
		Label *end = memnew(Label);
		end->set_text("}");
		end->add_theme_color_override(SceneStringName(font_color), dim_color(this));
		box->add_child(end);
	}
	return block_index;
}

int HtmlUIStylesPane::_add_row(Block *p_block, const Dictionary &p_decl, bool p_new) {
	Row *row = memnew(Row);
	row->rule = p_block->rule;
	row->decl = p_decl;
	row->is_new = p_new;
	const int index = rows.size();
	rows.push_back(row);
	const bool ua = String(p_block->rule.get("kind", String())) == "ua";
	const bool editable = bool(p_block->rule.get("editable", false)) && bool(p_decl.get("editable", true));
	const bool disabled = p_decl.get("disabled", false);
	const bool overridden = bool(p_decl.get("overridden", false)) && !disabled;
	const bool invalid = bool(p_decl.get("invalid", false)) && !disabled;

	HBoxContainer *line = memnew(HBoxContainer);
	line->add_theme_constant_override("separation", 2);
	p_block->rows_parent->add_child(line);
	row->line = line;
	Control *indent = memnew(Control);
	indent->set_custom_minimum_size(Size2(10, 0) * EDSCALE);
	line->add_child(indent);

	CheckBox *check = memnew(CheckBox);
	check->set_pressed_no_signal(!disabled);
	check->set_disabled(!editable || p_new);
	check->set_tooltip_text(TTR("Switch this declaration on or off. Off, it is commented out in the file."));
	check->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIStylesPane::_toggled).bind(index));
	line->add_child(check);
	row->check = check;

	HtmlUIStyleField *name = memnew(HtmlUIStyleField);
	name->set_text(p_decl.get("property", String()));
	name->set_committed(name->get_text());
	name->set_editable(editable);
	if (p_new) {
		name->set_placeholder(TTR("property"));
	}
	name->add_theme_color_override(SceneStringName(font_color), ua || disabled ? dim_color(this) : name_color(this));
	line->add_child(name);
	row->name = name;
	Label *colon = memnew(Label);
	colon->set_text(":");
	line->add_child(colon);

	String shown = p_decl.get("value", String());
	if (!p_new) {
		const Vector<EditorStylesheetColors::ValueColor> colors = EditorStylesheetColors::find_colors_in_value(p_decl.get("property", String()), shown, p_block->rule.get("file", String()));
		const int swatch_size = int(14 * EDSCALE);
		for (int k = 0; k < colors.size(); k++) {
			ColorPresetButton *swatch = memnew(ColorPresetButton(colors[k].color, swatch_size, true));
			swatch->set_toggle_mode(false);
			swatch->set_v_size_flags(SIZE_SHRINK_CENTER);
			swatch->set_disabled(!editable);
			swatch->set_tooltip_override(editable ? vformat(TTR("%s\nPick a colour or a stylesheet variable."), shown) : shown);
			swatch->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_color_swatch_pressed).bind(index, k));
			line->add_child(swatch);
			row->swatches.push_back({ swatch, colors[k].begin, colors[k].end });
			if (k == 0) {
				row->swatch = swatch;
			}
		}
		// One button per part of the value an editor reads: an angle dial, a shadow, an easing curve, a gradient bar.
		const Vector<HtmlUI::ValueEditors::Span> spans = HtmlUI::ValueEditors::find(p_decl.get("property", String()), shown);
		for (int i = 0; i < spans.size() && i < 6; i++) {
			static const char *ICONS[] = { "ToolRotate", "StyleBoxFlat", "CurveEdit", "Gradient" };
			const String tips[4] = { TTR("Turn the angle with a dial."), TTR("Edit the shadow."), TTR("Shape the easing curve."), TTR("Edit the gradient's stops and direction.") };
			Button *edit = memnew(Button);
			edit->set_flat(true);
			edit->set_name(vformat("ValueEditor%d", i));
			edit->set_v_size_flags(SIZE_SHRINK_CENTER);
			if (has_theme_icon(StringName(ICONS[spans[i].kind]), EditorStringName(EditorIcons))) {
				edit->set_button_icon(get_editor_theme_icon(StringName(ICONS[spans[i].kind])));
			} else {
				edit->set_text(spans[i].kind == HtmlUI::ValueEditors::KIND_ANGLE ? String::utf8("∠") : String::utf8("◧"));
			}
			edit->set_disabled(!editable);
			edit->set_tooltip_text(editable ? tips[spans[i].kind] : shown.substr(spans[i].begin, spans[i].end - spans[i].begin));
			edit->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_value_editor_pressed).bind(index, i));
			line->add_child(edit);
			row->value_buttons.push_back(edit);
		}
	}
	if (bool(p_decl.get("important", false))) {
		shown += " !important";
	}
	HtmlUIStyleField *value = memnew(HtmlUIStyleField);
	value->set_text(shown);
	value->set_committed(shown);
	value->set_editable(editable);
	value->set_h_size_flags(SIZE_EXPAND_FILL);
	if (p_new) {
		value->set_placeholder(TTR("value"));
	}
	value->add_theme_color_override(SceneStringName(font_color), ua || disabled ? dim_color(this) : get_theme_color(SceneStringName(font_color), SNAME("Label")));
	line->add_child(value);
	row->value = value;
	Label *semi = memnew(Label);
	semi->set_text(";");
	line->add_child(semi);
	if (overridden || invalid) {
		name->set_strike(true);
		value->set_strike(true);
	}
	if (invalid) {
		// As Chrome: the declaration the cascade drops is struck out, with a warning mark that says why.
		TextureRect *warning = memnew(TextureRect);
		warning->set_name("InvalidMark");
		warning->set_texture(get_editor_theme_icon(SNAME("NodeWarning")));
		warning->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
		warning->set_tooltip_text(vformat(TTR("%s The declaration is ignored."), String(p_decl.get("invalid_reason", String()))));
		warning->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		line->add_child(warning);
		line->move_child(warning, check->get_index() + 1);
	}
	if (!p_new) {
		const String why = HtmlUI::StyleTools::declaration_tooltip(p_block->rule, p_decl, sections);
		name->set_tooltip_text(why);
		value->set_tooltip_text(why);
	}
	if (editable && !p_new) {
		Button *rm = memnew(Button);
		rm->set_flat(true);
		rm->set_text(String::utf8("×"));
		rm->set_tooltip_text(TTR("Remove this declaration from the file."));
		rm->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIStylesPane::_remove_row).bind(index));
		line->add_child(rm);
	}
	if (editable) {
		name->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIStylesPane::_field_typed).bind(index, true));
		value->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIStylesPane::_field_typed).bind(index, false));
		name->connect("tabbed", callable_mp(this, &HtmlUIStylesPane::_field_tabbed).bind(index, true));
		value->connect("tabbed", callable_mp(this, &HtmlUIStylesPane::_field_tabbed).bind(index, false));
		name->connect("completion_key", callable_mp(this, &HtmlUIStylesPane::_complete_key).bind(index, true));
		value->connect("completion_key", callable_mp(this, &HtmlUIStylesPane::_complete_key).bind(index, false));
		name->connect("completion_requested", callable_mp(this, &HtmlUIStylesPane::_complete_requested).bind(index, true));
		value->connect("completion_requested", callable_mp(this, &HtmlUIStylesPane::_complete_requested).bind(index, false));
		if (!p_new) {
			value->set_steppable(true);
			value->connect("stepped", callable_mp(this, &HtmlUIStylesPane::_value_stepped).bind(index));
		}
		name->connect("text_submitted", callable_mp(this, &HtmlUIStylesPane::_name_submitted).bind(index));
		value->connect("text_submitted", callable_mp(this, &HtmlUIStylesPane::_value_submitted).bind(index));
		name->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIStylesPane::_name_blur).bind(index));
		value->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIStylesPane::_value_blur).bind(index));
	}
	return index;
}

// ---- Edits ----

void HtmlUIStylesPane::_emit_edit(const String &p_kind, const Dictionary &p_rule, const Dictionary &p_decl, const String &p_name, const String &p_value, const String &p_selector) {
	Dictionary edit;
	edit["kind"] = p_kind;
	edit["rule"] = p_rule;
	edit["decl"] = p_decl;
	edit["name"] = p_name;
	edit["value"] = p_value;
	edit["selector"] = p_selector;
	emit_signal(SNAME("style_op"), edit);
}

void HtmlUIStylesPane::_commit_name(int p_row, bool p_enter) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	if (row->is_new) {
		if (p_enter) {
			if (row->name->get_text().strip_edges().is_empty()) {
				_cancel_new(p_row);
			} else {
				focus(row->value);
			}
		}
		return;
	}
	const String text = row->name->get_text().strip_edges();
	if (text == row->name->get_committed()) {
		if (p_enter) {
			focus(row->value);
		}
		return;
	}
	row->name->set_committed(text);
	if (text.is_empty()) {
		_emit_edit("remove", row->rule, row->decl);
		return;
	}
	pending_rule_key = row->rule.get("key", String());
	pending_property = text.to_lower();
	pending_column = p_enter ? 2 : 0;
	_emit_edit("rename", row->rule, row->decl, text);
}

void HtmlUIStylesPane::_commit_value(int p_row, bool p_enter) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	if (row->is_new) {
		_commit_new(p_row, !p_enter);
		return;
	}
	const String text = row->value->get_text().strip_edges();
	if (text == row->value->get_committed()) {
		return;
	}
	row->value->set_committed(text);
	if (p_enter) {
		unfocus(row->value);
	}
	_emit_edit("set_value", row->rule, row->decl, String(), text);
}

void HtmlUIStylesPane::_commit_new(int p_row, bool p_from_blur) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	if (row->committed) {
		return;
	}
	const String name = row->name->get_text().strip_edges();
	const String value = row->value->get_text().strip_edges();
	if (name.is_empty() || value.is_empty()) {
		if (p_from_blur && !row->name->has_focus() && !row->value->has_focus()) {
			callable_mp(this, &HtmlUIStylesPane::_cancel_new).call_deferred(p_row);
		}
		return;
	}
	row->committed = true;
	// A block that is a new rule has its selector in the header.
	for (int b = 0; b < blocks.size(); b++) {
		if (blocks[b]->is_new_rule && blocks[b]->rule == row->rule) {
			_new_rule_commit(b, p_from_blur);
			return;
		}
	}
	pending_rule_key = row->rule.get("key", String());
	pending_new_row = !p_from_blur; // Enter: the next declaration, as the dev tools do.
	unfocus(row->value);
	_emit_edit("add", row->rule, Dictionary(), name, value);
}

void HtmlUIStylesPane::_new_rule_commit(int p_block, bool p_from_blur) {
	ERR_FAIL_INDEX(p_block, blocks.size());
	Block *b = blocks[p_block];
	const String selector = b->selector_field ? b->selector_field->get_text().strip_edges() : b->selector;
	Row *row = nullptr;
	for (Row *r : rows) {
		if (r->is_new && r->rule == b->rule) {
			row = r;
		}
	}
	if (!row || selector.is_empty()) {
		return;
	}
	Dictionary edit;
	edit["kind"] = "new_rule";
	edit["rule"] = b->rule;
	edit["decl"] = Dictionary();
	edit["selector"] = selector;
	edit["name"] = row->name->get_text().strip_edges();
	edit["value"] = row->value->get_text().strip_edges();
	unfocus(row->value);
	emit_signal(SNAME("style_op"), edit);
}

void HtmlUIStylesPane::_cancel_new(int p_row) {
	if (p_row < 0 || p_row >= rows.size() || !rows[p_row]->is_new || rows[p_row]->committed) {
		return;
	}
	Row *row = rows[p_row];
	if (row->name->has_focus() || row->value->has_focus()) {
		return;
	}
	// Dropping the transient row (or rule) is the same as rebuilding what the host last gave.
	_rebuild();
}

void HtmlUIStylesPane::_remove_row(int p_row) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	_emit_edit("remove", row->rule, row->decl);
}

void HtmlUIStylesPane::_toggled(bool p_on, int p_row) {
	ERR_FAIL_INDEX(p_row, rows.size());
	if (rebuilding) {
		return;
	}
	Row *row = rows[p_row];
	const bool was_disabled = row->decl.get("disabled", false);
	if (p_on && was_disabled) {
		_emit_edit("enable", row->rule, row->decl);
	} else if (!p_on && !was_disabled) {
		_emit_edit("disable", row->rule, row->decl);
	}
}

void HtmlUIStylesPane::_name_submitted(const String &, int p_row) {
	_commit_name(p_row, true);
}

void HtmlUIStylesPane::_value_submitted(const String &, int p_row) {
	_commit_value(p_row, true);
}

// An arrow key changed the number in a value: it is written at once, and the field comes back from the rebuild that follows with the
// caret where it was, so the next press steps the same number.
void HtmlUIStylesPane::_value_stepped(int p_row) {
	ERR_FAIL_INDEX(p_row, rows.size());
	const Row *row = rows[p_row];
	pending_rule_key = row->rule.get("key", String());
	pending_property = String(row->decl.get("property", String())).to_lower();
	pending_column = 2;
	pending_caret = row->value->get_caret_column();
	_commit_value(p_row, false);
	// The rebuild consumes these; when the edit changed nothing there was none, and they must not wait for another one.
	pending_rule_key = String();
	pending_property = String();
	pending_column = 0;
	pending_caret = -1;
}

void HtmlUIStylesPane::_name_blur(int p_row) {
	if (rebuilding || p_row >= rows.size()) {
		_field_focus_exited();
		return;
	}
	if (_complete_mouse_inside()) {
		return; // A click on the suggestion list: the field is not left, the click writes into it.
	}
	if (complete_row == p_row) {
		_complete_close();
	}
	if (!rows[p_row]->is_new) {
		_commit_name(p_row, false);
	}
	_field_focus_exited();
}

void HtmlUIStylesPane::_value_blur(int p_row) {
	if (rebuilding || p_row >= rows.size()) {
		_field_focus_exited();
		return;
	}
	if (_complete_mouse_inside()) {
		return;
	}
	if (complete_row == p_row) {
		_complete_close();
	}
	_commit_value(p_row, false);
	_field_focus_exited();
}

// ---- Suggestions and Tab ----

HtmlUIStyleField *HtmlUIStylesPane::_complete_field() const {
	if (complete_row < 0 || complete_row >= rows.size()) {
		return nullptr;
	}
	return complete_name ? rows[complete_row]->name : rows[complete_row]->value;
}

bool HtmlUIStylesPane::_complete_mouse_inside() const {
	if (!complete_panel || !complete_panel->is_visible() || !complete_panel->is_inside_tree()) {
		return false;
	}
	return complete_panel->get_global_rect().has_point(complete_panel->get_global_mouse_position());
}

void HtmlUIStylesPane::_field_typed(const String &p_text, int p_row, bool p_name) {
	if (rebuilding || p_row < 0 || p_row >= rows.size()) {
		return;
	}
	HtmlUIStyleField *field = p_name ? rows[p_row]->name : rows[p_row]->value;
	if (!field->has_focus()) {
		return; // set_text from the pane itself, not a person typing.
	}
	_complete_open(p_row, p_name);
}

void HtmlUIStylesPane::_complete_requested(int p_row, bool p_name) {
	if (p_row >= 0 && p_row < rows.size()) {
		_complete_open(p_row, p_name);
	}
}

void HtmlUIStylesPane::_complete_open(int p_row, bool p_name) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	HtmlUIStyleField *field = p_name ? row->name : row->value;
	const String typed = field->get_text().substr(0, field->get_caret_column());
	const Ref<HtmlUI::ProjectIndexSnapshot> snapshot = EditorHtmlLanguage::get_singleton() ? EditorHtmlLanguage::get_singleton()->get_snapshot() : Ref<HtmlUI::ProjectIndexSnapshot>();
	HtmlUI::StyleSuggestions found;
	if (p_name) {
		found = HtmlUI::StyleComplete::for_name(typed, snapshot);
	} else {
		const String property = row->name->get_text().strip_edges();
		if (property.is_empty()) {
			_complete_close();
			return;
		}
		found = HtmlUI::StyleComplete::for_value(property, typed, snapshot);
	}
	if (found.items.is_empty()) {
		_complete_close();
		return;
	}
	suggestions = found;
	complete_row = p_row;
	complete_name = p_name;
	complete_typed = typed;
	if (!complete_panel) {
		complete_panel = memnew(PanelContainer);
		complete_panel->set_name("Suggestions");
		complete_panel->set_as_top_level(true);
		complete_panel->set_visible(false);
		complete_panel->set_z_index(4000); // Over the rows and the scroll bar.
		complete_panel->add_theme_style_override(SceneStringName(panel), get_theme_stylebox(SceneStringName(panel), SNAME("PopupPanel")));
		add_child(complete_panel);
		complete_tree = memnew(Tree);
		complete_tree->set_columns(2);
		complete_tree->set_hide_root(true);
		complete_tree->set_hide_folding(true);
		complete_tree->set_focus_mode(Control::FOCUS_NONE);
		complete_tree->set_select_mode(Tree::SELECT_ROW);
		complete_tree->set_allow_reselect(true);
		complete_tree->set_column_expand(0, true);
		complete_tree->set_column_expand(1, false);
		complete_tree->connect("item_selected", callable_mp(this, &HtmlUIStylesPane::_complete_clicked));
		complete_panel->add_child(complete_tree);
	}
	complete_tree->clear();
	TreeItem *root = complete_tree->create_item();
	const Color dim = dim_color(this);
	for (int i = 0; i < suggestions.items.size(); i++) {
		const HtmlUI::StyleSuggestion &sg = suggestions.items[i];
		TreeItem *item = complete_tree->create_item(root);
		item->set_text(0, sg.label);
		item->set_text(1, sg.detail);
		item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_custom_color(1, dim);
		item->set_selectable(0, true);
		item->set_selectable(1, true);
		if (sg.has_color) {
			Ref<Image> img = Image::create_empty(12, 12, false, Image::FORMAT_RGBA8);
			img->fill(sg.color);
			item->set_icon(0, ImageTexture::create_from_image(img));
		}
	}
	// The detail column (a variable's value) is as wide as the widest, within reason.
	float detail_width = 0;
	const Ref<Font> list_font = complete_tree->get_theme_font(SceneStringName(font));
	const int list_font_size = complete_tree->get_theme_font_size(SceneStringName(font_size));
	for (const HtmlUI::StyleSuggestion &sg : suggestions.items) {
		detail_width = MAX(detail_width, list_font->get_string_size(sg.detail, HORIZONTAL_ALIGNMENT_LEFT, -1, list_font_size).x);
	}
	complete_tree->set_column_custom_minimum_width(1, int(MIN(detail_width + 12 * EDSCALE, 200 * EDSCALE)));
	const int shown = MIN(suggestions.items.size(), 8);
	const float row_h = complete_tree->get_theme_font(SceneStringName(font))->get_height(complete_tree->get_theme_font_size(SceneStringName(font_size))) + 6 * EDSCALE;
	complete_panel->set_custom_minimum_size(Size2(MAX(field->get_size().x, 300 * EDSCALE), shown * row_h + 8 * EDSCALE));
	complete_panel->set_size(complete_panel->get_custom_minimum_size());
	field->set_completion_open(true);
	if (field->is_inside_tree()) {
		complete_panel->set_global_position(field->get_global_position() + Vector2(0, field->get_size().y));
	}
	complete_panel->set_visible(true);
	_complete_select(0);
	callable_mp(this, &HtmlUIStylesPane::_complete_fit).call_deferred();
}

// Once the tree has laid its rows out: the list is as tall as its rows (at most eight), not as tall as a guess.
void HtmlUIStylesPane::_complete_fit() {
	if (!complete_panel || !complete_panel->is_visible() || suggestions.items.is_empty() || !complete_tree->get_root()) {
		return;
	}
	TreeItem *last = complete_tree->get_root()->get_child(MIN(suggestions.items.size(), 8) - 1);
	if (!last) {
		return;
	}
	const Rect2 area = complete_tree->get_item_rect(last);
	if (area.size.y <= 0) {
		return;
	}
	const Ref<StyleBox> tree_box = complete_tree->get_theme_stylebox(SceneStringName(panel));
	const Ref<StyleBox> panel_box = complete_panel->get_theme_stylebox(SceneStringName(panel));
	const float height = area.position.y + area.size.y + (tree_box.is_valid() ? tree_box->get_minimum_size().y : 0) + (panel_box.is_valid() ? panel_box->get_minimum_size().y : 0);
	complete_panel->set_custom_minimum_size(Size2(complete_panel->get_custom_minimum_size().x, height));
	complete_panel->set_size(Size2(complete_panel->get_size().x, height));
}

void HtmlUIStylesPane::_complete_close() {
	if (HtmlUIStyleField *field = _complete_field()) {
		field->set_completion_open(false);
	}
	if (complete_panel) {
		complete_panel->set_visible(false);
	}
	suggestions = HtmlUI::StyleSuggestions();
	complete_row = -1;
}

void HtmlUIStylesPane::_complete_select(int p_index) {
	if (!complete_tree || suggestions.items.is_empty()) {
		return;
	}
	complete_selected = CLAMP(p_index, 0, suggestions.items.size() - 1);
	TreeItem *item = complete_tree->get_root()->get_child(complete_selected);
	if (item) {
		// Not a click: select() raises item_selected, which accepts.
		complete_tree->disconnect("item_selected", callable_mp(this, &HtmlUIStylesPane::_complete_clicked));
		item->select(0);
		complete_tree->connect("item_selected", callable_mp(this, &HtmlUIStylesPane::_complete_clicked));
		complete_tree->scroll_to_item(item);
	}
}

// What the list's selected item is written into the field as: the typed word replaced, the rest of the text kept.
bool HtmlUIStylesPane::_complete_accept() {
	HtmlUIStyleField *field = _complete_field();
	if (!field || suggestions.items.is_empty()) {
		return false;
	}
	const HtmlUI::StyleSuggestion &sg = suggestions.items[CLAMP(complete_selected, 0, suggestions.items.size() - 1)];
	const String text = field->get_text();
	const int caret = field->get_caret_column();
	const String head = text.substr(0, suggestions.replace_from) + sg.insert;
	String insert_end = sg.insert;
	int new_caret = head.length();
	if (insert_end.ends_with("()")) {
		new_caret -= 1; // Inside the brackets of a function.
	}
	_complete_close();
	field->set_text(head + text.substr(caret));
	field->set_caret_column(new_caret);
	return true;
}

void HtmlUIStylesPane::_complete_clicked() {
	if (!complete_tree || !complete_tree->get_selected()) {
		return;
	}
	complete_selected = complete_tree->get_selected()->get_index();
	HtmlUIStyleField *field = _complete_field();
	if (_complete_accept() && field) {
		focus(field);
	}
}

void HtmlUIStylesPane::_complete_key(int p_keycode, bool p_shift, int p_row, bool p_name) {
	switch (Key(p_keycode)) {
		case Key::UP:
			_complete_select(complete_selected - 1);
			break;
		case Key::DOWN:
			_complete_select(complete_selected + 1);
			break;
		case Key::PAGEUP:
			_complete_select(complete_selected - 7);
			break;
		case Key::PAGEDOWN:
			_complete_select(complete_selected + 7);
			break;
		case Key::ESCAPE:
			_complete_close();
			break;
		case Key::TAB:
			_complete_accept();
			_field_tabbed(p_shift, p_row, p_name);
			break;
		default: { // Enter: take the item and write the declaration.
			_complete_accept();
			if (p_row >= 0 && p_row < rows.size()) {
				if (p_name) {
					_commit_name(p_row, true);
				} else {
					_commit_value(p_row, true);
				}
			}
		} break;
	}
}

// The rows of the same rule that Tab walks through, by index in `rows`: a row before or after p_row (p_step -1 or 1) of the same rule,
// or -1.
int HtmlUIStylesPane::_neighbour_row(int p_row, int p_step) const {
	const int i = p_row + p_step;
	if (i < 0 || i >= rows.size() || rows[i]->is_new) {
		return -1;
	}
	return String(rows[i]->rule.get("key", String())) == String(rows[p_row]->rule.get("key", String())) ? i : -1;
}

void HtmlUIStylesPane::_field_tabbed(bool p_back, int p_row, bool p_name) {
	if (p_row < 0 || p_row >= rows.size()) {
		return;
	}
	if (complete_row >= 0) {
		_complete_close();
	}
	Row *row = rows[p_row];
	const String rule_key = row->rule.get("key", String());
	if (p_name && !p_back) {
		// The name's turn is over: its value is next. A changed name is written first and the value takes the focus after it.
		if (row->is_new) {
			if (row->name->get_text().strip_edges().is_empty()) {
				return;
			}
			focus(row->value);
			row->value->select_all();
			return;
		}
		_commit_name(p_row, true);
		return;
	}
	if (!p_name && p_back) {
		const bool changed = !row->is_new && row->value->get_text().strip_edges() != row->value->get_committed();
		pending_rule_key = rule_key;
		pending_property = String(row->decl.get("property", String())).to_lower();
		pending_column = 1;
		if (row->is_new || !changed) {
			_apply_pending();
			return;
		}
		_commit_value(p_row, false);
		_apply_pending();
		return;
	}
	if (p_name && p_back) {
		const int prev = _neighbour_row(p_row, -1);
		if (prev < 0) {
			return;
		}
		const bool changed = !row->is_new && row->name->get_text().strip_edges() != row->name->get_committed();
		pending_rule_key = rule_key;
		pending_property = String(rows[prev]->decl.get("property", String())).to_lower();
		pending_column = 2;
		if (changed) {
			_commit_name(p_row, false);
			pending_rule_key = rule_key;
			pending_property = String(rows[prev]->decl.get("property", String())).to_lower();
			pending_column = 2;
		}
		_apply_pending();
		return;
	}
	// A value, forwards: written, then the next declaration's name, or a blank declaration after the last one.
	if (row->is_new) {
		_commit_new(p_row, false);
		return;
	}
	const int next = _neighbour_row(p_row, 1);
	const bool editable_rule = bool(row->rule.get("editable", false));
	pending_rule_key = rule_key;
	if (next >= 0) {
		pending_property = String(rows[next]->decl.get("property", String())).to_lower();
		pending_column = 1;
		pending_new_row = false;
	} else if (editable_rule) {
		pending_new_row = true;
	} else {
		pending_rule_key = String();
		return;
	}
	const bool changed = row->value->get_text().strip_edges() != row->value->get_committed();
	if (changed) {
		_commit_value(p_row, false); // The rebuild after the write takes the focus to the pending place.
	}
	_apply_pending(); // When there was no rebuild (nothing changed, or the write was refused), the focus moves here.
}

void HtmlUIStylesPane::_add_pressed(int p_block) {
	ERR_FAIL_INDEX(p_block, blocks.size());
	Block *b = blocks[p_block];
	// One blank row at a time.
	for (Row *r : rows) {
		if (r->is_new && !r->committed && r->rule == b->rule) {
			focus(r->name);
			return;
		}
	}
	Dictionary blank;
	blank["property"] = String();
	blank["value"] = String();
	blank["important"] = false;
	blank["overridden"] = false;
	blank["disabled"] = false;
	blank["editable"] = true;
	blank["declaration_index"] = -1;
	const int index = _add_row(b, blank, true);
	// The blank row sits before the closing brace, which the rows container already guarantees.
	focus(rows[index]->name);
}

void HtmlUIStylesPane::_location_pressed(const String &p_file, int p_line) {
	emit_signal(SNAME("source_requested"), p_file, p_line);
}

void HtmlUIStylesPane::_new_rule_pressed() {
	for (Block *b : blocks) {
		if (b->is_new_rule) {
			focus(b->selector_field);
			return;
		}
	}
	Dictionary rule;
	rule["key"] = "new-rule";
	rule["kind"] = "link";
	rule["selector"] = new_rule_selector;
	rule["editable"] = true;
	rule["location"] = TTR("new rule");
	rule["decls"] = Array();
	const int b = _add_rule_block(rule, true);
	content->move_child(blocks[b]->box, 0);
	_add_pressed(b);
	focus(blocks[b]->selector_field);
	blocks[b]->selector_field->select_all();
}

// ---- Filter and description ----

void HtmlUIStylesPane::_apply_filter() {
	const String needle = filter->get_text().strip_edges().to_lower();
	HashMap<Control *, bool> block_has_match;
	for (Row *r : rows) {
		const bool show = needle.is_empty() || r->is_new || r->name->get_text().to_lower().contains(needle) || r->value->get_text().to_lower().contains(needle);
		r->line->set_visible(show);
		if (show) {
			block_has_match[r->line->get_parent_control()] = true;
		}
	}
	for (Block *b : blocks) {
		const bool show = needle.is_empty() || b->is_new_rule || b->selector.to_lower().contains(needle) || block_has_match.has(b->rows_parent);
		b->box->set_visible(show);
	}
}

HtmlUIStylesPane::Row *HtmlUIStylesPane::_find_row(const String &p_selector, const String &p_property, bool p_disabled, bool p_inherited) const {
	for (Row *r : rows) {
		if (r->is_new || bool(r->rule.get("inherited", false)) != p_inherited) {
			continue;
		}
		if (String(r->rule.get("selector", String())) == p_selector && String(r->decl.get("property", String())) == p_property && bool(r->decl.get("disabled", false)) == p_disabled) {
			return r;
		}
	}
	return nullptr;
}

// ---- Colour swatches ----

void HtmlUIStylesPane::_ensure_color_popup() {
	if (color_popup) {
		return;
	}
	color_popup = memnew(PopupPanel);
	add_child(color_popup);
	color_picker = memnew(ColorPicker);
	color_picker->set_deferred_mode(true);
	color_picker->set_edit_alpha(true);
	color_popup->add_child(color_picker);
	if (EditorNode::get_singleton() && EditorSettings::get_singleton()) {
		EditorNode::get_singleton()->setup_color_picker(color_picker);
	}
	// A named pick comes first and says which variable, the colour change after it says "write it".
	color_picker->connect("named_color_picked", callable_mp(this, &HtmlUIStylesPane::_color_named_picked));
	color_picker->connect("color_changed", callable_mp(this, &HtmlUIStylesPane::_color_changed));
}

HtmlUIStylesPane::Row *HtmlUIStylesPane::_find_color_row() const {
	for (Row *r : rows) {
		if (!r->is_new && r->swatch && String(r->rule.get("key", String())) == color_rule_key && String(r->decl.get("property", String())) == color_property) {
			return r;
		}
	}
	return nullptr;
}

void HtmlUIStylesPane::_color_swatch_pressed(int p_row, int p_swatch) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	if (p_swatch < 0 || p_swatch >= row->swatches.size()) {
		return;
	}
	ColorPresetButton *button = row->swatches[p_swatch].button;
	color_swatch = p_swatch;
	_ensure_color_popup();
	color_rule_key = row->rule.get("key", String());
	color_property = row->decl.get("property", String());
	color_named_variable = String();
	color_picker->set_pick_color(button->get_preset_color());
	if (button->is_inside_tree()) {
		color_popup->set_position(button->get_screen_position() + Vector2(0, button->get_size().y));
		color_popup->popup();
	}
}

void HtmlUIStylesPane::_color_named_picked(const String &p_name, const Ref<NamedColorSource> &p_source, const Dictionary &p_entry) {
	color_named_variable = p_name;
}

void HtmlUIStylesPane::_color_changed(const Color &p_color) {
	const String variable = color_named_variable;
	color_named_variable = String();
	Row *row = _find_color_row();
	if (!row || !bool(row->rule.get("editable", false))) {
		return;
	}
	if (color_swatch < 0 || color_swatch >= row->swatches.size()) {
		return;
	}
	const Row::Swatch &target = row->swatches[color_swatch];
	String text = EditorStylesheetColors::write_color_in_value(row->decl.get("value", String()), target.begin, target.end, p_color, variable);
	if (bool(row->decl.get("important", false))) {
		text += " !important";
	}
	row->value->set_text(text);
	_commit_value(rows.find(row), false);
}

// ---- Value editors ----

HtmlUIStylesPane::Row *HtmlUIStylesPane::_find_value_row() const {
	for (Row *r : rows) {
		if (!r->is_new && String(r->rule.get("key", String())) == value_rule_key && String(r->decl.get("property", String())) == value_property) {
			return r;
		}
	}
	return nullptr;
}

void HtmlUIStylesPane::_value_editor_pressed(int p_row, int p_span) {
	ERR_FAIL_INDEX(p_row, rows.size());
	Row *row = rows[p_row];
	const String value = row->decl.get("value", String());
	const Vector<HtmlUI::ValueEditors::Span> spans = HtmlUI::ValueEditors::find(row->decl.get("property", String()), value);
	ERR_FAIL_INDEX(p_span, spans.size());
	if (!value_popup) {
		value_popup = memnew(HtmlUIValueEditorPopup);
		add_child(value_popup);
		value_popup->connect("value_changed", callable_mp(this, &HtmlUIStylesPane::_value_editor_changed));
	}
	value_rule_key = row->rule.get("key", String());
	value_property = row->decl.get("property", String());
	value_span = p_span;
	value_text = value;
	const HtmlUI::ValueEditors::Span span = spans[p_span];
	if (!value_popup->edit(span.kind, value_property, value.substr(span.begin, span.end - span.begin), row->rule.get("file", String()))) {
		return;
	}
	Button *button = p_span < row->value_buttons.size() ? row->value_buttons[p_span] : nullptr;
	if (button && button->is_inside_tree()) {
		// Below the button, or above it when the editor would not fit under it; inside the screen either way.
		const Size2i size = value_popup->get_contents_minimum_size();
		const Rect2i screen = DisplayServer::get_singleton()->screen_get_usable_rect(get_window()->get_current_screen());
		const Point2i below = Point2i(button->get_screen_position()) + Point2i(0, int(button->get_size().y));
		Point2i at = below;
		if (at.y + size.y > screen.get_end().y) {
			at.y = Point2i(button->get_screen_position()).y - size.y;
		}
		at.x = CLAMP(at.x, screen.position.x, MAX(screen.position.x, screen.get_end().x - size.x));
		at.y = MAX(at.y, screen.position.y);
		value_popup->set_position(at);
		value_popup->popup();
	}
}

void HtmlUIStylesPane::_value_editor_changed(const String &p_text) {
	Row *row = _find_value_row();
	if (!row || !bool(row->rule.get("editable", false))) {
		return;
	}
	const Vector<HtmlUI::ValueEditors::Span> spans = HtmlUI::ValueEditors::find(value_property, value_text);
	if (value_span >= spans.size()) {
		return;
	}
	value_text = HtmlUI::ValueEditors::replace(value_text, spans[value_span], p_text);
	String text = value_text;
	if (bool(row->decl.get("important", false))) {
		text += " !important";
	}
	row->value->set_text(text);
	_commit_value(rows.find(row), false);
}

// After the rows were rebuilt: the editor goes on with the declaration's new text, or closes when it is gone.
void HtmlUIStylesPane::_refresh_value_popup() {
	if (!value_popup || value_rule_key.is_empty()) {
		return;
	}
	Row *row = _find_value_row();
	if (!row) {
		value_popup->hide();
		value_rule_key = String();
		return;
	}
	value_text = row->decl.get("value", String());
	if (value_span >= HtmlUI::ValueEditors::find(value_property, value_text).size()) {
		value_popup->hide();
		value_rule_key = String();
	}
}

int HtmlUIStylesPane::test_value_editor_count(const String &p_selector, const String &p_property, bool p_inherited) const {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	return r ? r->value_buttons.size() : -1;
}

HtmlUIValueEditorPopup *HtmlUIStylesPane::test_open_value_editor(const String &p_selector, const String &p_property, int p_index, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r || p_index < 0 || p_index >= r->value_buttons.size()) {
		return nullptr;
	}
	_value_editor_pressed(rows.find(r), p_index);
	return value_popup;
}

bool HtmlUIStylesPane::test_pick_color(const String &p_selector, const String &p_property, const Color &p_color, const String &p_variable, int p_swatch) {
	Row *r = _find_row(p_selector, p_property);
	if (!r || p_swatch < 0 || p_swatch >= r->swatches.size()) {
		return false;
	}
	_color_swatch_pressed(rows.find(r), p_swatch);
	if (!p_variable.is_empty()) {
		color_picker->emit_signal(SNAME("named_color_picked"), p_variable, Variant(), Dictionary());
	}
	color_picker->emit_signal(SNAME("color_changed"), p_color);
	return true;
}

bool HtmlUIStylesPane::test_get_swatch(const String &p_selector, const String &p_property, Color &r_color, int p_swatch) const {
	Row *r = _find_row(p_selector, p_property);
	if (!r || p_swatch < 0 || p_swatch >= r->swatches.size()) {
		return false;
	}
	r_color = r->swatches[p_swatch].button->get_preset_color();
	return true;
}

int HtmlUIStylesPane::test_get_swatch_count(const String &p_selector, const String &p_property) const {
	Row *r = _find_row(p_selector, p_property);
	return r ? r->swatches.size() : 0;
}

bool HtmlUIStylesPane::reveal_rule(const String &p_key) {
	Block *b = _block_for_key(p_key);
	if (!b) {
		return false;
	}
	revealed_key = p_key;
	// After this frame's layout (the tab may only just have been shown), then a flash that fades.
	callable_mp(scroll, &ScrollContainer::ensure_control_visible).call_deferred(b->box);
	b->box->set_modulate(Color(1.0, 0.95, 0.55));
	Ref<Tween> tween = create_tween();
	tween->tween_property(b->box, NodePath("modulate"), Color(1, 1, 1), 0.9);
	return true;
}

Vector<String> HtmlUIStylesPane::describe_rules() const {
	Vector<String> out;
	for (const Block *b : blocks) {
		if (b->is_new_rule) {
			continue;
		}
		int n = 0;
		for (const Row *r : rows) {
			n += r->rule.get("key", String()) == b->rule.get("key", String()) && !r->is_new ? 1 : 0;
		}
		out.push_back(vformat("%s | %s | %d%s", b->selector, String(b->rule.get("location", String())), n, bool(b->rule.get("inherited", false)) ? " inherited" : ""));
	}
	return out;
}

Vector<String> HtmlUIStylesPane::describe_rows() const {
	Vector<String> out;
	for (const Row *r : rows) {
		if (r->is_new) {
			continue;
		}
		String flags;
		if (bool(r->decl.get("overridden", false)) && !bool(r->decl.get("disabled", false))) {
			flags += " struck";
		}
		if (bool(r->decl.get("invalid", false)) && !bool(r->decl.get("disabled", false))) {
			flags += " invalid";
			if (r->line && r->line->find_child("InvalidMark", false, false)) {
				flags += " marked";
			}
		}
		if (bool(r->decl.get("disabled", false))) {
			flags += " off";
		}
		if (String(r->rule.get("kind", String())) == "ua") {
			flags += " ua";
		}
		out.push_back(vformat("%s | %s: %s |%s", String(r->rule.get("selector", String())), r->name->get_text(), r->value->get_text(), flags));
	}
	return out;
}

Vector<String> HtmlUIStylesPane::test_type(const String &p_selector, const String &p_property, bool p_name, const String &p_text, bool p_inherited) {
	Vector<String> out;
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return out;
	}
	HtmlUIStyleField *field = p_name ? r->name : r->value;
	field->set_text(p_text);
	field->set_caret_column(p_text.length());
	_complete_open(rows.find(r), p_name);
	if (!test_complete_open()) {
		return out;
	}
	for (const HtmlUI::StyleSuggestion &sg : suggestions.items) {
		out.push_back(sg.label);
	}
	return out;
}

bool HtmlUIStylesPane::test_complete_open() const {
	return complete_panel && complete_panel->is_visible();
}

bool HtmlUIStylesPane::test_complete_move(int p_step) {
	if (!test_complete_open()) {
		return false;
	}
	_complete_select(complete_selected + p_step);
	return true;
}

bool HtmlUIStylesPane::test_complete_accept() {
	return test_complete_open() && _complete_accept();
}

bool HtmlUIStylesPane::test_tab(const String &p_selector, const String &p_property, bool p_name, bool p_back, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	_field_tabbed(p_back, rows.find(r), p_name);
	return true;
}

bool HtmlUIStylesPane::test_key(const String &p_selector, const String &p_property, bool p_name, Key p_key, bool p_shift, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	HtmlUIStyleField *field = p_name ? r->name : r->value;
	if (!field->has_focus()) {
		focus(field);
	}
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_shift_pressed(p_shift);
	k->set_pressed(true);
	field->gui_input(k);
	return true;
}

bool HtmlUIStylesPane::test_set_field(const String &p_selector, const String &p_property, bool p_name, const String &p_text, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	(p_name ? r->name : r->value)->set_text(p_text);
	return true;
}

String HtmlUIStylesPane::test_get_field(const String &p_selector, const String &p_property, bool p_name, bool p_inherited) const {
	const Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return String();
	}
	return p_name ? r->name->get_text() : r->value->get_text();
}

String HtmlUIStylesPane::test_get_focus() const {
	for (const Row *r : rows) {
		const String selector = r->rule.get("selector", String());
		if (r->name->has_focus()) {
			return vformat("%s | %s | name", selector, r->is_new ? String("(new)") : r->name->get_text());
		}
		if (r->value->has_focus()) {
			return vformat("%s | %s | value", selector, r->is_new ? String("(new)") : r->name->get_text());
		}
	}
	return String();
}

Vector<String> HtmlUIStylesPane::test_get_conditions(const String &p_selector, bool p_inherited) const {
	Vector<String> out;
	for (const Block *b : blocks) {
		if (b->selector == p_selector && bool(b->rule.get("inherited", false)) == p_inherited) {
			for (const Variant &c : Array(b->rule.get("conditions", Array()))) {
				out.push_back(c);
			}
			break;
		}
	}
	return out;
}

bool HtmlUIStylesPane::test_set_value(const String &p_selector, const String &p_property, const String &p_value, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	r->value->set_text(p_value);
	_commit_value(rows.find(r), true);
	return true;
}

bool HtmlUIStylesPane::test_set_name(const String &p_selector, const String &p_property, const String &p_name, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	r->name->set_text(p_name);
	_commit_name(rows.find(r), false);
	return true;
}

bool HtmlUIStylesPane::test_toggle(const String &p_selector, const String &p_property, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	bool was_disabled = false;
	if (!r) {
		r = _find_row(p_selector, p_property, true, p_inherited);
		was_disabled = true;
	}
	if (!r) {
		return false;
	}
	r->check->set_pressed(was_disabled); // Emits toggled.
	return true;
}

bool HtmlUIStylesPane::test_remove(const String &p_selector, const String &p_property, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	_remove_row(rows.find(r));
	return true;
}

bool HtmlUIStylesPane::test_step(const String &p_selector, const String &p_property, double p_amount, bool p_inherited) {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	if (!r) {
		return false;
	}
	return r->value->step(p_amount);
}

String HtmlUIStylesPane::test_get_tooltip(const String &p_selector, const String &p_property, bool p_inherited) const {
	Row *r = _find_row(p_selector, p_property, false, p_inherited);
	return r ? r->name->get_tooltip_text() : String();
}

String HtmlUIStylesPane::test_copy_rule(const String &p_selector, bool p_inherited) {
	for (int b = 0; b < blocks.size(); b++) {
		if (String(blocks[b]->rule.get("selector", String())) == p_selector && !blocks[b]->is_new_rule && bool(blocks[b]->rule.get("inherited", false)) == p_inherited) {
			_copy_rule(b);
			return HtmlUI::StyleTools::rule_text(blocks[b]->rule);
		}
	}
	return String();
}

String HtmlUIStylesPane::test_copy_all() {
	_copy_all();
	return HtmlUI::StyleTools::own_declarations_text(sections);
}

bool HtmlUIStylesPane::test_add(const String &p_selector, const String &p_name, const String &p_value, bool p_inherited) {
	for (int b = 0; b < blocks.size(); b++) {
		if (String(blocks[b]->rule.get("selector", String())) == p_selector && !blocks[b]->is_new_rule && bool(blocks[b]->rule.get("inherited", false)) == p_inherited) {
			_add_pressed(b);
			Row *r = rows[rows.size() - 1];
			r->name->set_text(p_name);
			r->value->set_text(p_value);
			_commit_new(rows.size() - 1, false);
			return true;
		}
	}
	return false;
}

bool HtmlUIStylesPane::test_new_rule(const String &p_selector, const String &p_name, const String &p_value) {
	_new_rule_pressed();
	for (int b = 0; b < blocks.size(); b++) {
		if (blocks[b]->is_new_rule) {
			blocks[b]->selector_field->set_text(p_selector);
			Row *r = rows[rows.size() - 1];
			r->name->set_text(p_name);
			r->value->set_text(p_value);
			_commit_new(rows.size() - 1, false);
			return true;
		}
	}
	return false;
}
