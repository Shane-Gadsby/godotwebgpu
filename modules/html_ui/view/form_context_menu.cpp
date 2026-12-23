/**************************************************************************/
/*  form_context_menu.cpp                                                 */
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

// The context menu of a text field (task 633): Undo, Redo, Cut, Copy, Paste and Select All on a right click, the keyboard's Menu key and a
// long press, as a part of the field (`::-godot-context-menu`, rows `::-godot-context-item`, `::-godot-context-separator`) in the top layer,
// so the page themes it with CSS. See view/form_controls.h.

#include "form_controls.h"
#include "html_view.h"

#include "core/os/os.h"

namespace HtmlUI {

namespace {

const StringName &context_menu_tag() {
	static const StringName tag("-godot-pe-context-menu");
	return tag;
}

const StringName &context_item_tag() {
	static const StringName tag("-godot-pe-context-item");
	return tag;
}

bool menu_field_disabled(const Dom &p_dom, NodeId p_node) {
	return (p_dom.get(p_node).state & STATE_DISABLED) || p_dom.has_attribute(p_node, SNAME("disabled"));
}

bool menu_field_readonly(const Dom &p_dom, NodeId p_node) {
	return p_dom.has_attribute(p_node, SNAME("readonly"));
}

bool menu_field_password(const Dom &p_dom, NodeId p_node) {
	if (p_dom.get(p_node).tag != SNAME("input")) {
		return false;
	}
	const String *type = p_dom.get_attribute(p_node, SNAME("type"));
	return type && type->strip_edges().to_lower() == "password";
}

// This many ms after a paste began, the text that arrived is pasted whatever it is.
constexpr uint64_t MENU_PASTE_WAIT_MS = 700;
constexpr uint64_t MENU_PASTE_POLL_MS = 50;

} // namespace

NodeId FormControls::context_menu_part(const Dom &p_dom, NodeId p_host) {
	for (NodeId c = p_dom.get(p_host).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).internal && p_dom.get(c).tag == context_menu_tag()) {
			return c;
		}
	}
	return INVALID_NODE;
}

bool FormControls::context_menu_is_open(const HtmlView &p_view) const {
	return p_view.rare.is_made() && p_view.rare->context_menu.field != INVALID_NODE;
}

NodeId FormControls::context_menu_field(const HtmlView &p_view) const {
	return context_menu_is_open(p_view) ? p_view.rare->context_menu.field : INVALID_NODE;
}

bool FormControls::context_menu_owns(const HtmlView &p_view, NodeId p_node) const {
	if (!context_menu_is_open(p_view)) {
		return false;
	}
	const Dom &dom = p_view.dom;
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
		if (dom.get(n).internal && dom.get(n).tag == context_menu_tag()) {
			return true;
		}
	}
	return false;
}

NodeId FormControls::_menu_row_of(const Dom &p_dom, NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n); n = p_dom.get(n).parent) {
		if (p_dom.get(n).internal && p_dom.get(n).tag == context_item_tag()) {
			return n;
		}
		if (p_dom.get(n).internal && p_dom.get(n).tag == context_menu_tag()) {
			break;
		}
	}
	return INVALID_NODE;
}

void FormControls::set_async_clipboard_for_test(HtmlView &p_view, bool p_async) {
	p_view.rare.make().context_menu.async_clipboard = p_async ? 1 : 0;
}

// What each item can do now: Cut and Copy need a selection (and not a password), Cut and Paste an editable field, Paste something on the
// clipboard (on the web the clipboard cannot be asked without waiting, so Paste is on), Undo and Redo a step to go to.
void FormControls::_menu_enabled(HtmlView &p_view, NodeId p_field, bool &r_undo, bool &r_redo, bool &r_cut, bool &r_copy, bool &r_paste, bool &r_all) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_field);
	const String value = _get_text_value(dom, p_field);
	const int len = value.length();
	const int lo = MIN(CLAMP(st.caret, 0, len), CLAMP(st.anchor, 0, len));
	const int hi = MAX(CLAMP(st.caret, 0, len), CLAMP(st.anchor, 0, len));
	const bool readonly = menu_field_readonly(dom, p_field);
	const bool password = menu_field_password(dom, p_field);
	const ContextMenuState &m = p_view.rare.make().context_menu;
	const bool async = m.async_clipboard >= 0 ? m.async_clipboard == 1 : OS::get_singleton()->has_feature("web");
	r_undo = !readonly && !st.undo.is_empty();
	r_redo = !readonly && !st.redo.is_empty();
	r_cut = !readonly && !password && lo != hi;
	r_copy = !password && lo != hi;
	r_paste = !readonly && (async || !clipboard_read().is_empty());
	r_all = len > 0;
}

// The items are rows made when the menu opens, with what they can do then (`aria-disabled="true"` on one that cannot: the page greys it).
// A touch menu is a bar: only what can be done, no history.
void FormControls::_menu_build(HtmlView &p_view, NodeId p_field, const String &p_pointer) {
	Dom &dom = p_view.dom;
	bool undo = false, redo = false, cut = false, copy = false, paste = false, all = false;
	_menu_enabled(p_view, p_field, undo, redo, cut, copy, paste, all);
	const bool touch = p_pointer == "touch";
	const bool readonly = menu_field_readonly(dom, p_field);
	const NodeId menu = dom.create_internal(p_field, context_menu_tag());
	dom.top_layer_add(menu);
	dom.set_attribute(menu, SNAME("role"), "menu");
	dom.set_attribute(menu, SNAME("data-godot-pointer"), p_pointer);
	auto add = [&](const char *p_action, const String &p_label, bool p_enabled) {
		if (touch && !p_enabled) {
			return;
		}
		const NodeId row = dom.create_internal(menu, context_item_tag());
		dom.set_attribute(row, SNAME("data-godot-action"), p_action);
		dom.set_attribute(row, SNAME("data-godot-pointer"), p_pointer);
		dom.set_attribute(row, SNAME("role"), "menuitem");
		if (!p_enabled) {
			dom.set_attribute(row, SNAME("aria-disabled"), "true");
		}
		const NodeId text = dom.create_text(p_label);
		dom.get_mut(text).internal = true;
		dom.append_child(row, text);
	};
	if (!touch && !readonly) {
		add("undo", p_view.atr(ETR("Undo")), undo);
		add("redo", p_view.atr(ETR("Redo")), redo);
		const NodeId sep = dom.create_internal(menu, SNAME("-godot-pe-context-separator"));
		dom.set_attribute(sep, SNAME("role"), "separator");
	}
	add("cut", p_view.atr(ETR("Cut")), cut);
	add("copy", p_view.atr(ETR("Copy")), copy);
	add("paste", p_view.atr(ETR("Paste")), paste);
	add("select-all", p_view.atr(ETR("Select All")), all);
}

bool FormControls::context_menu_show(HtmlView &p_view, NodeId p_target, const Vector2 &p_pos, const String &p_pointer) {
	Dom &dom = p_view.dom;
	if (p_target == INVALID_NODE || !dom.is_alive(p_target)) {
		return false;
	}
	NodeId field = INVALID_NODE;
	for (NodeId n = p_target; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (is_text_field(dom, n)) {
			field = n;
			break;
		}
	}
	if (field == INVALID_NODE || menu_field_disabled(dom, field)) {
		return false;
	}
	const String *off = dom.get_attribute(field, SNAME("data-godot-context-menu"));
	if (off && off->strip_edges().to_lower() == "off") {
		return false;
	}
	context_menu_close(p_view);
	close_popup(p_view);
	if (!p_view._alive(p_view.focused) || p_view.focused.id != field) {
		p_view.focus_node(field, p_pointer == "keyboard" || p_pointer == "gamepad");
	}
	if (p_pointer == "mouse" || p_pointer == "touch") {
		// A press outside the selection puts the caret there first (what the menu then does is about the place that was pressed).
		NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(field);
		if (it) {
			State &st = _state(dom, field);
			const int len = _get_text_value(dom, field).length();
			const int idx = MIN(len, _index_at(st, p_pos + p_view._scroll_of_ancestors(it->value)));
			if (idx < MIN(st.caret, st.anchor) || idx > MAX(st.caret, st.anchor)) {
				_set_caret(p_view, field, st, idx, false);
			}
		}
	}
	ContextMenuState &m = p_view.rare.make().context_menu;
	m.field = field;
	m.generation = dom.get(field).generation;
	m.highlight = INVALID_NODE;
	m.anchor = p_pos;
	m.pointer = p_pointer;
	_menu_build(p_view, field, p_pointer);
	if (p_pointer == "keyboard" || p_pointer == "gamepad") {
		_menu_move(p_view, 1, true); // the first item that can be chosen has the highlight, so Enter or A does something
	}
	p_view._ui_sound(ComputedStyle::SOUND_OPEN, field);
	p_view.queue_update();
	return true;
}

void FormControls::context_menu_close(HtmlView &p_view) {
	if (!context_menu_is_open(p_view)) {
		return;
	}
	Dom &dom = p_view.dom;
	ContextMenuState &m = p_view.rare->context_menu;
	const NodeId field = m.field;
	const bool alive = dom.is_alive(field, m.generation);
	m.field = INVALID_NODE;
	m.highlight = INVALID_NODE;
	if (alive) {
		const NodeId part = context_menu_part(dom, field);
		if (part != INVALID_NODE) {
			p_view.notify_subtree_removed(part);
			dom.destroy_subtree(part);
		}
		p_view._ui_sound(ComputedStyle::SOUND_CLOSE, field);
	}
	p_view.queue_update();
}

void FormControls::_menu_set_highlight(HtmlView &p_view, NodeId p_row) {
	Dom &dom = p_view.dom;
	ContextMenuState &m = p_view.rare->context_menu;
	if (m.highlight == p_row) {
		return;
	}
	if (m.highlight != INVALID_NODE && dom.is_alive(m.highlight)) {
		dom.set_state(m.highlight, STATE_FOCUS | STATE_FOCUS_VISIBLE, false);
	}
	m.highlight = p_row;
	if (p_row != INVALID_NODE && dom.is_alive(p_row)) {
		dom.set_state(p_row, STATE_FOCUS | STATE_FOCUS_VISIBLE, true);
	}
	p_view.queue_update();
}

// Up and down step through the items that can be chosen (round the ends); p_to_end: the first (step 1) or the last (step -1).
void FormControls::_menu_move(HtmlView &p_view, int p_step, bool p_to_end) {
	Dom &dom = p_view.dom;
	ContextMenuState &m = p_view.rare->context_menu;
	const NodeId menu = context_menu_part(dom, m.field);
	if (menu == INVALID_NODE) {
		return;
	}
	LocalVector<NodeId> rows;
	for (NodeId c = dom.get(menu).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).internal && dom.get(c).tag == context_item_tag() && !dom.has_attribute(c, SNAME("aria-disabled"))) {
			rows.push_back(c);
		}
	}
	if (rows.is_empty()) {
		return;
	}
	int at = -1;
	for (uint32_t i = 0; i < rows.size(); i++) {
		at = rows[i] == m.highlight ? (int)i : at;
	}
	int target = 0;
	if (p_to_end) {
		target = p_step > 0 ? 0 : (int)rows.size() - 1;
	} else if (at < 0) {
		target = p_step > 0 ? 0 : (int)rows.size() - 1;
	} else {
		target = (at + p_step + (int)rows.size()) % (int)rows.size();
	}
	_menu_set_highlight(p_view, rows[target]);
}

bool FormControls::_menu_activate(HtmlView &p_view, NodeId p_row) {
	Dom &dom = p_view.dom;
	if (p_row == INVALID_NODE || !dom.is_alive(p_row) || dom.has_attribute(p_row, SNAME("aria-disabled"))) {
		return false;
	}
	const String *action = dom.get_attribute(p_row, SNAME("data-godot-action"));
	if (!action) {
		return false;
	}
	const String chosen = *action;
	const NodeId field = p_view.rare->context_menu.field;
	context_menu_close(p_view);
	if (field != INVALID_NODE && dom.is_alive(field)) {
		_menu_perform(p_view, field, chosen);
	}
	return true;
}

void FormControls::_menu_perform(HtmlView &p_view, NodeId p_field, const String &p_action) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_field);
	const String value = _get_text_value(dom, p_field);
	const int len = value.length();
	st.caret = CLAMP(st.caret, 0, len);
	st.anchor = CLAMP(st.anchor, 0, len);
	const int lo = MIN(st.caret, st.anchor);
	const int hi = MAX(st.caret, st.anchor);
	const bool readonly = menu_field_readonly(dom, p_field);
	const bool password = menu_field_password(dom, p_field);
	if (p_action == "undo" || p_action == "redo") {
		if (!readonly) {
			_undo_redo(p_view, p_field, st, p_action == "redo");
		}
	} else if (p_action == "cut" || p_action == "copy") {
		if (!password && lo != hi) {
			clipboard_write(value.substr(lo, hi - lo));
			if (p_action == "cut" && !readonly) {
				_replace_range(p_view, p_field, st, lo, hi, String(), true);
			}
		}
	} else if (p_action == "paste") {
		if (readonly) {
			return;
		}
		ContextMenuState &m = p_view.rare->context_menu;
		const bool async = m.async_clipboard >= 0 ? m.async_clipboard == 1 : OS::get_singleton()->has_feature("web");
		if (async) {
			// Asking is what starts the read; what it answers now is the text it saw last, so the answer that differs is waited for.
			m.paste_baseline = clipboard_read();
			m.paste_field = p_field;
			m.paste_generation = dom.get(p_field).generation;
			m.paste_started_ms = m.paste_polled_ms = p_view.interaction_msec();
			p_view.queue_update();
		} else {
			_replace_range(p_view, p_field, st, lo, hi, clipboard_read(), true);
		}
	} else if (p_action == "select-all") {
		st.anchor = 0;
		_set_caret(p_view, p_field, st, len, true);
	}
	p_view.queue_update();
}

// A paste waiting for the clipboard (the web): pasted when the text changes, else after MENU_PASTE_WAIT_MS what was there.
void FormControls::_paste_poll(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	ContextMenuState &m = p_view.rare->context_menu;
	const uint64_t now = p_view.interaction_msec();
	if (!dom.is_alive(m.paste_field, m.paste_generation)) {
		m.paste_field = INVALID_NODE;
		return;
	}
	if (now - m.paste_polled_ms < MENU_PASTE_POLL_MS) {
		return;
	}
	m.paste_polled_ms = now;
	const String text = clipboard_read();
	if (text == m.paste_baseline && now - m.paste_started_ms < MENU_PASTE_WAIT_MS) {
		return;
	}
	const NodeId field = m.paste_field;
	m.paste_field = INVALID_NODE;
	if (text.is_empty() || menu_field_disabled(dom, field) || menu_field_readonly(dom, field)) {
		return;
	}
	State &st = _state(dom, field);
	const int len = _get_text_value(dom, field).length();
	const int lo = MIN(CLAMP(st.caret, 0, len), CLAMP(st.anchor, 0, len));
	const int hi = MAX(CLAMP(st.caret, 0, len), CLAMP(st.anchor, 0, len));
	_replace_range(p_view, field, st, lo, hi, text, true);
}

bool FormControls::_menu_key(HtmlView &p_view, const Ref<InputEventKey> &p_event) {
	if (!p_event->is_pressed()) {
		return false;
	}
	ContextMenuState &m = p_view.rare->context_menu;
	switch (p_event->get_keycode()) {
		case Key::ESCAPE:
			context_menu_close(p_view);
			return true;
		case Key::UP:
			_menu_move(p_view, -1, false);
			return true;
		case Key::DOWN:
			_menu_move(p_view, 1, false);
			return true;
		case Key::HOME:
			_menu_move(p_view, 1, true);
			return true;
		case Key::END:
			_menu_move(p_view, -1, true);
			return true;
		case Key::LEFT:
		case Key::RIGHT:
			return true; // sideways does nothing in a list, and must not move the caret under it
		case Key::ENTER:
		case Key::KP_ENTER:
		case Key::SPACE:
			if (m.highlight != INVALID_NODE && p_view.dom.is_alive(m.highlight)) {
				_menu_activate(p_view, m.highlight);
			} else {
				context_menu_close(p_view);
			}
			return true;
		case Key::SHIFT:
		case Key::CTRL:
		case Key::ALT:
		case Key::META:
			return false; // a modifier on its own is no key press for the menu
		default:
			context_menu_close(p_view); // any other key (Tab, a letter, a shortcut) closes it and goes on as it would
			return false;
	}
}

bool FormControls::context_menu_press(HtmlView &p_view, NodeId p_hit) {
	if (!context_menu_owns(p_view, p_hit)) {
		return false;
	}
	_menu_activate(p_view, _menu_row_of(p_view.dom, p_hit));
	return true;
}

void FormControls::context_menu_hover(HtmlView &p_view, NodeId p_node) {
	if (!context_menu_owns(p_view, p_node)) {
		return;
	}
	const NodeId row = _menu_row_of(p_view.dom, p_node);
	if (row != INVALID_NODE && !p_view.dom.has_attribute(row, SNAME("aria-disabled"))) {
		_menu_set_highlight(p_view, row);
	}
}

bool FormControls::context_menu_nav(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	if (!context_menu_is_open(p_view) || p_event.is_null() || !p_event->is_pressed()) {
		return false;
	}
	if (p_event->is_class("InputEventKey") || p_event->is_class("InputEventMouse")) {
		return false; // the keys come through key_down()
	}
	Ref<InputEventJoypadButton> jb = p_event;
	const bool joy_a = jb.is_valid() && jb->get_button_index() == JoyButton::A;
	const bool joy_b = jb.is_valid() && jb->get_button_index() == JoyButton::B;
	ContextMenuState &m = p_view.rare->context_menu;
	if (p_event->is_action_pressed("ui_up", true)) {
		_menu_move(p_view, -1, false);
	} else if (p_event->is_action_pressed("ui_down", true)) {
		_menu_move(p_view, 1, false);
	} else if (p_event->is_action_pressed("ui_accept") || joy_a) {
		if (m.highlight != INVALID_NODE && p_view.dom.is_alive(m.highlight)) {
			_menu_activate(p_view, m.highlight);
		} else {
			context_menu_close(p_view);
		}
	} else if (p_event->is_action_pressed("ui_cancel") || joy_b) {
		context_menu_close(p_view);
	} else if (p_event->is_action_pressed("ui_left", true) || p_event->is_action_pressed("ui_right", true)) {
		// sideways does nothing, but the focus must not leave the open menu
	} else {
		return false;
	}
	return true;
}

// After layout: where the menu opened, kept inside the view. A mouse or keyboard menu hangs from the point (flipped to the other side of
// it at an edge); a touch bar sits above the finger, under it when there is no room.
bool FormControls::place_context_menu(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (!context_menu_is_open(p_view)) {
		return false;
	}
	ContextMenuState &m = p_view.rare->context_menu;
	if (!dom.is_alive(m.field, m.generation) || menu_field_disabled(dom, m.field)) {
		context_menu_close(p_view);
		return true;
	}
	const NodeId part = context_menu_part(dom, m.field);
	if (part == INVALID_NODE) {
		return false;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(part);
	if (!it || it->value >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Size2 size = p_view.layout_tree.boxes[it->value].border_rect.size;
	const Rect2 area = p_view._popup_area(part); // the view, or the viewport when the menu is laid out there (task 632): left and top count from its corner
	const Size2 view = area.size;
	const Vector2 at = m.anchor - area.position;
	float left = at.x;
	float top = at.y;
	if (m.pointer == "touch") {
		left = at.x - size.x * 0.5f;
		top = at.y - size.y - 48.0f;
		if (top < 0.0f) {
			top = at.y + 48.0f;
		}
	} else {
		if (left + size.x > view.x) {
			left = at.x - size.x;
		}
		if (top + size.y > view.y) {
			top = at.y - size.y;
		}
	}
	left = CLAMP(left, 0.0f, MAX(0.0f, view.x - size.x));
	top = CLAMP(top, 0.0f, MAX(0.0f, view.y - size.y));
	const String style = vformat("left:%spx;top:%spx", String::num(left, 2), String::num(top, 2));
	const String *cur = dom.get_attribute(part, SNAME("style"));
	if (!cur || *cur != style) {
		dom.set_attribute(part, SNAME("style"), style);
		return true;
	}
	return false;
}

} // namespace HtmlUI
