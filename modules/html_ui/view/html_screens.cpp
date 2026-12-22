/**************************************************************************/
/*  html_screens.cpp                                                      */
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

#include "html_screens.h"

#include "core/input/input_map.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

static const char *const state_names[] = { "entering", "active", "inactive", "leaving" };
static const char *const state_classes[] = { "-godot-screen-entering", "-godot-screen-active", "-godot-screen-inactive", "-godot-screen-leaving" };

void HtmlScreenStack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("push", "screen", "options"), &HtmlScreenStack::push, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("replace", "screen", "options"), &HtmlScreenStack::replace, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("pop", "result"), &HtmlScreenStack::pop, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("back"), &HtmlScreenStack::back);
	ClassDB::bind_method(D_METHOD("route_action", "action", "pressed", "strength"), &HtmlScreenStack::route_action, DEFVAL(true), DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("clear"), &HtmlScreenStack::clear);
	ClassDB::bind_method(D_METHOD("get_top"), &HtmlScreenStack::get_top);
	ClassDB::bind_method(D_METHOD("get_depth"), &HtmlScreenStack::get_depth);
	ClassDB::bind_method(D_METHOD("get_screens"), &HtmlScreenStack::get_screens);
	ClassDB::bind_method(D_METHOD("get_screen_state", "screen"), &HtmlScreenStack::get_screen_state);
	ClassDB::bind_method(D_METHOD("set_transition_timeout", "seconds"), &HtmlScreenStack::set_transition_timeout);
	ClassDB::bind_method(D_METHOD("get_transition_timeout"), &HtmlScreenStack::get_transition_timeout);
	ClassDB::bind_method(D_METHOD("set_allow_pop_root", "allow"), &HtmlScreenStack::set_allow_pop_root);
	ClassDB::bind_method(D_METHOD("get_allow_pop_root"), &HtmlScreenStack::get_allow_pop_root);
	ClassDB::bind_method(D_METHOD("set_handle_back", "handle"), &HtmlScreenStack::set_handle_back);
	ClassDB::bind_method(D_METHOD("get_handle_back"), &HtmlScreenStack::get_handle_back);
	ClassDB::bind_method(D_METHOD("set_stylesheets", "stylesheets"), &HtmlScreenStack::set_stylesheets);
	ClassDB::bind_method(D_METHOD("get_stylesheets"), &HtmlScreenStack::get_stylesheets);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transition_timeout", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:s"), "set_transition_timeout", "get_transition_timeout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "allow_pop_root"), "set_allow_pop_root", "get_allow_pop_root");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "handle_back"), "set_handle_back", "get_handle_back");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "stylesheets", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("CssStyleSheet")), "set_stylesheets", "get_stylesheets");

	ADD_SIGNAL(MethodInfo("screen_pushed", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView")));
	ADD_SIGNAL(MethodInfo("screen_popped", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView"), PropertyInfo(Variant::NIL, "result", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("screen_removed", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView")));
	ADD_SIGNAL(MethodInfo("back_requested", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView")));

	BIND_ENUM_CONSTANT(STATE_ENTERING);
	BIND_ENUM_CONSTANT(STATE_ACTIVE);
	BIND_ENUM_CONSTANT(STATE_INACTIVE);
	BIND_ENUM_CONSTANT(STATE_LEAVING);
}

void HtmlScreenStack::set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets) {
	stylesheets.clear();
	for (int i = 0; i < p_sheets.size(); i++) {
		Ref<CssStyleSheet> s = p_sheets[i];
		if (s.is_valid()) {
			stylesheets.push_back(s);
		}
	}
}

TypedArray<CssStyleSheet> HtmlScreenStack::get_stylesheets() const {
	TypedArray<CssStyleSheet> r;
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		r.push_back(s);
	}
	return r;
}

void HtmlScreenStack::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			set_process_input(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_tick(get_process_delta_time());
		} break;
		case NOTIFICATION_WM_GO_BACK_REQUEST: {
			if (handle_back) {
				back(); // the Android back button
			}
		} break;
	}
}

HtmlView *HtmlScreenStack::_make_view(const Variant &p_screen) {
	HtmlView *view = nullptr;
	if (p_screen.get_type() == Variant::OBJECT) {
		Object *object = p_screen;
		view = Object::cast_to<HtmlView>(object);
		if (!view) {
			Ref<HtmlDocument> doc = p_screen;
			ERR_FAIL_COND_V_MSG(doc.is_null(), nullptr, "A screen is an HtmlView, an HtmlDocument, the path of a .html file or the tag of a registered component.");
			view = memnew(HtmlView);
			view->set_document(doc);
		}
	} else if (p_screen.get_type() == Variant::STRING || p_screen.get_type() == Variant::STRING_NAME) {
		const String text = p_screen;
		ERR_FAIL_COND_V_MSG(text.is_empty(), nullptr, "A screen needs a document path or a component tag.");
		view = memnew(HtmlView);
		if (text.contains("/") || text.ends_with(".html")) {
			Ref<HtmlDocument> doc = ResourceLoader::load(text, "HtmlDocument");
			if (doc.is_null()) {
				memdelete(view);
				ERR_FAIL_V_MSG(nullptr, vformat("Could not load the screen document '%s'.", text));
			}
			view->set_document(doc);
		} else {
			view->load_html_string(vformat("<%s></%s>", text, text));
		}
	} else {
		ERR_FAIL_V_MSG(nullptr, "A screen is an HtmlView, an HtmlDocument, the path of a .html file or the tag of a registered component.");
	}
	if (!stylesheets.is_empty()) {
		TypedArray<CssStyleSheet> sheets = view->get_stylesheets();
		for (const Ref<CssStyleSheet> &s : stylesheets) {
			sheets.push_back(s);
		}
		view->set_stylesheets(sheets);
	}
	view->set_external_action_routing(true);
	return view;
}

void HtmlScreenStack::_fire(HtmlView *p_view, const String &p_type) {
	Ref<HtmlElement> root = p_view->get_document_element();
	if (root.is_valid()) {
		Ref<HtmlEvent> ev = HtmlEvent::create(p_type, false, false);
		root->dispatch_event(ev);
	}
}

void HtmlScreenStack::_set_state(Screen &p_screen, State p_state) {
	p_screen.state = p_state;
	Ref<HtmlElement> root = p_screen.view->get_document_element();
	if (root.is_null()) {
		return;
	}
	for (int i = 0; i < 4; i++) {
		if (i != p_state) {
			root->remove_class(state_classes[i]);
		}
	}
	root->add_class(state_classes[p_state]);
	root->set_attribute("data-state", state_names[p_state]);
}

// Makes the top screen the active one: input and focus come back to it, and it hears `screen-enter`.
void HtmlScreenStack::_activate_top() {
	if (screens.is_empty()) {
		return;
	}
	Screen &top = screens.write[screens.size() - 1];
	top.view->set_inert(false);
	if (top.state != STATE_ENTERING) {
		_set_state(top, STATE_ACTIVE);
	}
	if (top.view->is_inside_tree() && !top.view->has_focus()) {
		top.view->grab_focus();
	}
	top.view->focus_first(HtmlInputDevice::get_device() != HtmlInputDevice::DEVICE_KEYBOARD);
	_fire(top.view, "screen-enter");
}

// The screens under the topmost one that is past its enter transition and `hide_below` are hidden (not drawn, not updated); the others show.
void HtmlScreenStack::_apply_hide_below() {
	int cover = -1;
	for (int i = screens.size() - 1; i >= 0 && cover < 0; i--) {
		if (screens[i].hides_below && screens[i].state != STATE_ENTERING) {
			cover = i;
		}
	}
	for (int i = 0; i < screens.size(); i++) {
		Screen &s = screens.write[i];
		const bool hide = i < cover;
		if (hide != s.hidden) {
			s.hidden = hide;
			s.view->set_visible(!hide);
		}
	}
}

HtmlView *HtmlScreenStack::push(const Variant &p_screen, const Dictionary &p_options) {
	HtmlView *view = _make_view(p_screen);
	ERR_FAIL_NULL_V(view, nullptr);
	const bool blocks = p_options.get("blocks_input", true);
	if (!screens.is_empty()) {
		Screen &below = screens.write[screens.size() - 1];
		_fire(below.view, "screen-leave");
		if (below.state != STATE_ENTERING) {
			_set_state(below, STATE_INACTIVE);
		}
		if (blocks) {
			below.view->set_inert(true);
		}
	}
	if (view->get_parent() != this) {
		if (view->get_parent()) {
			view->get_parent()->remove_child(view);
		}
		add_child(view);
	}
	view->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	Screen s;
	s.view = view;
	s.blocks_input = blocks;
	s.hides_below = p_options.get("hide_below", false);
	screens.push_back(s);
	_set_state(screens.write[screens.size() - 1], STATE_ENTERING);
	view->update_now(); // the entering style is computed before the active one replaces it, so the transition has a start
	_activate_top();
	emit_signal(SNAME("screen_pushed"), view);
	return view;
}

void HtmlScreenStack::_begin_leave(Screen p_screen, const Variant &p_result) {
	_fire(p_screen.view, "screen-leave");
	p_screen.view->set_inert(true);
	p_screen.view->set_mouse_filter(MOUSE_FILTER_IGNORE); // it is on top until its transition ends, and must not eat the clicks meant for what is under it
	_set_state(p_screen, STATE_LEAVING);
	p_screen.view->update_now();
	p_screen.frames = 0;
	p_screen.time = 0.0f;
	p_screen.result = p_result;
	leaving.push_back(p_screen);
	emit_signal(SNAME("screen_popped"), p_screen.view, p_result);
}

HtmlView *HtmlScreenStack::pop(const Variant &p_result) {
	ERR_FAIL_COND_V(screens.is_empty(), nullptr);
	const Screen top = screens[screens.size() - 1];
	screens.remove_at(screens.size() - 1);
	_begin_leave(top, p_result);
	_activate_top();
	_apply_hide_below(); // what the leaving screen covered shows again under it
	return top.view;
}

HtmlView *HtmlScreenStack::replace(const Variant &p_screen, const Dictionary &p_options) {
	if (screens.is_empty()) {
		return push(p_screen, p_options);
	}
	HtmlView *view = _make_view(p_screen);
	ERR_FAIL_NULL_V(view, nullptr);
	const Screen top = screens[screens.size() - 1];
	screens.remove_at(screens.size() - 1);
	_begin_leave(top, Variant());
	if (view->get_parent() != this) {
		if (view->get_parent()) {
			view->get_parent()->remove_child(view);
		}
		add_child(view);
	}
	view->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	Screen s;
	s.view = view;
	s.blocks_input = p_options.get("blocks_input", true);
	s.hides_below = p_options.get("hide_below", false);
	screens.push_back(s);
	_set_state(screens.write[screens.size() - 1], STATE_ENTERING);
	view->update_now();
	_activate_top();
	emit_signal(SNAME("screen_pushed"), view);
	return view;
}

bool HtmlScreenStack::back() {
	if (screens.is_empty()) {
		return false;
	}
	HtmlView *top = screens[screens.size() - 1].view;
	if (top->request_cancel()) {
		return true; // a modal dialog took it, or the screen handles `cancel` itself
	}
	if (screens.size() <= 1 && !allow_pop_root) {
		emit_signal(SNAME("back_requested"), top);
		return false;
	}
	pop();
	return true;
}

bool HtmlScreenStack::route_action(const StringName &p_action, bool p_pressed, float p_strength) {
	actions_down[p_action] = p_pressed;
	return _route(p_action, p_pressed, false, p_strength, Ref<InputEvent>());
}

// A screen is cleared from the handler of one of its own buttons (the click that starts the game), so it must not be freed under that
// handler: with a main loop it goes at the end of the frame.
static void _dispose_screen(HtmlView *p_view) {
	if (SceneTree::get_singleton()) {
		p_view->queue_free();
	} else {
		memdelete(p_view);
	}
}

void HtmlScreenStack::clear() {
	for (const Screen &s : screens) {
		if (s.view->get_parent() == this) {
			remove_child(s.view);
		}
		_dispose_screen(s.view);
	}
	screens.clear();
	for (const Screen &s : leaving) {
		if (s.view->get_parent() == this) {
			remove_child(s.view);
		}
		_dispose_screen(s.view);
	}
	leaving.clear();
}

HtmlView *HtmlScreenStack::get_top() const {
	return screens.is_empty() ? nullptr : screens[screens.size() - 1].view;
}

TypedArray<HtmlView> HtmlScreenStack::get_screens() const {
	TypedArray<HtmlView> r;
	for (const Screen &s : screens) {
		r.push_back(s.view);
	}
	return r;
}

HtmlScreenStack::State HtmlScreenStack::get_screen_state(HtmlView *p_view) const {
	for (const Screen &s : screens) {
		if (s.view == p_view) {
			return s.state;
		}
	}
	for (const Screen &s : leaving) {
		if (s.view == p_view) {
			return s.state;
		}
	}
	return STATE_INACTIVE;
}

void HtmlScreenStack::_tick_entering() {
	for (int i = 0; i < screens.size(); i++) {
		Screen &s = screens.write[i];
		if (s.state == STATE_ENTERING && ++s.frames >= 2) {
			_set_state(s, i == screens.size() - 1 ? STATE_ACTIVE : STATE_INACTIVE);
		}
	}
	_apply_hide_below();
}

void HtmlScreenStack::step_states_for_test() {
	_tick_entering();
}

void HtmlScreenStack::_tick(double p_delta) {
	_tick_entering();
	for (int i = leaving.size() - 1; i >= 0; i--) {
		Screen &s = leaving.write[i];
		s.time += (float)p_delta;
		s.frames++;
		if ((s.frames >= 2 && !s.view->is_animating()) || s.time >= transition_timeout) {
			HtmlView *view = s.view;
			leaving.remove_at(i);
			emit_signal(SNAME("screen_removed"), view);
			if (view->get_parent() == this) {
				remove_child(view);
			}
			if (view->is_inside_tree()) {
				view->queue_free();
			} else {
				memdelete(view);
			}
		}
	}
}

void HtmlScreenStack::process_for_test(double p_delta) {
	for (const Screen &s : screens) {
		s.view->process_frame_for_test(p_delta);
	}
	for (const Screen &s : leaving) {
		s.view->process_frame_for_test(p_delta);
	}
	_tick(p_delta);
}

// Actions go to the top screen first and then down through the screens that are still active (a screen that blocks input leaves
// the ones below inert), until a handler stops one. What nobody took and is ui_cancel goes back.
bool HtmlScreenStack::_route(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event) {
	for (int i = screens.size() - 1; i >= 0; i--) {
		HtmlView *view = screens[i].view;
		if (view->is_inert()) {
			break;
		}
		if (view->dispatch_action(p_action, p_pressed, p_echo, p_strength, p_event)) {
			return true;
		}
	}
	if (p_pressed && !p_echo && handle_back && String(p_action) == "ui_cancel") {
		return back();
	}
	return false;
}

void HtmlScreenStack::input(const Ref<InputEvent> &p_event) {
	if (p_event.is_null()) {
		return;
	}
	InputMap *map = InputMap::get_singleton();
	const bool relevant = p_event->is_class("InputEventKey") || p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion") || p_event->is_class("InputEventMouseButton") || p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventAction");
	if (screens.is_empty() || !is_visible_in_tree()) {
		// Nothing to route to, but a key that closed the last screen is released now: remember that, or the action stays "held" and the next
		// real press is taken for a repeat and lost.
		if (map && relevant && !actions_down.is_empty()) {
			Vector<StringName> held;
			HtmlInputDevice::actions_for_event(p_event, held);
			for (const StringName &name : held) {
				const bool down = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
				if (!down && actions_down.has(name)) {
					actions_down[name] = false;
				}
			}
		}
		return;
	}
	for (const Screen &s : screens) {
		s.view->note_input_event(p_event);
	}
	if (!map || !relevant) {
		return;
	}
	bool consumed = false;
	Vector<StringName> names;
	HtmlInputDevice::actions_for_event(p_event, names);
	for (const StringName &name : names) {
		const bool now = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
		const bool was = actions_down.has(name) && actions_down[name];
		bool echo = false;
		if (now && was) {
			if (!p_event->is_echo()) {
				continue;
			}
			echo = true;
		} else if (!now && !was) {
			continue;
		}
		actions_down[name] = now;
		if (_route(name, now, echo, p_event->is_action(name) ? p_event->get_action_strength(name) : (now ? 1.0f : 0.0f), p_event)) {
			consumed = true;
		}
	}
	if (consumed && is_inside_tree()) {
		get_viewport()->set_input_as_handled();
	}
}
