/**************************************************************************/
/*  test_html_ui_disabled_reuse.h                                         */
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

#include "core/input/input_event.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// What a disabled form control gets of a click (as recorded in Chrome), and an element made where another was just removed: it gets the same
// NodeId, and nothing that was kept for the old one.

namespace TestHtmlUIDisabledReuse {

using namespace HtmlUI;

struct Log : public Object {
	String text;
	void on(const Ref<HtmlEvent> &p_event) {
		const Ref<HtmlElement> at = p_event->get_current_target();
		text += (text.is_empty() ? "" : " ") + p_event->get_type() + "@" + (at.is_valid() ? at->get_id() : String("?"));
	}
	void listen(HtmlView *p_view, const String &p_id, const Vector<String> &p_types) {
		for (const String &type : p_types) {
			p_view->get_element_by_id(p_id)->add_event_listener(type, callable_mp(this, &Log::on));
		}
	}
	String take() {
		const String t = text;
		text = String();
		return t;
	}
};

static void click_at(HtmlView *p_view, const Vector2 &p_pos, bool p_touch) {
	for (const bool pressed : { true, false }) {
		Ref<InputEventMouseButton> e;
		e.instantiate();
		e->set_position(p_pos);
		e->set_global_position(p_pos);
		e->set_button_index(MouseButton::LEFT);
		e->set_pressed(pressed);
		e->set_button_mask(pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
		if (p_touch) {
			e->set_device(InputEvent::DEVICE_ID_EMULATION); // what the engine makes of a tap
		}
		p_view->gui_input(e);
	}
}

static void press_key(HtmlView *p_view, Key p_key) {
	for (const bool pressed : { true, false }) {
		Ref<InputEventKey> e;
		e.instantiate();
		e->set_keycode(p_key);
		e->set_physical_keycode(p_key);
		e->set_pressed(pressed);
		p_view->gui_input(e);
	}
}

static void press_pad(HtmlView *p_view) {
	for (const bool pressed : { true, false }) {
		Ref<InputEventJoypadButton> e;
		e.instantiate();
		e->set_button_index(JoyButton::A);
		e->set_pressed(pressed);
		p_view->gui_input(e);
	}
}

TEST_CASE("[HtmlUI][Input][Disabled] a disabled control gets no mousedown, mouseup or click, and nothing above it does") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->load_html_string("<style>body{margin:0} button,input,#o{position:absolute;left:0;width:200px;height:40px;padding:0;margin:0;border:0}</style><div id='par'>"
						   "<button id='b' disabled style='top:0'><span id='s' style='display:block;width:60px;height:40px'>x</span></button>"
						   "<button id='on' style='top:50px'>on</button>"
						   "<fieldset id='fs' disabled><legend><button id='lg' style='top:150px'>legend</button></legend><button id='fb' style='top:100px'>f</button><input id='fc' type='checkbox' style='top:200px'></fieldset></div>");
	view->update_now();
	Log log;
	const Vector<String> types = { "mousedown", "mouseup", "click" };
	for (const char *id : { "par", "b", "s", "on", "fb", "lg", "fc" }) {
		log.listen(view, id, types);
	}
	for (const bool touch : { false, true }) {
		click_at(view, Vector2(150, 20), touch);
		CHECK(log.take() == "");
		click_at(view, Vector2(20, 20), touch); // what is inside the button gets them, the button does not
		CHECK(log.take() == "mousedown@s mouseup@s click@s");
		click_at(view, Vector2(100, 70), touch);
		CHECK(log.take() == "mousedown@on mousedown@par mouseup@on mouseup@par click@on click@par");
		click_at(view, Vector2(100, 120), touch);
		CHECK(log.take() == "");
		click_at(view, Vector2(100, 170), touch); // the first legend's controls are not disabled by the fieldset
		CHECK(log.take() == "mousedown@lg mousedown@par mouseup@lg mouseup@par click@lg click@par");
		click_at(view, Vector2(100, 220), touch);
		CHECK(log.take() == "");
		CHECK_FALSE(view->get_element_by_id("fc")->has_attribute("checked"));
	}
	// The pointer events still come.
	log.listen(view, "b", { "pointerdown", "pointerup" });
	click_at(view, Vector2(150, 20), false);
	CHECK(log.take() == "pointerdown@b pointerup@b");
	// Asked for by a script.
	for (const char *id : { "b", "fb", "fc" }) {
		view->get_element_by_id(id)->click();
	}
	CHECK(log.take() == "");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Input][Disabled] a button disabled while it has the focus is not activated by the keyboard or a gamepad") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 200));
	view->load_html_string("<button id='b'>Go</button>");
	view->update_now();
	Log log;
	log.listen(view, "b", { "click" });
	view->get_element_by_id("b")->focus();
	press_key(view, Key::ENTER);
	press_key(view, Key::SPACE);
	press_pad(view);
	CHECK(log.take() == "click@b click@b click@b");
	view->get_element_by_id("b")->set_attribute("disabled", "");
	press_key(view, Key::ENTER);
	press_key(view, Key::SPACE);
	press_pad(view);
	CHECK(log.take() == "");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Style][NodeReuse] an element made where another was removed starts its own animation") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 200));
	view->load_html_string("<style>@keyframes up{from{opacity:0;width:10px}to{opacity:1;width:110px}} .ghost{height:10px;animation:up 1s linear forwards}</style><div id='list'><div class='ghost' id='g0'></div></div>");
	view->process_frame_for_test(0.0);
	Log log;
	log.listen(view, "list", { "animationend" });
	const auto width = [&](const String &p_id) { return (float)view->get_element_by_id(p_id)->get_bounding_rect().size.x; };
	for (int i = 0; i < 4; i++) {
		const String id = vformat("g%d", i);
		view->process_frame_for_test(0.5);
		CHECK_MESSAGE(Math::abs(width(id) - 60.0f) < 1.0f, vformat("%s half way: %f", id, width(id)));
		CHECK(log.take() == "");
		view->process_frame_for_test(0.6);
		view->process_frame_for_test(0.0);
		CHECK_MESSAGE(log.take() == "animationend@list", id);
		const NodeId old = view->get_element_by_id(id)->get_node();
		view->get_element_by_id(id)->remove();
		view->free_detached_elements(); // the next frame: nothing holds it
		Ref<HtmlElement> next = view->create_element("div");
		next->set_attribute("id", vformat("g%d", i + 1));
		next->add_class("ghost");
		view->get_element_by_id("list")->append_child(next);
		CHECK_MESSAGE(next->get_node() == old, "the test is about a reused id");
		view->process_frame_for_test(0.0);
	}
	memdelete(view);
}

} // namespace TestHtmlUIDisabledReuse
