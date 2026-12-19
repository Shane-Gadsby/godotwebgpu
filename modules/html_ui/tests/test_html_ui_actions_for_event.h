/**************************************************************************/
/*  test_html_ui_actions_for_event.h                                      */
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

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_input_glyphs.h"

// HtmlInputDevice::actions_for_event() asks is_action() only of the actions that have an input of the event's own kind: it must give the
// same actions, in the same order, as asking every action, for every kind of event and when an action has inputs of several kinds.

namespace TestHtmlUIActionsForEvent {

using namespace HtmlUI;

static Vector<StringName> brute_force(const Ref<InputEvent> &p_event) {
	Vector<StringName> out;
	const TypedArray<StringName> names = InputMap::get_singleton()->get_actions();
	for (int i = 0; i < names.size(); i++) {
		if (p_event->is_action(names[i])) {
			out.push_back(names[i]);
		}
	}
	return out;
}

static Ref<InputEventKey> key(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_pressed(true);
	return k;
}

static Ref<InputEventMouseButton> mouse(MouseButton p_button) {
	Ref<InputEventMouseButton> m;
	m.instantiate();
	m->set_button_index(p_button);
	m->set_pressed(true);
	return m;
}

static Ref<InputEventJoypadButton> joy_button(JoyButton p_button) {
	Ref<InputEventJoypadButton> j;
	j.instantiate();
	j->set_button_index(p_button);
	j->set_pressed(true);
	return j;
}

static Ref<InputEventJoypadMotion> joy_axis(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> j;
	j.instantiate();
	j->set_axis(p_axis);
	j->set_axis_value(p_value);
	return j;
}

TEST_CASE("[SceneTree][HtmlUI][Input][Actions] the actions of an event are the ones asking every action finds") {
	InputMap *map = InputMap::get_singleton();
	const bool own_map = map == nullptr; // a bare test run has none
	if (own_map) {
		map = memnew(InputMap);
	}
	const StringName a_fire("html_test_fire"), a_jump("html_test_jump"), a_both("html_test_both"), a_axis("html_test_axis"), a_none("html_test_none");
	map->add_action(a_fire);
	map->action_add_event(a_fire, mouse(MouseButton::LEFT));
	map->add_action(a_jump);
	map->action_add_event(a_jump, key(Key::SPACE));
	map->add_action(a_both);
	map->action_add_event(a_both, key(Key::F5)); // several kinds on one action, the matching one second
	map->action_add_event(a_both, mouse(MouseButton::RIGHT));
	map->action_add_event(a_both, joy_button(JoyButton::X));
	map->add_action(a_axis);
	map->action_add_event(a_axis, joy_axis(JoyAxis::LEFT_X, 1.0f));
	map->add_action(a_none);

	Vector<Ref<InputEvent>> events;
	events.push_back(mouse(MouseButton::LEFT));
	events.push_back(mouse(MouseButton::RIGHT));
	events.push_back(mouse(MouseButton::MIDDLE));
	events.push_back(key(Key::SPACE));
	events.push_back(key(Key::F5));
	events.push_back(key(Key::ENTER)); // ui_accept
	events.push_back(key(Key::ESCAPE)); // ui_cancel
	events.push_back(joy_button(JoyButton::X));
	events.push_back(joy_button(JoyButton::A)); // ui_accept
	events.push_back(joy_axis(JoyAxis::LEFT_X, 1.0f));
	events.push_back(joy_axis(JoyAxis::LEFT_X, -1.0f));
	Ref<InputEventAction> action;
	action.instantiate();
	action->set_action(a_jump);
	action->set_pressed(true);
	events.push_back(action);
	Ref<InputEventScreenTouch> touch;
	touch.instantiate();
	touch->set_pressed(true);
	events.push_back(touch);

	bool any_found = false;
	for (const Ref<InputEvent> &event : events) {
		Vector<StringName> got;
		HtmlInputDevice::actions_for_event(event, got);
		Vector<StringName> want = brute_force(event);
		// The joypad A and B buttons add ui_accept and ui_cancel when the project gives them no gamepad input of their own.
		for (const StringName &name : want) {
			CHECK(got.has(name));
		}
		for (const StringName &name : got) {
			if (!want.has(name)) {
				CHECK((name == StringName("ui_accept") || name == StringName("ui_cancel")));
			}
		}
		if (!want.is_empty()) {
			any_found = true;
		}
	}
	CHECK(any_found);
	Vector<StringName> got;
	HtmlInputDevice::actions_for_event(mouse(MouseButton::RIGHT), got);
	CHECK(got.size() == 1);
	CHECK(got.has(a_both));
	got.clear();
	HtmlInputDevice::actions_for_event(key(Key::F5), got);
	CHECK(got.has(a_both));
	got.clear();
	HtmlInputDevice::actions_for_event(mouse(MouseButton::MIDDLE), got);
	CHECK(got.is_empty());
	got.clear();
	HtmlInputDevice::actions_for_event(action, got);
	CHECK(got.has(a_jump)); // an InputEventAction names its action

	// The actions are looked up again after every kind of change to the map.
	auto find = [](const Ref<InputEvent> &p_event) {
		Vector<StringName> names;
		HtmlInputDevice::actions_for_event(p_event, names);
		return names;
	};
	CHECK(!find(mouse(MouseButton::MIDDLE)).has(a_none));
	map->action_add_event(a_none, mouse(MouseButton::MIDDLE));
	CHECK(find(mouse(MouseButton::MIDDLE)).has(a_none));
	if (Input::get_singleton()) { // (asked whether the action is held; a bare test run has none)
		map->action_erase_event(a_none, mouse(MouseButton::MIDDLE));
		CHECK(!find(mouse(MouseButton::MIDDLE)).has(a_none));
	}
	const StringName a_new("html_test_new");
	map->add_action(a_new);
	map->action_add_event(a_new, mouse(MouseButton::MIDDLE));
	CHECK(find(mouse(MouseButton::MIDDLE)).has(a_new));
	map->erase_action(a_new);
	CHECK(!find(mouse(MouseButton::MIDDLE)).has(a_new));
	// A key given another code in place is the same kind: is_action() reads the code it has now.
	Ref<InputEventKey> rebound = key(Key::F6);
	map->action_add_event(a_none, rebound);
	CHECK(find(key(Key::F6)).has(a_none));
	rebound->set_keycode(Key::F7);
	CHECK(!find(key(Key::F6)).has(a_none));
	CHECK(find(key(Key::F7)).has(a_none));

	map->erase_action(a_fire);
	map->erase_action(a_jump);
	map->erase_action(a_both);
	map->erase_action(a_axis);
	map->erase_action(a_none);
	if (own_map) {
		memdelete(map);
	}
}

} // namespace TestHtmlUIActionsForEvent
