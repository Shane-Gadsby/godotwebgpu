/**************************************************************************/
/*  html_code_hover.cpp                                                   */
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

#include "html_code_hover.h"

#include "editor_html_language.h"
#include "html_code_colors.h"
#include "html_code_editor.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/popup.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box.h"

using namespace HtmlUI;

HtmlCodeHover::HtmlCodeHover() {
	pending = Point2i(-1, -1);
	pointer = Point2i(-1, -1);
}

void HtmlCodeHover::_bind_methods() {
}

HtmlCodeHover *HtmlCodeHover::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlCodeEditor *editor = Object::cast_to<HtmlCodeEditor>(p_edit->get_child(i, true));
		if (editor) {
			for (int j = 0; j < editor->get_child_count(true); j++) {
				HtmlCodeHover *hover = Object::cast_to<HtmlCodeHover>(editor->get_child(j, true));
				if (hover) {
					return hover;
				}
			}
		}
	}
	return nullptr;
}

HtmlCodeHover *HtmlCodeHover::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	ERR_FAIL_NULL_V(p_owner, nullptr);
	ERR_FAIL_NULL_V(p_edit, nullptr);
	HtmlCodeHover *hover = get_for(p_edit);
	if (!hover) {
		hover = memnew(HtmlCodeHover);
		p_owner->add_child(hover, false, Node::INTERNAL_MODE_FRONT);
		hover->_attach(p_owner, p_edit);
	}
	return hover;
}

void HtmlCodeHover::register_shortcut() {
	// Ctrl+F1 and not Ctrl+Q (IntelliJ's own Quick Documentation key): Ctrl+Q is Quit on Windows and Linux, and a code editor that
	// takes it first made Quit stop working while the caret was in an .html or .css file. Ctrl+Q can still be bound in the Editor
	// Settings' shortcuts, which is then the user's choice.
	ED_SHORTCUT_ARRAY("html_ui/quick_documentation", TTRC("Quick Documentation"), { int32_t(KeyModifierMask::CTRL | Key::F1) });
}

void HtmlCodeHover::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	timer = memnew(Timer);
	timer->set_one_shot(true);
	timer->set_wait_time(0.5);
	add_child(timer, false, Node::INTERNAL_MODE_FRONT);
	timer->connect("timeout", callable_mp(this, &HtmlCodeHover::_timer_timeout));
	leave_timer = memnew(Timer);
	leave_timer->set_one_shot(true);
	leave_timer->set_wait_time(0.3);
	add_child(leave_timer, false, Node::INTERNAL_MODE_FRONT);
	leave_timer->connect("timeout", callable_mp(this, &HtmlCodeHover::_leave_timeout));
	edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlCodeHover::_gui_input));
	edit->connect(SceneStringName(mouse_exited), callable_mp(this, &HtmlCodeHover::_mouse_exited));
	edit->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlCodeHover::_focus_exited));
	edit->connect(SNAME("caret_changed"), callable_mp(this, &HtmlCodeHover::_caret_changed));
	edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlCodeHover::_text_changed));
}

void HtmlCodeHover::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_EXIT_TREE: {
			if (popup && popup->is_visible()) {
				popup->hide();
			}
		} break;
	}
}

double HtmlCodeHover::_get_delay() const {
	if (delay >= 0.0) {
		return delay;
	}
	return MAX(0.05, GLOBAL_GET_CACHED(double, "gui/timers/tooltip_delay_sec"));
}

bool HtmlCodeHover::_is_wanted() const {
	if (!owner || !owner->is_active() || !edit || !edit->is_visible_in_tree()) {
		return false;
	}
	// The swatches and the contrast warning have a tooltip of their own: it goes first.
	const HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	return !(colors && !colors->get_hover_tooltip().is_empty());
}

Point2i HtmlCodeHover::_line_column_at(const Point2 &p_position) const {
	const Point2i at = edit->get_line_column_at_pos(Point2i(p_position), false, false);
	if (at.x < 0 || at.y < 0) {
		return Point2i(-1, -1);
	}
	return at;
}

bool HtmlCodeHover::_inside_card(const Point2i &p_line_column) const {
	return card_line == p_line_column.y && p_line_column.x >= card_column_begin && p_line_column.x < card_column_end;
}

// ---- Input ----

void HtmlCodeHover::_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed()) {
		const EditorSettings *settings = EditorSettings::get_singleton();
		if (owner && owner->is_active() && settings && settings->has_shortcut("html_ui/quick_documentation") && settings->is_shortcut("html_ui/quick_documentation", key)) {
			if (is_showing() && sticky) {
				hide_card();
			} else {
				show_at_caret();
			}
			edit->accept_event();
			return;
		}
		switch (key->get_keycode()) {
			case Key::CTRL:
			case Key::SHIFT:
			case Key::ALT:
			case Key::META:
				return; // Holding a modifier is not typing.
			default:
				break;
		}
		hide_card();
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		if (button->is_pressed()) {
			hide_card();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		leave_timer->stop();
		if (sticky) {
			return;
		}
		pointer_position = motion->get_position();
		const Point2i at = _line_column_at(pointer_position);
		if (at == pointer && (is_pending() || is_showing())) {
			return;
		}
		pointer = at;
		if (is_showing() && _inside_card(at)) {
			return;
		}
		hide_card();
		if (at.x >= 0 && _is_wanted()) {
			pending = at;
			timer->start(_get_delay());
		}
	}
}

void HtmlCodeHover::_timer_timeout() {
	if (!is_pending() || !_is_wanted() || sticky) {
		pending = Point2i(-1, -1);
		return;
	}
	const Point2i at = pending;
	pending = Point2i(-1, -1);
	// The pointer is still there: the popup opens just under it.
	show_at(at.y, at.x, pointer_position + Point2(0, edit->get_line_height() / 2.0 + 6));
}

void HtmlCodeHover::_mouse_exited() {
	// Into the popup is also out of the text: the popup's own entered signal stops the clock.
	if (is_showing() && !sticky) {
		leave_timer->start();
	}
	pending = Point2i(-1, -1);
	timer->stop();
}

void HtmlCodeHover::_leave_timeout() {
	if (!popup_hovered && !sticky) {
		hide_card();
	}
}

void HtmlCodeHover::_caret_changed() {
	// The signal is deferred: the caret that asked for the card may be announced after it opened.
	if (sticky && (edit->get_caret_line() != card_caret.y || edit->get_caret_column() != card_caret.x)) {
		hide_card();
	}
}

void HtmlCodeHover::_focus_exited() {
	hide_card();
}

void HtmlCodeHover::_text_changed() {
	hide_card();
}

void HtmlCodeHover::_popup_mouse_entered() {
	popup_hovered = true;
	leave_timer->stop();
}

void HtmlCodeHover::_popup_mouse_exited() {
	popup_hovered = false;
	if (!sticky) {
		hide_card();
	}
}

void HtmlCodeHover::_meta_clicked(const Variant &p_meta) {
	const String url = p_meta;
	if (url.begins_with("https://")) {
		OS::get_singleton()->shell_open(url);
	}
}

// ---- The popup ----

void HtmlCodeHover::_ensure_popup() {
	if (popup) {
		return;
	}
	popup = memnew(PopupPanel);
	popup->set_theme_type_variation("TooltipPanel");
	// Not a popup window: it must not take the keyboard from the text, and a click outside it goes to what is under the click.
	popup->set_flag(Window::FLAG_POPUP, false);
	popup->set_flag(Window::FLAG_NO_FOCUS, true);
	popup->set_flag(Window::FLAG_TRANSPARENT, false);
	label = memnew(RichTextLabel);
	label->set_use_bbcode(true);
	label->set_fit_content(true);
	label->set_context_menu_enabled(false);
	label->set_selection_enabled(false);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->connect("meta_clicked", callable_mp(this, &HtmlCodeHover::_meta_clicked));
	// In a container, as the editor's own tooltips are: a popup sizes a Control child to its own size, a container gives it its minimum.
	box = memnew(VBoxContainer);
	box->add_child(label);
	popup->add_child(box);
	add_child(popup, false, Node::INTERNAL_MODE_FRONT);
	popup->connect("mouse_entered", callable_mp(this, &HtmlCodeHover::_popup_mouse_entered));
	popup->connect("mouse_exited", callable_mp(this, &HtmlCodeHover::_popup_mouse_exited));
}

LangHoverContext HtmlCodeHover::_make_context(const Ref<LangDocument> &p_document) {
	LangHoverContext context;
	if (snapshot_override.is_valid()) {
		context.snapshot = snapshot_override;
	} else if (EditorHtmlLanguage::get_singleton()) {
		context.snapshot = EditorHtmlLanguage::get_singleton()->get_snapshot();
	}
	// The project's variables with this document's own in place of its older copy in the index.
	const uint64_t generation = context.snapshot.is_valid() ? context.snapshot->get_generation() : 0;
	if (!variables_valid || variables_generation != generation || variables_document != (uint64_t)p_document->get_instance_id()) {
		variables = context.snapshot.is_valid() ? context.snapshot->get_variable_index() : StylesheetVariableIndex();
		variables.set_file(p_document->get_variables());
		variables.resolve();
		variables_generation = generation;
		variables_document = p_document->get_instance_id();
		variables_valid = true;
	}
	context.variables = &variables;
	return context;
}

void HtmlCodeHover::_place_popup(const Point2 &p_anchor) {
	const float scale = edit->get_theme_default_font_size() / 14.0f;
	const float width = MAX(300.0f, 440.0f * scale);
	// The label wraps at the width, and needs one to know its height: it is laid out here, not at the next frame, so the popup opens
	// at its size.
	label->set_custom_maximum_size(Size2(width, -1));
	const Ref<StyleBox> panel = popup->get_theme_stylebox(SceneStringName(panel));
	const Size2 panel_margin = panel.is_valid() ? panel->get_minimum_size() : Size2();
	label->set_size(Size2(width - panel_margin.x, 1));
	const Size2 content = label->get_minimum_size();
	const Size2i size = Size2i(Math::ceil(MIN(width, content.x + panel_margin.x)), Math::ceil(content.y + panel_margin.y));
	popup->set_size(size);
	// The container sorted its child when the label had no text, and the label's own minimum size lags: it is given the size just measured.
	label->set_custom_minimum_size(Size2(size) - panel_margin);
	box->call(SNAME("queue_sort"));
	Point2 at = edit->get_global_position() + p_anchor;
	popup->popup_on_parent(Rect2i(Point2i(at), size));
	// Keep it inside the window.
	Window *window = edit->get_window();
	if (window) {
		const Size2i bounds = window->get_size();
		if (at.x + size.x > bounds.x) {
			at.x = MAX(0, bounds.x - size.x);
		}
		if (at.y + size.y > bounds.y) {
			// Above the line instead.
			at.y = MAX(0.0f, edit->get_global_position().y + p_anchor.y - size.y - edit->get_line_height() - 12);
		}
		popup->popup_on_parent(Rect2i(Point2i(at), size));
	}
}

bool HtmlCodeHover::_show_card(const LangHoverCard &p_card, const Ref<LangDocument> &p_document, const Point2 &p_anchor, bool p_sticky) {
	if (p_card.is_empty()) {
		hide_card();
		return false;
	}
	_ensure_popup();
	card = p_card;
	sticky = p_sticky;
	const LangPosition begin = p_document->get_lines().position_at(p_card.range.begin);
	const LangPosition end = p_document->get_lines().position_at(p_card.range.end);
	card_line = begin.line;
	card_column_begin = begin.column;
	card_column_end = end.line == begin.line ? end.column : edit->get_line(begin.line).length();
	label->set_text(card.to_bbcode());
	_place_popup(p_anchor);
	return true;
}

bool HtmlCodeHover::show_at(int p_line, int p_column, const Point2 &p_anchor) {
	if (!owner || !owner->is_active() || p_line < 0 || p_line >= edit->get_line_count()) {
		return false;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_null()) {
		return false;
	}
	const int offset = doc->get_lines().offset_at(LangPosition{ p_line, p_column }, doc->get_text());
	const LangHoverCard found = LangHover::at_character(doc, offset, _make_context(doc));
	Point2 anchor = p_anchor;
	if (anchor.x < 0) {
		const Rect2i r = edit->get_rect_at_line_column(p_line, p_column);
		anchor = Point2(r.position.x, r.position.y + r.size.y + 4);
	}
	return _show_card(found, doc, anchor, false);
}

bool HtmlCodeHover::show_at_caret() {
	if (!owner || !owner->is_active()) {
		return false;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_null()) {
		return false;
	}
	const int offset = doc->get_lines().offset_at(LangPosition{ edit->get_caret_line(), edit->get_caret_column() }, doc->get_text());
	const LangHoverCard found = LangHover::at_caret(doc, offset, _make_context(doc));
	const Point2 caret = edit->get_caret_draw_pos();
	const bool shown = _show_card(found, doc, Point2(caret.x, caret.y + 6), true);
	card_caret = Point2i(edit->get_caret_column(), edit->get_caret_line());
	return shown;
}

void HtmlCodeHover::hide_card() {
	if (timer) {
		timer->stop();
	}
	pending = Point2i(-1, -1);
	sticky = false;
	card = LangHoverCard();
	card_line = -1;
	if (popup && popup->is_visible()) {
		popup->hide();
	}
	popup_hovered = false;
}

bool HtmlCodeHover::is_showing() const {
	return popup && popup->is_visible() && !card.is_empty();
}

String HtmlCodeHover::get_shown_text() const {
	return label && is_showing() ? label->get_parsed_text() : String();
}

Rect2 HtmlCodeHover::get_popup_rect() const {
	if (!is_showing()) {
		return Rect2();
	}
	return Rect2(Point2(popup->get_position()) - edit->get_global_position(), Size2(popup->get_size()));
}
