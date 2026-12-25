/**************************************************************************/
/*  html_ui_tester.cpp                                                    */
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

#include "html_ui_tester.h"

#include "html_screens.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/viewport.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Set up and failures

HtmlUITester::~HtmlUITester() {
	if (owns_view) {
		HtmlView *v = _view();
		if (v) {
			if (v->is_inside_tree()) {
				v->queue_free();
			} else {
				memdelete(v);
			}
		}
	}
}

HtmlView *HtmlUITester::_view() const {
	return ObjectDB::get_instance<HtmlView>(view_id);
}

bool HtmlUITester::_fail(const String &p_message) {
	last_error = p_message;
	failures.push_back(p_message);
	if (print_failures) {
		ERR_PRINT("HtmlUITester: " + p_message);
	}
	return false;
}

Ref<HtmlUITester> HtmlUITester::create(HtmlView *p_view) {
	ERR_FAIL_NULL_V_MSG(p_view, Ref<HtmlUITester>(), "HtmlUITester.create() needs an HtmlView.");
	Ref<HtmlUITester> t;
	t.instantiate();
	t->set_view(p_view);
	return t;
}

Ref<HtmlUITester> HtmlUITester::from_html(const String &p_html, const Vector2 &p_size, const String &p_base_path) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->set_content_minimum_size(false);
	view->load_html_string(p_html, p_base_path);
	Ref<HtmlUITester> t;
	t.instantiate();
	t->set_view(view);
	t->owns_view = true;
	view->update_now();
	return t;
}

Ref<HtmlUITester> HtmlUITester::create_for_stack(HtmlScreenStack *p_stack) {
	ERR_FAIL_NULL_V_MSG(p_stack, Ref<HtmlUITester>(), "HtmlUITester.create_for_stack() needs an HtmlScreenStack.");
	Ref<HtmlUITester> t;
	t.instantiate();
	t->stack_id = p_stack->get_instance_id();
	t->_sync_stack();
	return t;
}

HtmlScreenStack *HtmlUITester::get_stack() const {
	return ObjectDB::get_instance<HtmlScreenStack>(stack_id);
}

void HtmlUITester::_sync_stack() {
	HtmlScreenStack *stack = get_stack();
	if (!stack) {
		return;
	}
	HtmlView *top = stack->get_top();
	if (top && top->get_instance_id() != view_id) {
		set_view(top);
	}
}

void HtmlUITester::set_view(HtmlView *p_view) {
	view_id = p_view ? p_view->get_instance_id() : ObjectID();
	if (p_view) {
		p_view->set_manual_clock(true);
		p_view->get_forms().set_caret_blink_enabled(!deterministic);
		p_view->process_frame_for_test(0.0); // from here on, time is the tester's
	}
}

void HtmlUITester::set_deterministic(bool p_deterministic) {
	deterministic = p_deterministic;
	HtmlView *v = _view();
	if (v) {
		v->get_forms().set_caret_blink_enabled(!deterministic);
	}
}

PackedStringArray HtmlUITester::get_failures() const {
	PackedStringArray out;
	for (const String &f : failures) {
		out.push_back(f);
	}
	return out;
}

void HtmlUITester::clear_failures() {
	failures.clear();
	last_error = String();
}

String HtmlUITester::_describe(NodeId p_node) const {
	HtmlView *v = _view();
	if (!v || !v->get_dom().is_alive(p_node)) {
		return "(gone)";
	}
	const HtmlUI::Node &n = v->get_dom().get(p_node);
	String s = n.type == NODE_TEXT ? "#text" : String(n.tag);
	if (n.id != StringName()) {
		s += "#" + String(n.id);
	}
	for (const StringName &c : n.classes) {
		s += "." + String(c);
	}
	return s;
}

String HtmlUITester::_target_text(const Variant &p_target) const {
	if (p_target.get_type() == Variant::STRING || p_target.get_type() == Variant::STRING_NAME) {
		return "'" + String(p_target) + "'";
	}
	if (p_target.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_target;
		return vformat("role '%s' and name \"%s\"", String(d.get("role", String())), String(d.get("name", String())));
	}
	if (p_target.get_type() == Variant::OBJECT) {
		Ref<HtmlElement> el = Object::cast_to<HtmlElement>(p_target.operator Object *());
		if (el.is_valid() && el->is_valid()) {
			return "element " + _describe(el->get_node());
		}
		return "a stale element";
	}
	return "nothing";
}

NodeId HtmlUITester::_find_by_role(const Dictionary &p_target) const {
	HtmlView *v = _view();
	if (!v) {
		return INVALID_NODE;
	}
	const String role = String(p_target.get("role", String())).to_lower();
	const String name = p_target.get("name", String());
	const bool has_name = p_target.has("name");
	const bool contains = p_target.get("contains", false);
	const A11yTree &tree = v->get_accessibility().get_tree();
	for (const A11yNode &a : tree.nodes) {
		if (a.is_text || a.is_pseudo || a.node == INVALID_NODE || !v->get_dom().is_alive(a.node) || v->get_dom().get(a.node).type != NODE_ELEMENT) {
			continue;
		}
		if (!role.is_empty() && String(a.aria_role).to_lower() != role) {
			continue;
		}
		if (has_name && !(contains ? a.name.contains(name) : a.name.strip_edges() == name.strip_edges())) {
			continue;
		}
		return a.node;
	}
	return INVALID_NODE;
}

NodeId HtmlUITester::_resolve(const Variant &p_target, const char *p_what, bool p_report) {
	_sync_stack();
	HtmlView *v = _view();
	if (!v) {
		_fail(String(p_what) + ": the view is gone.");
		return INVALID_NODE;
	}
	switch (p_target.get_type()) {
		case Variant::STRING:
		case Variant::STRING_NAME: {
			const String selector = p_target;
			Ref<HtmlElement> el = v->_query_first(selector, true);
			if (el.is_null()) {
				if (p_report) {
					_fail(vformat("%s: no element matches '%s'.", p_what, selector));
				}
				return INVALID_NODE;
			}
			return el->get_node();
		}
		case Variant::DICTIONARY: {
			const NodeId n = _find_by_role(p_target);
			if (n == INVALID_NODE && p_report) {
				_fail(vformat("%s: no element has %s.", p_what, _target_text(p_target)));
			}
			return n;
		}
		case Variant::OBJECT: {
			Ref<HtmlElement> el = Object::cast_to<HtmlElement>(p_target.operator Object *());
			if (el.is_null() || !el->is_valid()) {
				if (p_report) {
					_fail(vformat("%s: the element is not valid (removed, or from another page).", p_what));
				}
				return INVALID_NODE;
			}
			return el->get_node();
		}
		default:
			if (p_report) {
				_fail(vformat("%s: the target must be a selector, an HtmlElement or a {\"role\": ..., \"name\": ...} Dictionary.", p_what));
			}
			return INVALID_NODE;
	}
}

bool HtmlUITester::_is_visible(NodeId p_node) const {
	HtmlView *v = _view();
	if (!v || !v->get_dom().is_alive(p_node)) {
		return false;
	}
	const Rect2 r = v->get_node_transformed_rect(p_node); // where it is drawn: a transform moves the box
	if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
		return false;
	}
	Rect2 shown = r.intersection(Rect2(Vector2(), v->get_size()));
	// A scroll container or overflow:hidden box shows only its own area of whatever sits inside it.
	for (NodeId a = v->get_dom().get(p_node).parent; a != INVALID_NODE && v->get_dom().get(a).type == NODE_ELEMENT; a = v->get_dom().get(a).parent) {
		Ref<HtmlElement> ae = v->get_element_handle(a);
		if (ae.is_null()) {
			continue;
		}
		if (ae->get_computed_style("overflow-x") != "visible" || ae->get_computed_style("overflow-y") != "visible") {
			shown = shown.intersection(v->get_node_transformed_rect(a));
		}
	}
	if (shown.size.x <= 0.0f || shown.size.y <= 0.0f) {
		return false;
	}
	Ref<HtmlElement> el = v->get_element_handle(p_node);
	if (el.is_null()) {
		return false;
	}
	// An ancestor's display:none leaves no box; visibility and opacity are inherited or multiply down, read on the element.
	const String visibility = el->get_computed_style("visibility");
	if (visibility == "hidden" || visibility == "collapse") {
		return false;
	}
	for (NodeId n = p_node; n != INVALID_NODE && v->get_dom().get(n).type != NODE_DOCUMENT; n = v->get_dom().get(n).parent) {
		Ref<HtmlElement> a = v->get_element_handle(n);
		if (a.is_valid() && a->get_computed_style("opacity").to_float() <= 0.0) {
			return false;
		}
	}
	return true;
}

String HtmlUITester::get_outline(int p_max_nodes) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, String());
	v->update_now();
	String out;
	const Dom &dom = v->get_dom();
	int shown = 0;
	const NodeId root = dom.get_document();
	for (NodeId n = dom.next_in_tree_order(root, root); n != INVALID_NODE; n = dom.next_in_tree_order(n, root)) {
		if (shown++ >= p_max_nodes) {
			out += "...\n";
			break;
		}
		int depth = 0;
		for (NodeId a = dom.get(n).parent; a != INVALID_NODE && dom.get(a).type != NODE_DOCUMENT; a = dom.get(a).parent) {
			depth++;
		}
		String line = String("  ").repeat(depth);
		if (dom.get(n).type == NODE_TEXT) {
			const String t = dom.get(n).text.strip_edges();
			if (t.is_empty()) {
				shown--;
				continue;
			}
			line += "\"" + (t.length() > 40 ? t.substr(0, 40) + "..." : t) + "\"";
		} else if (dom.get(n).type == NODE_ELEMENT) {
			line += _describe(n);
		} else {
			shown--;
			continue;
		}
		out += line + "\n";
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Finding

Ref<HtmlElement> HtmlUITester::query(const String &p_selector) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, Ref<HtmlElement>());
	return v->_query_first(p_selector, true);
}

TypedArray<HtmlElement> HtmlUITester::query_all(const String &p_selector) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, TypedArray<HtmlElement>());
	return v->_query_all(p_selector, true);
}

bool HtmlUITester::exists(const String &p_selector) {
	return query(p_selector).is_valid();
}

int HtmlUITester::count(const String &p_selector) {
	return query_all(p_selector).size();
}

Ref<HtmlElement> HtmlUITester::get_focused() {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, Ref<HtmlElement>());
	return v->get_focused_element();
}

Rect2 HtmlUITester::get_rect(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "get_rect");
	if (!v || n == INVALID_NODE) {
		return Rect2();
	}
	return v->get_node_transformed_rect(n); // getBoundingClientRect(): the box where the transforms put it
}

// ---------------------------------------------------------------------------------------------------------------------
// Acting: events as the display server would send them

void HtmlUITester::_send_motion(const Vector2 &p_pos, MouseButtonMask p_mask) {
	HtmlView *v = _view();
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(v->get_global_position() + p_pos);
	mm->set_relative(pointer_valid ? p_pos - pointer : Vector2());
	mm->set_button_mask(p_mask);
	pointer = p_pos;
	pointer_valid = true;
	v->gui_input(mm);
}

void HtmlUITester::_send_button(const Vector2 &p_pos, MouseButton p_button, bool p_pressed, bool p_double) {
	HtmlView *v = _view();
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(v->get_global_position() + p_pos);
	mb->set_button_index(p_button);
	mb->set_pressed(p_pressed);
	mb->set_double_click(p_double);
	const MouseButtonMask mask = mouse_button_to_mask(p_button);
	mb->set_button_mask(p_pressed ? mask : MouseButtonMask::NONE);
	pointer = p_pos;
	pointer_valid = true;
	v->gui_input(mb);
}

void HtmlUITester::_send_key(Key p_key, char32_t p_unicode, bool p_pressed, bool p_shift, bool p_ctrl, bool p_alt) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_unicode(p_pressed ? p_unicode : 0);
	k->set_pressed(p_pressed);
	k->set_shift_pressed(p_shift);
	k->set_command_or_control_autoremap(p_ctrl); // Ctrl, or Command where the platform prefers it (macOS), as shortcuts read it
	k->set_alt_pressed(p_alt);
	_view()->gui_input(k);
}

bool HtmlUITester::_center_of(NodeId p_node, Vector2 &r_point, const char *p_what) {
	HtmlView *v = _view();
	v->update_now();
	v->scroll_node_into_view(p_node);
	const Rect2 r = v->get_node_transformed_rect(p_node); // where it is drawn, so a click lands on a rotated or projected element
	if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
		return _fail(vformat("%s: %s has no box (display: none, or not laid out).", p_what, _describe(p_node)));
	}
	const Rect2 view_rect(Vector2(), v->get_size());
	const Rect2 visible = r.intersection(view_rect);
	if (visible.size.x <= 0.0f || visible.size.y <= 0.0f) {
		return _fail(vformat("%s: %s is outside the view (%s, view is %s).", p_what, _describe(p_node), String(r), String(view_rect)));
	}
	r_point = visible.get_center();
	if (strict_hit_test) {
		Ref<HtmlElement> hit = v->get_element_at_point(r_point);
		if (hit.is_null() || !v->get_dom().is_inclusive_ancestor(p_node, hit->get_node())) {
			return _fail(vformat("%s: %s is covered at %s by %s.", p_what, _describe(p_node), String(r_point), hit.is_valid() ? _describe(hit->get_node()) : String("nothing")));
		}
	}
	return true;
}

bool HtmlUITester::hover(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "hover");
	Vector2 at;
	if (!v || n == INVALID_NODE || !_center_of(n, at, "hover")) {
		return false;
	}
	_send_motion(at, MouseButtonMask::NONE);
	step();
	return true;
}

bool HtmlUITester::click(const Variant &p_target, int p_button) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "click");
	Vector2 at;
	if (!v || n == INVALID_NODE || !_center_of(n, at, "click")) {
		return false;
	}
	const MouseButton button = (MouseButton)CLAMP(p_button, 1, 3);
	_send_motion(at, MouseButtonMask::NONE);
	step();
	_send_button(at, button, true);
	step();
	_send_button(at, button, false);
	step();
	return true;
}

bool HtmlUITester::double_click(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "double_click");
	Vector2 at;
	if (!v || n == INVALID_NODE || !_center_of(n, at, "double_click")) {
		return false;
	}
	_send_motion(at, MouseButtonMask::NONE);
	step();
	_send_button(at, MouseButton::LEFT, true);
	_send_button(at, MouseButton::LEFT, false);
	_send_button(at, MouseButton::LEFT, true, true);
	_send_button(at, MouseButton::LEFT, false);
	step();
	return true;
}

bool HtmlUITester::focus(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "focus");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	v->focus_node(n, true);
	step();
	if (v->get_focused_node() != n) {
		return _fail(vformat("focus: %s cannot take focus.", _describe(n)));
	}
	return true;
}

bool HtmlUITester::blur() {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	const NodeId n = v->get_focused_node();
	if (n != INVALID_NODE) {
		v->blur_node(n);
	}
	step();
	return true;
}

bool HtmlUITester::type_text(const String &p_text, const Variant &p_target) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	if (p_target.get_type() != Variant::NIL && !focus(p_target)) {
		return false;
	}
	if (v->get_focused_node() == INVALID_NODE) {
		return _fail("type_text: nothing has focus.");
	}
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		Key k = Key::NONE;
		bool shift = false;
		if (c >= 'a' && c <= 'z') {
			k = (Key)((int)Key::A + (c - 'a'));
		} else if (c >= 'A' && c <= 'Z') {
			k = (Key)((int)Key::A + (c - 'A'));
			shift = true;
		} else if (c >= '0' && c <= '9') {
			k = (Key)((int)Key::KEY_0 + (c - '0'));
		} else if (c == ' ') {
			k = Key::SPACE;
		}
		_send_key(k, c, true, shift);
		_send_key(k, c, false, shift);
	}
	step();
	return true;
}

bool HtmlUITester::press_key(Key p_key, bool p_shift, bool p_ctrl, bool p_alt) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	_send_key(p_key, 0, true, p_shift, p_ctrl, p_alt);
	step();
	_send_key(p_key, 0, false, p_shift, p_ctrl, p_alt);
	step();
	return true;
}

bool HtmlUITester::press_action(const StringName &p_action, double p_hold_seconds, int p_player) {
	_sync_stack();
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	if (p_player != 0) {
		// Another player's pad: that player's focus moves, as when the view gets the pad's own events (HtmlView::set_player_device).
		ERR_FAIL_INDEX_V(p_player, HtmlView::MAX_PLAYERS, false);
		const bool handled = v->press_action_for_player(p_action, true, p_player);
		step();
		if (p_hold_seconds > 0.0) {
			advance(p_hold_seconds);
		}
		v->press_action_for_player(p_action, false, p_player);
		step();
		return handled;
	}
	if (HtmlScreenStack *stack = get_stack()) {
		// A screen of a stack takes no actions of its own: the stack routes them (top screen first, then down, and a cancel goes back).
		// A recorder is told of the press as it would be of a player's.
		Ref<InputEventAction> down;
		Ref<InputEventAction> up;
		if (HtmlView::input_tap) {
			down.instantiate();
			down->set_action(p_action);
			down->set_pressed(true);
			down->set_strength(1.0f);
			up.instantiate();
			up->set_action(p_action);
			up->set_pressed(false);
			HtmlView::input_tap(stack, down);
		}
		const bool handled = stack->route_action(p_action, true);
		step();
		if (p_hold_seconds > 0.0) {
			advance(p_hold_seconds);
		}
		if (up.is_valid()) {
			HtmlView::input_tap(stack, up);
		}
		stack->route_action(p_action, false);
		step();
		return handled;
	}
	if (!InputMap::get_singleton()) {
		// A run with no InputMap (the unit test runner): the action events and the page's own handlers, which is all routing needs.
		const bool handled = v->route_action(p_action, true);
		step();
		if (p_hold_seconds > 0.0) {
			advance(p_hold_seconds);
		}
		v->route_action(p_action, false);
		step();
		return handled;
	}
	// An InputEventAction goes the way the player's key or button does: the action events, the focused element's own activation
	// (a click, or the start of a hold), and the dialog's cancel.
	Ref<InputEventAction> down;
	down.instantiate();
	down->set_action(p_action);
	down->set_pressed(true);
	down->set_strength(1.0f);
	v->gui_input(down);
	step();
	if (p_hold_seconds > 0.0) {
		advance(p_hold_seconds);
	}
	Ref<InputEventAction> up;
	up.instantiate();
	up->set_action(p_action);
	up->set_pressed(false);
	up->set_strength(0.0f);
	v->gui_input(up);
	step();
	return true;
}

bool HtmlUITester::scroll(const Variant &p_target, const Vector2 &p_delta) {
	HtmlView *v = _view();
	Vector2 at = v ? v->get_size() / 2.0f : Vector2();
	if (p_target.get_type() != Variant::NIL) {
		const NodeId n = _resolve(p_target, "scroll");
		if (!v || n == INVALID_NODE) {
			return false;
		}
		const Rect2 r = v->get_node_rect(n, true).intersection(Rect2(Vector2(), v->get_size()));
		if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
			return _fail(vformat("scroll: %s is outside the view.", _describe(n)));
		}
		at = r.get_center();
	}
	ERR_FAIL_NULL_V(v, false);
	_send_motion(at, MouseButtonMask::NONE);
	auto wheel = [&](MouseButton p_button, float p_pixels) {
		if (p_pixels == 0.0f) {
			return;
		}
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(at);
		mb->set_global_position(v->get_global_position() + at);
		mb->set_button_index(p_button);
		mb->set_pressed(true);
		mb->set_factor(Math::abs(p_pixels) / 48.0f); // HtmlView scrolls 48 px a notch
		v->gui_input(mb);
	};
	wheel(p_delta.y < 0 ? MouseButton::WHEEL_UP : MouseButton::WHEEL_DOWN, p_delta.y);
	wheel(p_delta.x < 0 ? MouseButton::WHEEL_LEFT : MouseButton::WHEEL_RIGHT, p_delta.x);
	step();
	return true;
}

bool HtmlUITester::scroll_into_view(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "scroll_into_view");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	v->scroll_node_into_view(n);
	step();
	return true;
}

bool HtmlUITester::drag(const Variant &p_from, const Variant &p_to, int p_steps) {
	HtmlView *v = _view();
	const NodeId from = _resolve(p_from, "drag");
	const NodeId to = _resolve(p_to, "drag");
	Vector2 a, b;
	if (!v || from == INVALID_NODE || to == INVALID_NODE || !_center_of(from, a, "drag (from)")) {
		return false;
	}
	// The destination is read where the page is now; the pick-up may move things, but the player aims at what he sees.
	const bool strict = strict_hit_test;
	strict_hit_test = false;
	const bool ok = _center_of(to, b, "drag (to)");
	strict_hit_test = strict;
	if (!ok) {
		return false;
	}
	p_steps = MAX(p_steps, 1);
	_send_motion(a, MouseButtonMask::NONE);
	step();
	_send_button(a, MouseButton::LEFT, true);
	step();
	for (int i = 1; i <= p_steps; i++) {
		_send_motion(a.lerp(b, (float)i / (float)p_steps), MouseButtonMask::LEFT);
		step();
	}
	_send_button(b, MouseButton::LEFT, false);
	step();
	return true;
}

bool HtmlUITester::drag_by(const Variant &p_from, const Vector2 &p_offset, int p_steps) {
	HtmlView *v = _view();
	const NodeId from = _resolve(p_from, "drag_by");
	Vector2 a;
	if (!v || from == INVALID_NODE || !_center_of(from, a, "drag_by")) {
		return false;
	}
	p_steps = MAX(p_steps, 1);
	_send_motion(a, MouseButtonMask::NONE);
	step();
	_send_button(a, MouseButton::LEFT, true);
	step();
	for (int i = 1; i <= p_steps; i++) {
		_send_motion(a + p_offset * ((float)i / (float)p_steps), MouseButtonMask::LEFT);
		step();
	}
	_send_button(a + p_offset, MouseButton::LEFT, false);
	step();
	return true;
}

bool HtmlUITester::pick_up(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "pick_up");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	if (!v->pick_up(v->get_element_handle(n))) {
		return _fail(vformat("pick_up: %s is not draggable.", _describe(n)));
	}
	step();
	return true;
}

bool HtmlUITester::put_down() {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	const bool ok = v->put_down();
	step();
	return ok;
}

bool HtmlUITester::cancel() {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	const bool handled = v->request_cancel();
	step();
	return handled;
}

// ---------------------------------------------------------------------------------------------------------------------
// The clock

void HtmlUITester::step(double p_delta) {
	_sync_stack();
	HtmlView *v = _view();
	const double dt = p_delta < 0.0 ? frame_time : p_delta;
	if (!v && get_stack()) {
		clock += dt; // a stack with no screen: time still passes (the next screen may be on its way)
		get_stack()->step_states_for_test();
		return;
	}
	ERR_FAIL_NULL(v);
	clock += dt;
	// A screen of a stack enters over two frames of the stack's own (its enter class, so the transform and opacity of the entering style
	// hold until then): the tester's frames count for the stack too, or a screen opened by a click stays shifted and invisible to it.
	// The stack goes first, as it does in the tree, so the view's frame already sees the class it changed.
	HtmlScreenStack *stack = Object::cast_to<HtmlScreenStack>(v->get_parent());
	if (stack) {
		stack->step_states_for_test();
	}
	v->process_frame_for_test(dt);
}

void HtmlUITester::advance(double p_seconds) {
	double left = p_seconds;
	while (left > 1e-9) {
		const double dt = MIN(left, frame_time);
		step(dt);
		left -= dt;
	}
}

// Whether the view is a screen of a stack that has not finished entering (the enter style, a shifted and transparent page, still applies).
static bool is_entering_screen(HtmlView *p_view) {
	HtmlScreenStack *stack = Object::cast_to<HtmlScreenStack>(p_view->get_parent());
	return stack && stack->get_screen_state(p_view) == HtmlScreenStack::STATE_ENTERING;
}

bool HtmlUITester::settle(double p_max_seconds) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	double spent = 0.0;
	step(0.0);
	while (v->is_animating() || is_entering_screen(v)) {
		if (spent >= p_max_seconds) {
			return false;
		}
		step();
		spent += frame_time;
	}
	return true;
}

bool HtmlUITester::wait_for(const Variant &p_condition, double p_timeout) {
	_sync_stack();
	const bool is_callable = p_condition.get_type() == Variant::CALLABLE;
	const bool is_role = p_condition.get_type() == Variant::DICTIONARY;
	if (!is_callable && !is_role && p_condition.get_type() != Variant::STRING && p_condition.get_type() != Variant::STRING_NAME) {
		return _fail("wait_for: the condition must be a selector, a {\"role\": ..., \"name\": ...} Dictionary or a Callable that returns a bool.");
	}
	if (!_view() && !get_stack()) {
		ERR_FAIL_V_MSG(false, "HtmlUITester: the view is gone.");
	}
	const double start = clock;
	while (true) {
		bool met = false;
		if (is_callable) {
			Callable c = p_condition;
			Variant ret;
			Callable::CallError ce;
			c.callp(nullptr, 0, ret, ce);
			if (ce.error != Callable::CallError::CALL_OK) {
				return _fail("wait_for: the Callable could not be called.");
			}
			met = ret.get_type() == Variant::BOOL ? (bool)ret : ret.booleanize();
		} else {
			_sync_stack();
			HtmlView *v = _view();
			if (is_role) {
				const NodeId n = _find_by_role(p_condition);
				met = n != INVALID_NODE && _is_visible(n);
			} else if (v) {
				Ref<HtmlElement> el = v->_query_first(String(p_condition), true);
				met = el.is_valid() && _is_visible(el->get_node());
			}
		}
		if (met) {
			return true;
		}
		if (clock - start >= p_timeout) {
			return _fail(vformat("wait_for: %s was not met in %s s.", is_callable ? String("the condition") : (is_role ? _target_text(p_condition) : "'" + String(p_condition) + "'") + " visible", rtos(p_timeout)));
		}
		step();
	}
}

String HtmlUITester::screen_name_of(HtmlView *p_view) {
	if (!p_view) {
		return String();
	}
	const String path = p_view->get_base_path();
	return path.is_empty() ? String(p_view->get_name()) : path;
}

String HtmlUITester::get_screen() const {
	HtmlScreenStack *stack = get_stack();
	return screen_name_of(stack ? stack->get_top() : _view());
}

bool HtmlUITester::wait_for_screen(const String &p_document, double p_timeout) {
	HtmlScreenStack *stack = get_stack();
	if (!stack) {
		return _fail("wait_for_screen: this tester was not made with create_for_stack().");
	}
	const double start = clock;
	while (true) {
		HtmlView *top = stack->get_top();
		if (top) {
			const String name = screen_name_of(top);
			if ((name == p_document || name.ends_with("/" + p_document) || String(top->get_name()) == p_document) && stack->get_screen_state(top) == HtmlScreenStack::STATE_ACTIVE) {
				_sync_stack();
				return true;
			}
		}
		if (clock - start >= p_timeout) {
			return _fail(vformat("wait_for_screen: '%s' was not the active screen in %s s (the top screen is '%s').", p_document, rtos(p_timeout), top ? screen_name_of(top) : String("<none>")));
		}
		step();
	}
}

bool HtmlUITester::assert_screen(const String &p_document) {
	const String name = get_screen();
	if (name == p_document || name.ends_with("/" + p_document)) {
		return true;
	}
	return _fail(vformat("assert_screen: the screen is '%s', expected '%s'.", name, p_document));
}

bool HtmlUITester::wait_until_gone(const String &p_selector, double p_timeout) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	const double start = clock;
	while (true) {
		Ref<HtmlElement> el = v->_query_first(p_selector, true);
		if (el.is_null() || !_is_visible(el->get_node())) {
			return true;
		}
		if (clock - start >= p_timeout) {
			return _fail(vformat("wait_until_gone: '%s' is still visible after %s s.", p_selector, rtos(p_timeout)));
		}
		step();
	}
}

bool HtmlUITester::wait_for_text(const String &p_selector, const String &p_text, double p_timeout) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, false);
	const double start = clock;
	while (true) {
		Ref<HtmlElement> el = v->_query_first(p_selector, true);
		if (el.is_valid() && el->get_text_content().strip_edges().contains(p_text)) {
			return true;
		}
		if (clock - start >= p_timeout) {
			return _fail(vformat("wait_for_text: '%s' never held \"%s\" in %s s (it holds \"%s\").", p_selector, p_text, rtos(p_timeout), el.is_valid() ? el->get_text_content().strip_edges() : String("<no element>")));
		}
		step();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Asserting

bool HtmlUITester::assert_exists(const String &p_selector, int p_count) {
	const int found = count(p_selector);
	if (p_count < 0 ? found == 0 : found != p_count) {
		return _fail(vformat("assert_exists: '%s' matches %d element(s), expected %s.\n%s", p_selector, found, p_count < 0 ? String("at least 1") : itos(p_count), get_outline(60)));
	}
	return true;
}

bool HtmlUITester::assert_missing(const String &p_selector) {
	const int found = count(p_selector);
	if (found != 0) {
		return _fail(vformat("assert_missing: '%s' matches %d element(s), expected none.", p_selector, found));
	}
	return true;
}

bool HtmlUITester::assert_text(const Variant &p_target, const String &p_expected, bool p_contains) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_text");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	const String text = v->get_dom().get_text_content(n).strip_edges();
	const String expected = p_expected.strip_edges();
	// The text a player reads has its runs of white space collapsed.
	String collapsed;
	bool space = false;
	for (int i = 0; i < text.length(); i++) {
		const char32_t c = text[i];
		if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
			space = true;
			continue;
		}
		if (space && !collapsed.is_empty()) {
			collapsed += " ";
		}
		space = false;
		collapsed += String::chr(c);
	}
	const bool ok = p_contains ? collapsed.contains(expected) : collapsed == expected;
	if (!ok) {
		return _fail(vformat("assert_text: %s holds \"%s\", expected %s\"%s\".", _target_text(p_target), collapsed, p_contains ? "text containing " : "", expected));
	}
	return true;
}

// What the page shows of an element's text: the text boxes below it as layout made them, so a translation applies and what a
// binding wrote is as it was written.
String HtmlUITester::get_shown_text(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "get_shown_text");
	if (!v || n == INVALID_NODE) {
		return String();
	}
	v->update_now();
	const LayoutTree &tree = v->get_layout_tree();
	const Dom &dom = v->get_dom();
	String out;
	for (NodeId t = dom.next_in_tree_order(n, n); t != INVALID_NODE; t = dom.next_in_tree_order(t, n)) {
		if (dom.get(t).type == NODE_TEXT) {
			const BoxId *box = tree.node_to_box.getptr(t);
			if (box) {
				out += tree.boxes[*box].text;
			}
		}
	}
	return out.strip_edges();
}

bool HtmlUITester::assert_shown_text(const Variant &p_target, const String &p_expected, bool p_contains) {
	if (_resolve(p_target, "assert_shown_text") == INVALID_NODE) {
		return false;
	}
	const String text = get_shown_text(p_target);
	const bool ok = p_contains ? text.contains(p_expected.strip_edges()) : text == p_expected.strip_edges();
	if (!ok) {
		return _fail(vformat("assert_shown_text: %s shows \"%s\", expected %s\"%s\".", _target_text(p_target), text, p_contains ? "text containing " : "", p_expected.strip_edges()));
	}
	return true;
}

bool HtmlUITester::assert_visible(const Variant &p_target, bool p_visible) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_visible", p_visible);
	if (n == INVALID_NODE) {
		return p_visible ? false : true; // A selector that matches nothing is not visible
	}
	v->update_now();
	const bool visible = _is_visible(n);
	if (visible != p_visible) {
		return _fail(vformat("assert_visible: %s is %s, expected it %s (box %s).", _target_text(p_target), visible ? "visible" : "not visible", p_visible ? "visible" : "hidden", String(v->get_node_rect(n, true))));
	}
	return true;
}

bool HtmlUITester::assert_style(const Variant &p_target, const String &p_property, const String &p_expected) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_style");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	v->update_now();
	Ref<HtmlElement> el = v->get_element_handle(n);
	const String actual = v->get_computed_style(el, p_property);
	if (actual.strip_edges() != p_expected.strip_edges()) {
		return _fail(vformat("assert_style: %s has %s: %s, expected %s.", _target_text(p_target), p_property, actual, p_expected));
	}
	return true;
}

bool HtmlUITester::assert_attribute(const Variant &p_target, const String &p_name, const String &p_expected) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_attribute");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	Ref<HtmlElement> el = v->get_element_handle(n);
	if (!el->has_attribute(p_name)) {
		return _fail(vformat("assert_attribute: %s has no attribute '%s'.", _target_text(p_target), p_name));
	}
	if (el->get_attribute(p_name) != p_expected) {
		return _fail(vformat("assert_attribute: %s has %s=\"%s\", expected \"%s\".", _target_text(p_target), p_name, el->get_attribute(p_name), p_expected));
	}
	return true;
}

bool HtmlUITester::assert_value(const Variant &p_target, const String &p_expected) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_value");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	Ref<HtmlElement> el = v->get_element_handle(n);
	if (el->get_value() != p_expected) {
		return _fail(vformat("assert_value: %s holds \"%s\", expected \"%s\".", _target_text(p_target), el->get_value(), p_expected));
	}
	return true;
}

bool HtmlUITester::assert_focused(const Variant &p_target) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_focused");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	const NodeId focused = v->get_focused_node();
	if (focused != n) {
		return _fail(vformat("assert_focused: %s does not have focus; %s does.", _target_text(p_target), focused == INVALID_NODE ? String("nothing") : _describe(focused)));
	}
	return true;
}

bool HtmlUITester::assert_rect(const Variant &p_target, const Rect2 &p_expected, float p_tolerance) {
	HtmlView *v = _view();
	const NodeId n = _resolve(p_target, "assert_rect");
	if (!v || n == INVALID_NODE) {
		return false;
	}
	const Rect2 r = v->get_node_rect(n, true);
	if (!r.position.is_equal_approx(p_expected.position) && r.position.distance_to(p_expected.position) > p_tolerance) {
		return _fail(vformat("assert_rect: %s is at %s, expected %s.", _target_text(p_target), String(r), String(p_expected)));
	}
	if (r.size.distance_to(p_expected.size) > p_tolerance) {
		return _fail(vformat("assert_rect: %s is %s, expected %s.", _target_text(p_target), String(r), String(p_expected)));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pictures

String HtmlUITester::get_output_dir() const {
	if (!output_dir.is_empty()) {
		return output_dir;
	}
	const String env = OS::get_singleton()->get_environment("HTML_UI_TEST_OUTPUT");
	return env.is_empty() ? String("user://html_ui_test_output") : env;
}

bool HtmlUITester::get_update_goldens() const {
	if (update_goldens_set) {
		return update_goldens_flag;
	}
	const String env = OS::get_singleton()->get_environment("HTML_UI_UPDATE_GOLDENS");
	return !env.is_empty() && env != "0";
}

String HtmlUITester::_output_path(const String &p_name, const String &p_kind) const {
	String dir = get_output_dir();
	if (dir.begins_with("res://") || dir.begins_with("user://")) {
		dir = ProjectSettings::get_singleton()->globalize_path(dir);
	}
	DirAccess::make_dir_recursive_absolute(dir);
	return dir.path_join(p_name + "." + p_kind + ".png");
}

Rect2i HtmlUITester::capture_pixel_rect(const Transform2D &p_to_pixels, const Rect2 &p_region, const Size2i &p_image_size) {
	const Rect2 box = p_to_pixels.xform(p_region);
	// Whole pixels that cover the region, as a picture of it would have: floor the edges that start it, ceil the ones that end it.
	const Vector2i from(Math::floor(box.position.x), Math::floor(box.position.y));
	const Vector2i to(Math::ceil(box.position.x + box.size.x), Math::ceil(box.position.y + box.size.y));
	return Rect2i(from, to - from).intersection(Rect2i(Vector2i(), p_image_size));
}

Ref<Image> HtmlUITester::capture(const Variant &p_target) {
	HtmlView *v = _view();
	ERR_FAIL_NULL_V(v, Ref<Image>());
	if (!v->is_inside_tree()) {
		_fail("capture: the view is not in a scene tree, so nothing is drawn. Add it to a window (a headless run can test layout, style and the DOM, not pixels).");
		return Ref<Image>();
	}
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		_fail("capture: this run has no renderer (--headless). Run windowed (under xvfb-run in CI) for pixels.");
		return Ref<Image>();
	}
	Rect2 region = Rect2(Vector2(), v->get_size()); // in the view's own coordinates
	if (p_target.get_type() != Variant::NIL) {
		const NodeId n = _resolve(p_target, "capture");
		if (n == INVALID_NODE) {
			return Ref<Image>();
		}
		v->scroll_node_into_view(n);
		region = v->get_node_rect(n, true).intersection(region);
	}
	v->update_now();
	step(0.0);
	RenderingServer::get_singleton()->draw(false, 0.0);
	Viewport *vp = v->get_viewport();
	ERR_FAIL_NULL_V(vp, Ref<Image>());
	Ref<Image> full = vp->get_texture()->get_image();
	if (full.is_null() || full->is_empty()) {
		_fail("capture: the window gave no picture.");
		return Ref<Image>();
	}
	full->convert(Image::FORMAT_RGBA8);
	// From the view's coordinates to the window's pixels: the view's own transform and canvas layer, then what the viewport adds
	// (content scale with its letterbox margins, a 3D scaling or a canvas transform), so the capture is right whatever the window's
	// content scale mode is.
	const Transform2D to_pixels = vp->get_final_transform() * v->get_global_transform_with_canvas();
	const Rect2i px = capture_pixel_rect(to_pixels, region, Size2i(full->get_width(), full->get_height()));
	if (px.size.x <= 0 || px.size.y <= 0) {
		_fail("capture: the area to capture is outside the window.");
		return Ref<Image>();
	}
	return full->get_region(px);
}

Dictionary HtmlUITester::diff_images(const Ref<Image> &p_expected, const Ref<Image> &p_actual, double p_channel_threshold) {
	Dictionary result;
	ERR_FAIL_COND_V(p_expected.is_null() || p_actual.is_null(), result);
	Ref<Image> a = p_expected->duplicate();
	Ref<Image> b = p_actual->duplicate();
	a->convert(Image::FORMAT_RGBA8);
	b->convert(Image::FORMAT_RGBA8);
	const bool same_size = a->get_size() == b->get_size();
	const int w = MAX(a->get_width(), b->get_width());
	const int h = MAX(a->get_height(), b->get_height());
	Ref<Image> diff = Image::create_empty(MAX(w, 1), MAX(h, 1), false, Image::FORMAT_RGBA8);
	const int threshold = (int)Math::round(CLAMP(p_channel_threshold, 0.0, 1.0) * 255.0);
	int64_t differing = 0;
	int max_channel = 0;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const bool in_a = x < a->get_width() && y < a->get_height();
			const bool in_b = x < b->get_width() && y < b->get_height();
			Color ca = in_a ? a->get_pixel(x, y) : Color(0, 0, 0, 0);
			Color cb = in_b ? b->get_pixel(x, y) : Color(0, 0, 0, 0);
			int d = 0;
			if (!in_a || !in_b) {
				d = 255;
			} else {
				d = MAX(MAX(Math::abs((int)Math::round(ca.r * 255) - (int)Math::round(cb.r * 255)), Math::abs((int)Math::round(ca.g * 255) - (int)Math::round(cb.g * 255))),
						MAX(Math::abs((int)Math::round(ca.b * 255) - (int)Math::round(cb.b * 255)), Math::abs((int)Math::round(ca.a * 255) - (int)Math::round(cb.a * 255))));
			}
			max_channel = MAX(max_channel, d);
			if (d > threshold) {
				differing++;
				diff->set_pixel(x, y, Color(1, 0, 0, 1));
			} else {
				// The expected picture, faded, so the red shows where on the page it is.
				const Color base = in_a ? ca : cb;
				diff->set_pixel(x, y, Color(base.r * 0.35f + 0.65f, base.g * 0.35f + 0.65f, base.b * 0.35f + 0.65f, 1.0f));
			}
		}
	}
	result["same_size"] = same_size;
	result["expected_size"] = a->get_size();
	result["actual_size"] = b->get_size();
	result["differing_pixels"] = differing;
	result["total_pixels"] = (int64_t)w * h;
	result["share"] = w * h > 0 ? (double)differing / (double)((int64_t)w * h) : 0.0;
	result["max_channel_difference"] = max_channel;
	result["diff"] = diff;
	return result;
}

bool HtmlUITester::compare_image_golden(const Ref<Image> &p_image, const String &p_golden_path, double p_tolerance) {
	ERR_FAIL_COND_V_MSG(p_image.is_null() || p_image->is_empty(), false, "compare_image_golden: there is no picture to compare.");
	last_comparison = Dictionary();
	const String name = p_golden_path.get_file().get_basename();
	const String golden_fs = p_golden_path.begins_with("res://") || p_golden_path.begins_with("user://") ? ProjectSettings::get_singleton()->globalize_path(p_golden_path) : p_golden_path;
	const bool exists = FileAccess::exists(golden_fs);
	if (get_update_goldens() || !exists) {
		if (!get_update_goldens()) {
			last_comparison["missing"] = true;
			return _fail(vformat("compare_golden: the golden '%s' does not exist. Run once with HTML_UI_UPDATE_GOLDENS=1 (or set_update_goldens(true)) to write it, look at it, and commit it.", p_golden_path));
		}
		DirAccess::make_dir_recursive_absolute(golden_fs.get_base_dir());
		Ref<Image> out = p_image->duplicate();
		out->convert(Image::FORMAT_RGBA8);
		const Error err = out->save_png(golden_fs);
		if (err != OK) {
			return _fail(vformat("compare_golden: could not write the golden '%s' (error %d).", golden_fs, (int)err));
		}
		last_comparison["updated"] = true;
		last_comparison["golden"] = golden_fs;
		return true;
	}
	Ref<Image> expected = Image::load_from_file(golden_fs);
	if (expected.is_null() || expected->is_empty()) {
		return _fail(vformat("compare_golden: could not read the golden '%s'.", golden_fs));
	}
	Dictionary d = diff_images(expected, p_image, channel_threshold);
	const double share = d["share"];
	const bool same_size = d["same_size"];
	const bool pass = same_size && share <= p_tolerance;
	last_comparison = d;
	last_comparison["golden"] = golden_fs;
	last_comparison["tolerance"] = p_tolerance;
	last_comparison["passed"] = pass;
	Ref<Image> diff = d["diff"];
	if (!pass) {
		const String actual_path = _output_path(name, "actual");
		const String diff_path = _output_path(name, "diff");
		Ref<Image> actual = p_image->duplicate();
		actual->convert(Image::FORMAT_RGBA8);
		actual->save_png(actual_path);
		diff->save_png(diff_path);
		last_comparison["actual_path"] = actual_path;
		last_comparison["diff_path"] = diff_path;
		if (!same_size) {
			return _fail(vformat("compare_golden: '%s' is %s but the picture is %s. Diff: %s", p_golden_path, String(d["expected_size"]), String(d["actual_size"]), diff_path));
		}
		return _fail(vformat("compare_golden: '%s': %d of %d pixels differ (%s%%, allowed %s%%), largest channel difference %d. Actual: %s Diff: %s", p_golden_path, (int64_t)d["differing_pixels"], (int64_t)d["total_pixels"], rtos(share * 100.0), rtos(p_tolerance * 100.0), (int)d["max_channel_difference"], actual_path, diff_path));
	}
	return true;
}

bool HtmlUITester::compare_golden(const String &p_golden_path, double p_tolerance, const Variant &p_target) {
	Ref<Image> img = capture(p_target);
	if (img.is_null()) {
		return false; // capture() said why
	}
	return compare_image_golden(img, p_golden_path, p_tolerance);
}

// ---------------------------------------------------------------------------------------------------------------------
// Script API

void HtmlUITester::_bind_methods() {
	ClassDB::bind_static_method("HtmlUITester", D_METHOD("create", "view"), &HtmlUITester::create);
	ClassDB::bind_static_method("HtmlUITester", D_METHOD("from_html", "html", "size", "base_path"), &HtmlUITester::from_html, DEFVAL(Vector2(800, 600)), DEFVAL(""));
	ClassDB::bind_static_method("HtmlUITester", D_METHOD("create_for_stack", "stack"), &HtmlUITester::create_for_stack);
	ClassDB::bind_method(D_METHOD("set_view", "view"), &HtmlUITester::set_view);
	ClassDB::bind_method(D_METHOD("get_view"), &HtmlUITester::get_view);

	ClassDB::bind_method(D_METHOD("query_selector", "selector"), &HtmlUITester::query);
	ClassDB::bind_method(D_METHOD("query_selector_all", "selector"), &HtmlUITester::query_all);
	ClassDB::bind_method(D_METHOD("exists", "selector"), &HtmlUITester::exists);
	ClassDB::bind_method(D_METHOD("count", "selector"), &HtmlUITester::count);
	ClassDB::bind_method(D_METHOD("get_focused"), &HtmlUITester::get_focused);
	ClassDB::bind_method(D_METHOD("get_rect", "target"), &HtmlUITester::get_rect);

	ClassDB::bind_method(D_METHOD("hover", "target"), &HtmlUITester::hover);
	ClassDB::bind_method(D_METHOD("click", "target", "button"), &HtmlUITester::click_button, DEFVAL((int)MouseButton::LEFT));
	ClassDB::bind_method(D_METHOD("double_click", "target"), &HtmlUITester::double_click);
	ClassDB::bind_method(D_METHOD("focus", "target"), &HtmlUITester::focus);
	ClassDB::bind_method(D_METHOD("blur"), &HtmlUITester::blur);
	ClassDB::bind_method(D_METHOD("type_text", "text", "target"), &HtmlUITester::type_text, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("press_key", "keycode", "shift", "ctrl", "alt"), &HtmlUITester::press_key, DEFVAL(false), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("press_action", "action", "hold_msec", "player"), &HtmlUITester::press_action_msec, DEFVAL(0.0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("drag", "from", "to", "steps"), &HtmlUITester::drag, DEFVAL(8));
	ClassDB::bind_method(D_METHOD("drag_by", "from", "offset", "steps"), &HtmlUITester::drag_by, DEFVAL(8));
	ClassDB::bind_method(D_METHOD("scroll", "target", "delta"), &HtmlUITester::scroll);
	ClassDB::bind_method(D_METHOD("scroll_into_view", "target"), &HtmlUITester::scroll_into_view);
	ClassDB::bind_method(D_METHOD("pick_up", "target"), &HtmlUITester::pick_up);
	ClassDB::bind_method(D_METHOD("put_down"), &HtmlUITester::put_down);
	ClassDB::bind_method(D_METHOD("cancel"), &HtmlUITester::cancel);

	ClassDB::bind_method(D_METHOD("set_frame_time", "msec"), &HtmlUITester::set_frame_time_msec);
	ClassDB::bind_method(D_METHOD("get_frame_time"), &HtmlUITester::get_frame_time_msec);
	ClassDB::bind_method(D_METHOD("get_time"), &HtmlUITester::get_time_msec);
	ClassDB::bind_method(D_METHOD("step", "delta"), &HtmlUITester::step_msec, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("advance", "msec"), &HtmlUITester::advance_msec);
	ClassDB::bind_method(D_METHOD("settle", "max_msec"), &HtmlUITester::settle_msec, DEFVAL(10000.0));
	ClassDB::bind_method(D_METHOD("wait_for", "condition", "timeout"), &HtmlUITester::wait_for_msec, DEFVAL(5000.0));
	ClassDB::bind_method(D_METHOD("wait_until_gone", "selector", "timeout"), &HtmlUITester::wait_until_gone_msec, DEFVAL(5000.0));
	ClassDB::bind_method(D_METHOD("wait_for_text", "selector", "text", "timeout"), &HtmlUITester::wait_for_text_msec, DEFVAL(5000.0));
	ClassDB::bind_method(D_METHOD("wait_for_screen", "document", "timeout"), &HtmlUITester::wait_for_screen_msec, DEFVAL(5000.0));
	ClassDB::bind_method(D_METHOD("get_screen"), &HtmlUITester::get_screen);
	ClassDB::bind_method(D_METHOD("assert_screen", "document"), &HtmlUITester::assert_screen);

	ClassDB::bind_method(D_METHOD("assert_exists", "selector", "count"), &HtmlUITester::assert_exists, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("assert_missing", "selector"), &HtmlUITester::assert_missing);
	ClassDB::bind_method(D_METHOD("assert_text", "target", "expected", "contains"), &HtmlUITester::assert_text, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_shown_text", "target"), &HtmlUITester::get_shown_text);
	ClassDB::bind_method(D_METHOD("assert_shown_text", "target", "expected", "contains"), &HtmlUITester::assert_shown_text, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("assert_visible", "target", "visible"), &HtmlUITester::assert_visible, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("assert_style", "target", "property", "expected"), &HtmlUITester::assert_style);
	ClassDB::bind_method(D_METHOD("assert_attribute", "target", "name", "expected"), &HtmlUITester::assert_attribute);
	ClassDB::bind_method(D_METHOD("assert_value", "target", "expected"), &HtmlUITester::assert_value);
	ClassDB::bind_method(D_METHOD("assert_focused", "target"), &HtmlUITester::assert_focused);
	ClassDB::bind_method(D_METHOD("assert_rect", "target", "expected", "tolerance"), &HtmlUITester::assert_rect, DEFVAL(0.5f));

	ClassDB::bind_method(D_METHOD("get_failures"), &HtmlUITester::get_failures);
	ClassDB::bind_method(D_METHOD("get_failure_count"), &HtmlUITester::get_failure_count);
	ClassDB::bind_method(D_METHOD("get_last_error"), &HtmlUITester::get_last_error);
	ClassDB::bind_method(D_METHOD("clear_failures"), &HtmlUITester::clear_failures);
	ClassDB::bind_method(D_METHOD("set_print_failures", "print"), &HtmlUITester::set_print_failures);
	ClassDB::bind_method(D_METHOD("get_print_failures"), &HtmlUITester::get_print_failures);
	ClassDB::bind_method(D_METHOD("set_strict_hit_test", "strict"), &HtmlUITester::set_strict_hit_test);
	ClassDB::bind_method(D_METHOD("get_strict_hit_test"), &HtmlUITester::get_strict_hit_test);
	ClassDB::bind_method(D_METHOD("get_outline", "max_nodes"), &HtmlUITester::get_outline, DEFVAL(300));
	ClassDB::bind_method(D_METHOD("set_deterministic", "deterministic"), &HtmlUITester::set_deterministic);
	ClassDB::bind_method(D_METHOD("is_deterministic"), &HtmlUITester::is_deterministic);

	ClassDB::bind_method(D_METHOD("capture", "target"), &HtmlUITester::capture, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("compare_golden", "golden_path", "tolerance", "target"), &HtmlUITester::compare_golden, DEFVAL(0.0), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("compare_image_golden", "image", "golden_path", "tolerance"), &HtmlUITester::compare_image_golden, DEFVAL(0.0));
	ClassDB::bind_static_method("HtmlUITester", D_METHOD("diff_images", "expected", "actual", "channel_threshold"), &HtmlUITester::diff_images, DEFVAL(0.01));
	ClassDB::bind_method(D_METHOD("get_last_comparison"), &HtmlUITester::get_last_comparison);
	ClassDB::bind_method(D_METHOD("set_output_dir", "dir"), &HtmlUITester::set_output_dir);
	ClassDB::bind_method(D_METHOD("get_output_dir"), &HtmlUITester::get_output_dir);
	ClassDB::bind_method(D_METHOD("set_update_goldens", "update"), &HtmlUITester::set_update_goldens);
	ClassDB::bind_method(D_METHOD("get_update_goldens"), &HtmlUITester::get_update_goldens);
	ClassDB::bind_method(D_METHOD("set_channel_threshold", "threshold"), &HtmlUITester::set_channel_threshold);
	ClassDB::bind_method(D_METHOD("get_channel_threshold"), &HtmlUITester::get_channel_threshold);

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("query", "selector"), &HtmlUITester::_deprecated_query);
	ClassDB::bind_method(D_METHOD("query_all", "selector"), &HtmlUITester::_deprecated_query_all);
}
