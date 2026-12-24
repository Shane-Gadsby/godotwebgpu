/**************************************************************************/
/*  html_ui_recorder.cpp                                                  */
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

#include "html_ui_recorder.h"

#include "html_element.h"
#include "html_input_glyphs.h"
#include "html_screens.h"
#include "html_ui_tester.h"

#include "core/core_constants.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/main/node.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Naming an element

namespace {

// An id or class that looks made up by a tool (a run of digits, as in `item-83712`) changes between runs: a script should not rely on it.
bool looks_generated(const String &p_name) {
	int run = 0;
	for (int i = 0; i < p_name.length(); i++) {
		if (is_digit(p_name[i])) {
			run++;
			if (run >= 4) {
				return true;
			}
		} else {
			run = 0;
		}
	}
	return false;
}

bool is_identifier(const String &p_name) {
	if (p_name.is_empty() || is_digit(p_name[0])) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (!(is_ascii_alphanumeric_char(c) || c == '_' || c == '-')) {
			return false;
		}
	}
	return true;
}

String quote_attr(const String &p_value) {
	return "\"" + p_value.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
}

bool unique_selector(HtmlView *p_view, const String &p_selector, NodeId p_node) {
	TypedArray<HtmlElement> all = p_view->query_selector_all(p_selector);
	if (all.size() != 1) {
		return false;
	}
	Ref<HtmlElement> e = all[0];
	return e.is_valid() && e->get_node() == p_node;
}

const char *TEST_ATTRIBUTES[] = { "data-test", "data-testid", "data-test-id", "data-cy", "data-qa", nullptr };

// An id or a test attribute that picks the element alone, or an empty string.
String stable_selector(HtmlView *p_view, Ref<HtmlElement> &p_el, NodeId p_node) {
	const String id = p_el->get_id();
	if (!id.is_empty() && !looks_generated(id)) {
		const String sel = is_identifier(id) ? "#" + id : "[id=" + quote_attr(id) + "]";
		if (unique_selector(p_view, sel, p_node)) {
			return sel;
		}
	}
	for (int i = 0; TEST_ATTRIBUTES[i]; i++) {
		if (p_el->has_attribute(TEST_ATTRIBUTES[i])) {
			const String sel = "[" + String(TEST_ATTRIBUTES[i]) + "=" + quote_attr(p_el->get_attribute(TEST_ATTRIBUTES[i])) + "]";
			if (unique_selector(p_view, sel, p_node)) {
				return sel;
			}
		}
	}
	return String();
}

bool is_interactive_tag(const String &p_tag) {
	return p_tag == "button" || p_tag == "a" || p_tag == "input" || p_tag == "select" || p_tag == "textarea" || p_tag == "summary" || p_tag == "label" || p_tag == "option";
}

} // namespace

uint64_t HtmlUIRecorder::_key_of(HtmlView *p_view, NodeId p_node) {
	return (uint64_t)p_node | ((uint64_t)p_view->get_dom().get(p_node).generation << 32);
}

NodeId HtmlUIRecorder::target_node(HtmlView *p_view, NodeId p_node) {
	Dom &dom = p_view->get_dom();
	NodeId n = p_node;
	// The text under the pointer is its element.
	while (n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type != NODE_ELEMENT) {
		n = dom.get(n).parent;
	}
	if (n == INVALID_NODE || !dom.is_alive(n)) {
		return INVALID_NODE;
	}
	const NodeId start = n;
	for (int level = 0; level < 5 && n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; level++) {
		Ref<HtmlElement> e = p_view->get_element_handle(n);
		if (e.is_valid()) {
			const bool test_attribute = e->has_attribute("data-test") || e->has_attribute("data-testid") || e->has_attribute("data-test-id");
			if (is_interactive_tag(e->get_tag_name()) || e->has_attribute("role") || test_attribute || (level == 0 && !e->get_id().is_empty())) {
				return n;
			}
		}
		n = dom.get(n).parent;
	}
	return start;
}

Variant HtmlUIRecorder::selector_for(HtmlView *p_view, NodeId p_node, bool &r_fragile) {
	r_fragile = false;
	ERR_FAIL_NULL_V(p_view, Variant());
	Dom &dom = p_view->get_dom();
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return Variant();
	}
	Ref<HtmlElement> el = p_view->get_element_handle(p_node);
	ERR_FAIL_COND_V(el.is_null(), Variant());
	const String stable = stable_selector(p_view, el, p_node);
	if (!stable.is_empty()) {
		return stable;
	}

	// Role and accessible name, as a screen reader would say them.
	{
		const A11yTree &tree = p_view->get_accessibility().get_tree();
		const int at = tree.find(p_node);
		if (at >= 0 && tree.nodes[at].node == p_node && !tree.nodes[at].is_pseudo) {
			const A11yNode &a = tree.nodes[at];
			const String role = a.aria_role;
			const String name = a.name.strip_edges();
			if (!role.is_empty() && role != "text" && role != "document" && role != "generic" && role != "container" && !name.is_empty() && name.length() <= 80 && !name.contains("\n")) {
				int same = 0;
				for (const A11yNode &o : tree.nodes) {
					if (!o.is_text && !o.is_pseudo && String(o.aria_role) == role && o.name.strip_edges() == name) {
						same++;
					}
				}
				if (same == 1) {
					Dictionary d;
					d["role"] = role;
					d["name"] = name;
					return d;
				}
			}
		}
	}

	// A tag and a class (or all its classes) that pick it alone.
	const String tag = el->get_tag_name();
	Vector<String> classes;
	for (const StringName &c : dom.get(p_node).classes) {
		if (is_identifier(c) && !looks_generated(c)) {
			classes.push_back(c);
		}
	}
	for (const String &c : classes) {
		const String sel = tag + "." + c;
		if (unique_selector(p_view, sel, p_node)) {
			return sel;
		}
	}
	if (classes.size() > 1) {
		String sel = tag;
		for (const String &c : classes) {
			sel += "." + c;
		}
		if (unique_selector(p_view, sel, p_node)) {
			return sel;
		}
	}

	// Its place in the page, from the nearest ancestor that has a name of its own.
	r_fragile = true;
	Vector<String> parts;
	NodeId n = p_node;
	String anchor;
	while (n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT) {
		Ref<HtmlElement> e = p_view->get_element_handle(n);
		if (n != p_node && e.is_valid()) {
			anchor = stable_selector(p_view, e, n);
			if (!anchor.is_empty()) {
				break;
			}
		}
		const NodeId parent = dom.get(n).parent;
		const String t = e.is_valid() ? e->get_tag_name() : String("*");
		if (t == "html") {
			break;
		}
		int index = 0, count = 0;
		if (parent != INVALID_NODE) {
			for (NodeId c = dom.public_first_child(parent); c != INVALID_NODE; c = dom.public_next_sibling(c)) {
				if (dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == dom.get(n).tag) {
					count++;
					if (c == n) {
						index = count;
					}
				}
			}
		}
		parts.push_back(count > 1 ? vformat("%s:nth-of-type(%d)", t, index) : t);
		if (t == "body") {
			break;
		}
		n = parent;
	}
	String path;
	for (int i = parts.size() - 1; i >= 0; i--) {
		path += (path.is_empty() ? String() : String(" > ")) + parts[i];
	}
	return anchor.is_empty() ? path : anchor + " > " + path;
}

// ---------------------------------------------------------------------------------------------------------------------
// What is on the page

void HtmlUIRecorder::_snapshot(HtmlView *p_view, HashSet<uint64_t> &r_visible, HashSet<uint64_t> &r_disabled) {
	r_visible.clear();
	r_disabled.clear();
	if (!p_view) {
		return;
	}
	p_view->update_now();
	Dom &dom = p_view->get_dom();
	const Rect2 screen(Vector2(), p_view->get_size());
	LocalVector<NodeId> todo;
	const NodeId root = dom.get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	todo.push_back(root);
	static const StringName disabled_attr("disabled");
	while (!todo.is_empty()) {
		const NodeId n = todo[todo.size() - 1];
		todo.resize(todo.size() - 1);
		if (!dom.is_alive(n) || dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const Rect2 r = p_view->get_node_transformed_rect(n);
		if (r.size.x > 0.0f && r.size.y > 0.0f && r.intersects(screen)) {
			r_visible.insert(_key_of(p_view, n));
			if (dom.get_attribute(n, disabled_attr)) {
				r_disabled.insert(_key_of(p_view, n));
			}
		}
		for (NodeId c = dom.public_first_child(n); c != INVALID_NODE; c = dom.public_next_sibling(c)) {
			todo.push_back(c);
		}
	}
}

bool HtmlUIRecorder::_is_text_field(HtmlView *p_view, NodeId p_node) {
	Ref<HtmlElement> e = p_view->get_element_handle(p_node);
	if (e.is_null()) {
		return false;
	}
	const String tag = e->get_tag_name();
	if (tag == "textarea") {
		return true;
	}
	if (tag == "input") {
		const String type = e->has_attribute("type") ? e->get_attribute("type").to_lower() : String();
		return type.is_empty() || type == "text" || type == "search" || type == "email" || type == "password" || type == "url" || type == "tel" || type == "number";
	}
	return e->has_attribute("contenteditable") && e->get_attribute("contenteditable").to_lower() != "false";
}

// ---------------------------------------------------------------------------------------------------------------------
// The tap

Vector<HtmlUIRecorder *> &HtmlUIRecorder::_active() {
	static Vector<HtmlUIRecorder *> active;
	return active;
}

void HtmlUIRecorder::_tap(::Node *p_source, const Ref<InputEvent> &p_event) {
	const Vector<HtmlUIRecorder *> active = _active(); // a copy: a recorder stopped by a signal handler leaves the list
	for (HtmlUIRecorder *r : active) {
		r->_note(p_source, p_event);
	}
}

HtmlScreenStack *HtmlUIRecorder::_stack() const {
	return ObjectDB::get_instance<HtmlScreenStack>(target_id);
}

HtmlView *HtmlUIRecorder::_current_view() const {
	if (HtmlScreenStack *s = _stack()) {
		return s->get_top();
	}
	return ObjectDB::get_instance<HtmlView>(target_id);
}

String HtmlUIRecorder::_screen_name() const {
	return HtmlUITester::screen_name_of(_current_view());
}

bool HtmlUIRecorder::_wants(::Node *p_source) const {
	::Node *target = Object::cast_to<::Node>(ObjectDB::get_instance(target_id));
	return target && p_source && (p_source == target || p_source->get_parent() == target);
}

HtmlView *HtmlUIRecorder::_view_of(::Node *p_source) const {
	if (HtmlView *v = Object::cast_to<HtmlView>(p_source)) {
		return v;
	}
	if (HtmlScreenStack *s = Object::cast_to<HtmlScreenStack>(p_source)) {
		return s->get_top();
	}
	return nullptr;
}

void HtmlUIRecorder::_note(::Node *p_source, const Ref<InputEvent> &p_event) {
	if (!recording || p_event.is_null() || !_wants(p_source)) {
		return;
	}
	HtmlView *view = _view_of(p_source);
	if (!view) {
		return;
	}
	// A key reaches the stack and then the screen that has the focus: it is the same event.
	if (p_event->get_instance_id() == last_event && p_source->get_instance_id() != last_source) {
		return;
	}
	last_event = p_event->get_instance_id();
	last_source = p_source->get_instance_id();
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		_mouse_button(view, mb);
		return;
	}
	Ref<InputEventKey> k = p_event;
	if (k.is_valid()) {
		_key(view, k);
		return;
	}
	if (Object::cast_to<InputEventJoypadButton>(p_event.ptr()) || Object::cast_to<InputEventJoypadMotion>(p_event.ptr()) || Object::cast_to<InputEventAction>(p_event.ptr())) {
		_action(view, p_event);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Steps

HtmlUIRecorder::Begin HtmlUIRecorder::_begin(HtmlView *p_view) {
	Begin b;
	b.new_screen = _check_screen();
	_snapshot(p_view, b.visible, b.disabled);
	return b;
}

HtmlUIRecorder::Target HtmlUIRecorder::_target_of(HtmlView *p_view, NodeId p_node) {
	Target t;
	if (p_node == INVALID_NODE) {
		return t;
	}
	t.selector = selector_for(p_view, p_node, t.fragile);
	t.key = _key_of(p_view, p_node);
	return t;
}

bool HtmlUIRecorder::_check_screen() {
	if (!_stack()) {
		return false;
	}
	const String name = _screen_name();
	if (name == screen) {
		return false;
	}
	screen = name;
	Dictionary wait;
	wait["type"] = "wait_for_screen";
	wait["document"] = name;
	_emit(wait);
	return true;
}

void HtmlUIRecorder::_emit(const Dictionary &p_step) {
	steps.push_back(p_step);
	emit_signal(SNAME("step_recorded"), p_step);
}

void HtmlUIRecorder::_add_step(Dictionary p_step, const Target &p_target, const Begin &p_begin) {
	if (p_target.valid()) {
		p_step["target"] = p_target.selector;
		if (p_target.fragile) {
			p_step["fragile"] = true;
			warnings.push_back(vformat("Step %d (%s) picks its element by its place in the page: give it an id or a data-test attribute.", steps.size() + 1, String(p_step["type"])));
		}
		// The element was not there when the step before began: it came with that step (a popup, a screen), or later.
		if (!p_begin.new_screen && !seen_visible.has(p_target.key)) {
			Dictionary wait;
			wait["type"] = "wait_for";
			wait["target"] = p_target.selector;
			if (p_target.fragile) {
				wait["fragile"] = true;
			}
			_emit(wait);
		} else if (!p_begin.new_screen && seen_disabled.has(p_target.key) && p_target.selector.get_type() == Variant::STRING) {
			// It was there but not enabled: wait until it is.
			Dictionary wait;
			wait["type"] = "wait_for";
			wait["target"] = String(p_target.selector) + ":not(:disabled)";
			if (p_target.fragile) {
				wait["fragile"] = true;
			}
			_emit(wait);
		}
	}
	_emit(p_step);
	seen_visible = p_begin.visible;
	seen_disabled = p_begin.disabled;
}

void HtmlUIRecorder::_flush_typing() {
	if (!typing.active) {
		return;
	}
	typing.active = false;
	Dictionary step;
	step["type"] = "type";
	step["text"] = typing.text;
	_add_step(step, typing.target, typing.begin);
	typing = Typing();
}

void HtmlUIRecorder::_mouse_button(HtmlView *p_view, const Ref<InputEventMouseButton> &p_event) {
	const MouseButton button = p_event->get_button_index();
	const Vector2 at = p_event->get_position();
	if (button == MouseButton::WHEEL_UP || button == MouseButton::WHEEL_DOWN || button == MouseButton::WHEEL_LEFT || button == MouseButton::WHEEL_RIGHT) {
		if (!p_event->is_pressed()) {
			return;
		}
		_flush_typing();
		const NodeId node = target_node(p_view, p_view->get_node_at(at));
		if (node == INVALID_NODE) {
			return;
		}
		const float pixels = 48.0f * (p_event->get_factor() > 0.0f ? p_event->get_factor() : 1.0f);
		Vector2 delta;
		delta.x = button == MouseButton::WHEEL_LEFT ? -pixels : (button == MouseButton::WHEEL_RIGHT ? pixels : 0.0f);
		delta.y = button == MouseButton::WHEEL_UP ? -pixels : (button == MouseButton::WHEEL_DOWN ? pixels : 0.0f);
		const uint64_t now = OS::get_singleton()->get_ticks_msec();
		bool fragile = false;
		const Variant selector = selector_for(p_view, node, fragile);
		// Turns of one wheel are one step.
		if (!steps.is_empty() && now - last_scroll_msec < 700) {
			Dictionary &last = steps.write[steps.size() - 1];
			if (String(last.get("type", String())) == "scroll" && last.get("target", Variant()) == selector) {
				const Vector2 sum = Vector2(last["dx"], last["dy"]) + delta;
				last["dx"] = sum.x;
				last["dy"] = sum.y;
				last_scroll_msec = now;
				return;
			}
		}
		last_scroll_msec = now;
		Target target;
		target.selector = selector;
		target.fragile = fragile;
		target.key = _key_of(p_view, node);
		Dictionary step;
		step["type"] = "scroll";
		step["dx"] = delta.x;
		step["dy"] = delta.y;
		_flush_typing();
		_add_step(step, target, _begin(p_view));
		return;
	}
	if (button != MouseButton::LEFT && button != MouseButton::RIGHT && button != MouseButton::MIDDLE) {
		return;
	}
	if (p_event->is_pressed()) {
		_flush_typing();
		press = Press();
		press.active = true;
		press.view = p_view->get_instance_id();
		press.button = (int)button;
		press.double_click = p_event->is_double_click();
		press.position = at;
		press.node = target_node(p_view, p_view->get_node_at(at));
		if (press.node == INVALID_NODE) {
			press.active = false; // nothing there: nothing a script could name
			return;
		}
		press.begin = _begin(p_view);
		press.target = _target_of(p_view, press.node);
		return;
	}
	if (!press.active || press.button != (int)button) {
		return;
	}
	Press done = press;
	press = Press();
	HtmlView *view = ObjectDB::get_instance<HtmlView>(done.view);
	if (!view || !done.target.valid()) {
		return;
	}
	if (done.double_click && !steps.is_empty()) {
		// The first press of the double click was recorded as a click: it becomes the double click.
		Dictionary &last = steps.write[steps.size() - 1];
		if (String(last.get("type", String())) == "click" && last.get("target", Variant()) == done.target.selector) {
			last["type"] = "double_click";
			last.erase("button");
			return;
		}
	}
	Dictionary step;
	if (button == MouseButton::LEFT && at.distance_to(done.position) > 8.0f) {
		const NodeId end = target_node(view, view->get_node_at(at));
		const Target to = _target_of(view, end);
		if (to.valid() && to.key != done.target.key) {
			step["type"] = "drag";
			step["to"] = to.selector;
			if (to.fragile) {
				step["to_fragile"] = true;
				warnings.push_back(vformat("Step %d (drag) picks its destination by its place in the page: give it an id or a data-test attribute.", steps.size() + 1));
			}
			_add_step(step, done.target, done.begin);
			return;
		}
	}
	if (done.double_click) {
		step["type"] = "double_click";
	} else {
		step["type"] = "click";
		step["button"] = done.button;
	}
	_add_step(step, done.target, done.begin);
}

void HtmlUIRecorder::_key(HtmlView *p_view, const Ref<InputEventKey> &p_event) {
	if (!p_event->is_pressed() || p_event->is_echo()) {
		return;
	}
	Key code = p_event->get_keycode();
	if (code == Key::NONE) {
		code = p_event->get_physical_keycode();
	}
	if (code == Key::SHIFT || code == Key::CTRL || code == Key::ALT || code == Key::META || code == Key::CAPSLOCK || code == Key::NUMLOCK || code == Key::SCROLLLOCK || code == Key::NONE) {
		return;
	}
	const char32_t unicode = p_event->get_unicode();
	const NodeId focused = p_view->get_focused_node();
	const bool plain = !p_event->is_ctrl_pressed() && !p_event->is_alt_pressed() && !p_event->is_meta_pressed();
	if (plain && unicode >= 32 && unicode != 127 && focused != INVALID_NODE && _is_text_field(p_view, focused)) {
		if (typing.active && typing.target.key != _key_of(p_view, focused)) {
			_flush_typing();
		}
		if (!typing.active) {
			typing.active = true;
			typing.text = String();
			typing.begin = _begin(p_view);
			typing.target = _target_of(p_view, focused);
		}
		typing.text += String::chr(unicode);
		return;
	}
	_flush_typing();
	Dictionary step;
	step["type"] = "key";
	step["key"] = (int64_t)code;
	step["shift"] = p_event->is_shift_pressed();
	step["ctrl"] = p_event->is_ctrl_pressed();
	step["alt"] = p_event->is_alt_pressed();
	_add_step(step, Target(), _begin(p_view));
}

void HtmlUIRecorder::_action(HtmlView *p_view, const Ref<InputEvent> &p_event) {
	Vector<StringName> names;
	Ref<InputEventAction> direct = p_event;
	if (direct.is_valid()) {
		names.push_back(direct->get_action());
	} else {
		HtmlInputDevice::actions_for_event(p_event, names);
	}
	StringName chosen;
	for (const StringName &name : names) {
		const bool now = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
		if (!now) {
			held_actions.erase(name);
			continue;
		}
		if (held_actions.has(name)) {
			continue; // a held stick keeps sending motion
		}
		held_actions.insert(name);
		// One step for a button: the first of the actions it makes that the screens read (ui_*), else the first.
		if (chosen == StringName() || (!String(chosen).begins_with("ui_") && String(name).begins_with("ui_"))) {
			chosen = name;
		}
	}
	if (chosen == StringName()) {
		return;
	}
	_flush_typing();
	Dictionary step;
	step["type"] = "action";
	step["action"] = String(chosen);
	const int player = p_view ? p_view->get_event_player(p_event) : 0;
	if (player != 0) {
		step["player"] = player; // another player's pad: the replay moves that player's focus
	}
	_add_step(step, Target(), _begin(p_view));
}

// ---------------------------------------------------------------------------------------------------------------------
// The script

String HtmlUIRecorder::script_literal(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::DICTIONARY: {
			const Dictionary d = p_value;
			String out = "{";
			bool first = true;
			for (const Variant &k : d.get_key_list()) {
				out += (first ? "" : ", ") + script_literal(k) + ": " + script_literal(d[k]);
				first = false;
			}
			return out + "}";
		}
		case Variant::STRING:
		case Variant::STRING_NAME: {
			const String s = p_value;
			if (!s.contains("\\") && !s.contains("\"") && !s.contains("\n") && !s.contains("\t") && !s.contains("\r")) {
				return "\"" + s + "\"";
			}
			return "\"" + s.c_escape() + "\"";
		}
		default:
			return String(p_value);
	}
}

static String key_constant(int64_t p_code) {
	static HashMap<int64_t, String> names;
	if (names.is_empty()) {
		for (int i = 0; i < CoreConstants::get_global_constant_count(); i++) {
			if (CoreConstants::get_global_constant_enum(i) == SNAME("Key") && !names.has(CoreConstants::get_global_constant_value(i))) {
				names[CoreConstants::get_global_constant_value(i)] = String(CoreConstants::get_global_constant_name(i));
			}
		}
	}
	return names.has(p_code) ? names[p_code] : String();
}

String HtmlUIRecorder::to_script(const Array &p_steps, const String &p_source) {
	String out;
	out += "# Recorded by HtmlUIRecorder" + (p_source.is_empty() ? String() : " from " + p_source) + ".\n";
	out += "# Play it back on a view or a screen stack, on the tester's own clock:\n";
	out += "#     var ok: bool = load(\"<this file>\").run(HtmlUITester.create(view))\n";
	out += "#     var ok: bool = load(\"<this file>\").run(HtmlUITester.create_for_stack(stack))\n";
	out += "# It answers false when a step could not be done; t.get_failures() says which and why.\n";
	out += "extends RefCounted\n\n\n";
	out += "static func run(t: HtmlUITester) -> bool:\n";
	if (p_steps.is_empty()) {
		out += "\tpass\n";
	}
	for (int i = 0; i < p_steps.size(); i++) {
		const Dictionary s = p_steps[i];
		const String type = s.get("type", String());
		String line;
		bool fragile = s.get("fragile", false);
		if (type == "wait_for_screen") {
			line = "t.wait_for_screen(" + script_literal(s["document"]) + ")";
		} else if (type == "wait_for") {
			line = "t.wait_for(" + script_literal(s["target"]) + ")";
		} else if (type == "click") {
			const int button = s.get("button", 1);
			line = "t.click(" + script_literal(s["target"]) + (button != 1 ? ", " + itos(button) : String()) + ")";
		} else if (type == "double_click") {
			line = "t.double_click(" + script_literal(s["target"]) + ")";
		} else if (type == "drag") {
			line = "t.drag(" + script_literal(s["target"]) + ", " + script_literal(s["to"]) + ")";
			fragile = fragile || bool(s.get("to_fragile", false));
		} else if (type == "type") {
			line = "t.type_text(" + script_literal(s["text"]) + ", " + script_literal(s["target"]) + ")";
		} else if (type == "key") {
			const int64_t code = s["key"];
			const String name = key_constant(code);
			line = "t.press_key(" + (name.is_empty() ? itos(code) : name);
			if (bool(s.get("shift", false)) || bool(s.get("ctrl", false)) || bool(s.get("alt", false))) {
				line += String(", ") + (bool(s.get("shift", false)) ? "true" : "false") + ", " + (bool(s.get("ctrl", false)) ? "true" : "false") + ", " + (bool(s.get("alt", false)) ? "true" : "false");
			}
			line += ")";
		} else if (type == "action") {
			const int player = s.get("player", 0);
			line = "t.press_action(&" + script_literal(s["action"]) + (player != 0 ? ", 0.0, " + itos(player) : String()) + ")";
		} else if (type == "scroll") {
			const auto number = [](double p_value) { return Math::is_equal_approx(p_value, Math::round(p_value)) ? itos((int64_t)Math::round(p_value)) : rtos(p_value); };
			line = "t.scroll(" + script_literal(s["target"]) + ", Vector2(" + number(double(s["dx"])) + ", " + number(double(s["dy"])) + "))";
		} else {
			continue;
		}
		out += "\t" + line + (fragile ? "  # fragile: it picks the element by its place in the page" : "") + "\n";
	}
	out += "\treturn t.get_failure_count() == 0\n";
	return out;
}

String HtmlUIRecorder::get_gdscript() const {
	return to_script(get_steps(), source);
}

// ---------------------------------------------------------------------------------------------------------------------
// Recording

Ref<HtmlUIRecorder> HtmlUIRecorder::create(::Node *p_target) {
	ERR_FAIL_NULL_V_MSG(p_target, Ref<HtmlUIRecorder>(), "HtmlUIRecorder.create() needs an HtmlView or an HtmlScreenStack.");
	// A screen of a stack is recorded with its stack: the screens change, and the script has to follow them.
	if (HtmlScreenStack *stack = Object::cast_to<HtmlScreenStack>(p_target->get_parent())) {
		if (Object::cast_to<HtmlView>(p_target)) {
			p_target = stack;
		}
	}
	ERR_FAIL_COND_V_MSG(!Object::cast_to<HtmlView>(p_target) && !Object::cast_to<HtmlScreenStack>(p_target), Ref<HtmlUIRecorder>(), "HtmlUIRecorder.create() needs an HtmlView or an HtmlScreenStack.");
	Ref<HtmlUIRecorder> r;
	r.instantiate();
	r->target_id = p_target->get_instance_id();
	return r;
}

bool HtmlUIRecorder::start() {
	HtmlView *view = _current_view();
	if (recording || (!view && !_stack())) {
		return false;
	}
	clear();
	recording = true;
	if (view) {
		source = view->get_base_path();
	}
	screen = _stack() ? _screen_name() : String();
	_snapshot(view, seen_visible, seen_disabled);
	if (_stack() && !screen.is_empty()) {
		Dictionary wait; // the script starts by checking it is on the screen it was recorded on
		wait["type"] = "wait_for_screen";
		wait["document"] = screen;
		_emit(wait);
	}
	_active().push_back(this);
	HtmlView::input_tap = &HtmlUIRecorder::_tap;
	return true;
}

String HtmlUIRecorder::stop() {
	if (!recording) {
		return get_gdscript();
	}
	_flush_typing();
	press = Press();
	_check_screen(); // what the last step opened
	recording = false;
	Vector<HtmlUIRecorder *> &active = _active();
	active.erase(this);
	if (active.is_empty()) {
		HtmlView::input_tap = nullptr;
	}
	return get_gdscript();
}

Array HtmlUIRecorder::get_steps() const {
	Array out;
	for (const Dictionary &d : steps) {
		out.push_back(d.duplicate());
	}
	return out;
}

PackedStringArray HtmlUIRecorder::get_warnings() const {
	PackedStringArray out;
	for (const String &w : warnings) {
		out.push_back(w);
	}
	return out;
}

Error HtmlUIRecorder::save(const String &p_path) const {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	ERR_FAIL_COND_V_MSG(f.is_null(), FileAccess::get_open_error(), vformat("HtmlUIRecorder: cannot write '%s'.", p_path));
	f->store_string(get_gdscript());
	return OK;
}

void HtmlUIRecorder::clear() {
	steps.clear();
	warnings.clear();
	seen_visible.clear();
	seen_disabled.clear();
	held_actions.clear();
	press = Press();
	typing = Typing();
	last_event = ObjectID();
	last_source = ObjectID();
}

HtmlUIRecorder::~HtmlUIRecorder() {
	if (recording) {
		Vector<HtmlUIRecorder *> &active = _active();
		active.erase(this);
		if (active.is_empty()) {
			HtmlView::input_tap = nullptr;
		}
	}
}

void HtmlUIRecorder::_bind_methods() {
	ClassDB::bind_static_method("HtmlUIRecorder", D_METHOD("create", "target"), &HtmlUIRecorder::create);
	ClassDB::bind_method(D_METHOD("start"), &HtmlUIRecorder::start);
	ClassDB::bind_method(D_METHOD("stop"), &HtmlUIRecorder::stop);
	ClassDB::bind_method(D_METHOD("is_recording"), &HtmlUIRecorder::is_recording);
	ClassDB::bind_method(D_METHOD("get_steps"), &HtmlUIRecorder::get_steps);
	ClassDB::bind_method(D_METHOD("get_warnings"), &HtmlUIRecorder::get_warnings);
	ClassDB::bind_method(D_METHOD("get_gdscript"), &HtmlUIRecorder::get_gdscript);
	ClassDB::bind_method(D_METHOD("save", "path"), &HtmlUIRecorder::save);
	ClassDB::bind_method(D_METHOD("clear"), &HtmlUIRecorder::clear);
	ClassDB::bind_static_method("HtmlUIRecorder", D_METHOD("steps_to_script", "steps", "source"), &HtmlUIRecorder::to_script, DEFVAL(String()));
	ADD_SIGNAL(MethodInfo("step_recorded", PropertyInfo(Variant::DICTIONARY, "step")));
}
