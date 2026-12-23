/**************************************************************************/
/*  test_html_ui_pad_nav.h                                                */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// A held D-pad direction or stick steps the focus once and then repeats on a timer (task 607), and a focused range slider or select takes
// left and right from the pad instead of letting the focus go.

namespace TestHtmlUIPadNav {

static Ref<InputEventJoypadMotion> stick(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> jm;
	jm.instantiate();
	jm->set_axis(p_axis);
	jm->set_axis_value(p_value);
	return jm;
}

static Ref<InputEventJoypadButton> dpad(JoyButton p_button, bool p_pressed) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(p_button);
	jb->set_pressed(p_pressed);
	return jb;
}

// The four directions with the D-pad and the left stick, as the engine's own defaults have them (a test run may have no defaults).
struct PadMap {
	Vector<Pair<String, Ref<InputEvent>>> added_events;
	Vector<String> added_actions;
	void add(const char *p_action, const Ref<InputEvent> &p_event) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.5f);
			added_actions.push_back(p_action);
		}
		if (!map->action_has_event(p_action, p_event)) {
			map->action_add_event(p_action, p_event);
			added_events.push_back(Pair<String, Ref<InputEvent>>(p_action, p_event));
		}
	}
	PadMap() {
		add("ui_left", dpad(JoyButton::DPAD_LEFT, true));
		add("ui_right", dpad(JoyButton::DPAD_RIGHT, true));
		add("ui_left", stick(JoyAxis::LEFT_X, -1.0f));
		add("ui_right", stick(JoyAxis::LEFT_X, 1.0f));
		add("ui_up", dpad(JoyButton::DPAD_UP, true));
		add("ui_down", dpad(JoyButton::DPAD_DOWN, true));
	}
	~PadMap() {
		InputMap *map = InputMap::get_singleton();
		for (const Pair<String, Ref<InputEvent>> &e : added_events) {
			if (map->has_action(e.first)) {
				map->action_erase_event(e.first, e.second);
			}
		}
		for (const String &a : added_actions) {
			map->erase_action(a);
		}
		Input::get_singleton()->release_pressed_events();
	}
};

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(Size2(600, 200));
	view->load_html_string("<style>body{margin:0} button{width:60px;height:30px;margin:0;display:inline-block}</style>" + p_html);
	view->update_now();
	return view;
}

static String focused_id(HtmlView *p_view) {
	Ref<HtmlElement> f = p_view->get_focused_element();
	return f.is_valid() ? String(f->get_id()) : String();
}

static const char *ROW = "<button id='a'>a</button><button id='b'>b</button><button id='c'>c</button><button id='d'>d</button><button id='e'>e</button>";

TEST_CASE("[SceneTree][HtmlUI][Input] a stick held over steps the focus once, not once for every motion event") {
	PadMap map;
	HtmlView *view = make_view(ROW);
	view->get_element_by_id("a")->focus();
	for (int i = 0; i < 10; i++) {
		view->gui_input(stick(JoyAxis::LEFT_X, 0.8f + 0.005f * i)); // the stream a held stick sends
	}
	CHECK(focused_id(view) == "b");
	// Let go (back under the dead zone), push again: one more step.
	view->gui_input(stick(JoyAxis::LEFT_X, 0.1f));
	view->gui_input(stick(JoyAxis::LEFT_X, 0.9f));
	view->gui_input(stick(JoyAxis::LEFT_X, 0.92f));
	CHECK(focused_id(view) == "c");
	// Pushed across to the other side without a pause in between: the other direction is a new push.
	view->gui_input(stick(JoyAxis::LEFT_X, -0.9f));
	view->gui_input(stick(JoyAxis::LEFT_X, -0.95f));
	CHECK(focused_id(view) == "b");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input] a held stick repeats after the delay at the interval, and stops when it is let go") {
	PadMap map;
	HtmlView *view = make_view(ROW);
	view->get_element_by_id("a")->focus();
	Ref<InputEventJoypadMotion> push = stick(JoyAxis::LEFT_X, 0.9f);
	Input::get_singleton()->parse_input_event(push); // the held state the repeat reads (the view is not in the tree: it gets the events below)
	view->gui_input(push);
	CHECK(focused_id(view) == "b");
	view->process_frame_for_test(0.3);
	CHECK(focused_id(view) == "b"); // inside the delay (0.4 s)
	view->process_frame_for_test(0.15);
	CHECK(focused_id(view) == "c"); // the delay has passed
	view->process_frame_for_test(0.05);
	CHECK(focused_id(view) == "c");
	view->process_frame_for_test(0.05);
	CHECK(focused_id(view) == "d"); // then every 0.14 s
	Ref<InputEventJoypadMotion> let_go = stick(JoyAxis::LEFT_X, 0.0f);
	Input::get_singleton()->parse_input_event(let_go);
	view->gui_input(let_go);
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(1.0);
	CHECK(focused_id(view) == "d");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input] a stick the engine no longer holds stops repeating even if no release event came") {
	PadMap map;
	HtmlView *view = make_view(ROW);
	view->get_element_by_id("a")->focus();
	Ref<InputEventJoypadMotion> push = stick(JoyAxis::LEFT_X, 0.9f);
	Input::get_singleton()->parse_input_event(push);
	view->gui_input(push);
	CHECK(focused_id(view) == "b");
	Input::get_singleton()->parse_input_event(stick(JoyAxis::LEFT_X, 0.0f)); // the stick went back: the action is up, the view saw nothing
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(1.0);
	CHECK(focused_id(view) == "b");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input] the D-pad changes a focused range slider and repeats while held") {
	PadMap map;
	HtmlView *view = make_view("<button id='a'>a</button><input id='r' type='range' min='0' max='20' step='1' value='10'><button id='b'>b</button>");
	Ref<HtmlElement> r = view->get_element_by_id("r");
	r->focus();
	view->gui_input(dpad(JoyButton::DPAD_LEFT, true));
	CHECK(r->get_value() == "9");
	CHECK(focused_id(view) == "r");
	view->gui_input(dpad(JoyButton::DPAD_LEFT, false));
	view->gui_input(dpad(JoyButton::DPAD_RIGHT, true));
	CHECK(r->get_value() == "10");
	// Held: one more step after the delay, then at the interval.
	Input::get_singleton()->parse_input_event(dpad(JoyButton::DPAD_RIGHT, true));
	view->process_frame_for_test(0.45);
	CHECK(r->get_value() == "11");
	view->process_frame_for_test(0.14);
	CHECK(r->get_value() == "12");
	CHECK(focused_id(view) == "r");
	view->gui_input(dpad(JoyButton::DPAD_RIGHT, false));
	Input::get_singleton()->parse_input_event(dpad(JoyButton::DPAD_RIGHT, false));
	view->process_frame_for_test(1.0);
	CHECK(r->get_value() == "12");
	// A stick does the same, one step for the push however many motion events it sends.
	for (int i = 0; i < 6; i++) {
		view->gui_input(stick(JoyAxis::LEFT_X, -0.85f));
	}
	CHECK(r->get_value() == "11");
	CHECK(focused_id(view) == "r");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input] up and down still leave a horizontal range") {
	PadMap map;
	HtmlView *view = make_view("<button id='a'>a</button><br><input id='r' type='range' min='0' max='20' value='10'><br><button id='b'>b</button>");
	Ref<HtmlElement> r = view->get_element_by_id("r");
	r->focus();
	view->gui_input(dpad(JoyButton::DPAD_DOWN, true));
	CHECK(focused_id(view) == "b");
	view->gui_input(dpad(JoyButton::DPAD_DOWN, false));
	r->focus();
	view->gui_input(dpad(JoyButton::DPAD_UP, true));
	CHECK(focused_id(view) == "a");
	CHECK(r->get_value() == "10");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input] the D-pad steps a drop-down select left and right without opening it") {
	PadMap map;
	HtmlView *view = make_view("<button id='a'>a</button><select id='s'><option value='x'>X</option><option value='y'>Y</option><option value='z'>Z</option></select>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	s->focus();
	view->gui_input(dpad(JoyButton::DPAD_RIGHT, true));
	CHECK(s->get_value() == "y");
	CHECK(focused_id(view) == "s");
	view->gui_input(dpad(JoyButton::DPAD_RIGHT, false));
	view->gui_input(dpad(JoyButton::DPAD_LEFT, true));
	CHECK(s->get_value() == "x");
	CHECK(focused_id(view) == "s");
	memdelete(view);
}

} // namespace TestHtmlUIPadNav
