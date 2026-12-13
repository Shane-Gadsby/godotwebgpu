/**************************************************************************/
/*  test_html_ui_pad_drag.h                                               */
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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// A gamepad drag (task 252, the device card): B cancels what is carried, and a D-pad direction held down repeats.

namespace TestHtmlUIPadDrag {

static const char *SLOTS = "<style>body{margin:0} .s{width:100px;height:100px;float:left}</style>"
						   "<div class='s' id='s1' tabindex='0'><div id='i1' draggable='true' style='width:50px;height:50px'>i</div></div>"
						   "<div class='s' id='s2' tabindex='0'></div><div class='s' id='s3' tabindex='0'></div><div class='s' id='s4' tabindex='0'></div>";

static HtmlView *make_slots_view(Vector<String> &r_entered) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 100));
	view->load_html_string(SLOTS);
	view->update_now();
	view->process_frame_for_test(0.0);
	SceneTree::get_singleton()->get_root()->add_child(view);
	return view;
}

struct Entered : public Object {
	Vector<String> slots;
	void on_enter(const Ref<HtmlEvent> &p_event) { slots.push_back(String(p_event->get_current_target()->get_id())); }
	void on_over(const Ref<HtmlEvent> &p_event) { p_event->prevent_default(); }
};

static Ref<InputEventJoypadButton> joy(JoyButton p_button, bool p_pressed) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(p_button);
	jb->set_pressed(p_pressed);
	return jb;
}

struct PadMap {
	bool added_right = false;
	PadMap() {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action("ui_right")) {
			map->add_action("ui_right");
			added_right = true;
		}
		Ref<InputEventJoypadButton> e = joy(JoyButton::DPAD_RIGHT, true);
		if (!map->action_has_event("ui_right", e)) {
			map->action_add_event("ui_right", e);
		}
	}
	~PadMap() {
		if (added_right) {
			InputMap::get_singleton()->erase_action("ui_right");
		}
	}
};

static void setup(HtmlView *p_view, Entered &p_log) {
	for (const char *id : { "s1", "s2", "s3", "s4" }) {
		Ref<HtmlElement> el = p_view->get_element_by_id(id);
		el->add_event_listener("dragenter", callable_mp(&p_log, &Entered::on_enter));
		el->add_event_listener("dragover", callable_mp(&p_log, &Entered::on_over));
	}
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a pad's B button cancels a carried drag") {
	Vector<String> unused;
	HtmlView *view = make_slots_view(unused);
	Entered log;
	setup(view, log);
	view->get_element_by_id("s1")->focus();
	view->gui_input(joy(JoyButton::A, true)); // pick up
	REQUIRE(view->is_dragging());
	view->gui_input(joy(JoyButton::B, true));
	CHECK_FALSE(view->is_dragging());
	// With nothing carried B does nothing to the page.
	view->gui_input(joy(JoyButton::B, true));
	CHECK_FALSE(view->is_dragging());
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a D-pad direction held down repeats at a steady rate and stops when let go") {
	PadMap map;
	Vector<String> unused;
	HtmlView *view = make_slots_view(unused);
	Entered log;
	setup(view, log);
	view->get_element_by_id("s1")->focus();
	view->gui_input(joy(JoyButton::A, true));
	REQUIRE(view->is_dragging());
	log.slots.clear();

	Ref<InputEventJoypadButton> press = joy(JoyButton::DPAD_RIGHT, true);
	Input::get_singleton()->parse_input_event(press); // the held state the repeat reads, and the press itself (the view has the focus)
	CHECK(log.slots.size() == 1); // the press itself is one step: s2
	view->process_frame_for_test(0.2);
	CHECK(log.slots.size() == 1); // inside the delay (0.4 s)
	view->process_frame_for_test(0.25);
	CHECK(log.slots.size() == 2); // the delay has passed: s3
	view->process_frame_for_test(0.1);
	CHECK(log.slots.size() == 2);
	view->process_frame_for_test(0.1);
	CHECK(log.slots.size() == 3); // then every 0.18 s: s4
	CHECK(log.slots[0] == "s2");
	CHECK(log.slots[1] == "s3");
	CHECK(log.slots[2] == "s4");

	Input::get_singleton()->parse_input_event(joy(JoyButton::DPAD_RIGHT, false));
	log.slots.clear();
	view->process_frame_for_test(0.5);
	view->process_frame_for_test(0.5);
	CHECK(log.slots.is_empty()); // let go: nothing more (and s4 was the last slot anyway)
	view->cancel_drag();
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

} // namespace TestHtmlUIPadDrag
