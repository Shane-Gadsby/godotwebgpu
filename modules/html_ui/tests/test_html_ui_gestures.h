/**************************************************************************/
/*  test_html_ui_gestures.h                                               */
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

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Gestures: long press, double tap, swipe, pinch and rotate from two touches, pinch and pan from a trackpad. Time is the
// test's: HtmlView::process_frame_for_test() advances the clock the gesture code reads.

namespace TestHtmlUIGestures {

using namespace HtmlUI;

struct Seen : public Object {
	Vector<String> log;
	Vector<Ref<HtmlEvent>> events;
	bool prevent = false;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_event->get_type() + "@" + p_name);
		events.push_back(p_event);
		if (prevent) {
			p_event->prevent_default();
		}
	}
	String joined() const { return String(",").join(log); }
	void clear() {
		log.clear();
		events.clear();
	}
};

static const char *gesture_types[] = { "-godot-long-press", "-godot-doubletap", "-godot-swipe", "-godot-gesturestart", "-godot-pinch", "-godot-rotate", "-godot-gestureend", "-godot-pan", "contextmenu" };

static HtmlView *make_view(const String &p_html, Seen &p_seen, const char *p_watch_id = "t") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->load_html_string(p_html);
	view->update_now();
	view->process_frame_for_test(0.0);
	Ref<HtmlElement> el = view->get_element_by_id(p_watch_id);
	REQUIRE(el.is_valid());
	for (const char *t : gesture_types) {
		el->add_event_listener(t, callable_mp(&p_seen, &Seen::on).bind(String(p_watch_id)));
	}
	return view;
}

// One 300x300 target at the top left.
static const char *PAGE = "<style>body{margin:0} #t{width:300px;height:300px}</style><div id='t'>t</div>";

static Ref<InputEventScreenTouch> touch(int p_index, const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(p_index);
	t->set_position(p_pos);
	t->set_pressed(p_pressed);
	return t;
}

static Ref<InputEventScreenDrag> touch_drag(int p_index, const Vector2 &p_pos, const Vector2 &p_relative) {
	Ref<InputEventScreenDrag> d;
	d.instantiate();
	d->set_index(p_index);
	d->set_position(p_pos);
	d->set_relative(p_relative);
	return d;
}

struct SettingScope {
	String name;
	Variant old;
	SettingScope(const String &p_name, const Variant &p_value) :
			name(p_name) {
		old = ProjectSettings::get_singleton()->get_setting(p_name);
		ProjectSettings::get_singleton()->set_setting(p_name, p_value);
	}
	~SettingScope() { ProjectSettings::get_singleton()->set_setting(name, old); }
};

TEST_CASE("[HtmlUI][Gestures] long press fires once after the hold, then asks for the context menu") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->process_frame_for_test(0.3);
	CHECK(seen.joined() == ""); // not yet
	view->process_frame_for_test(0.3);
	CHECK(seen.joined() == "-godot-long-press@t,contextmenu@t");
	CHECK(seen.events[0]->get_position() == Vector2(100, 100));
	CHECK(seen.events[0]->get_touch_count() == 1);
	CHECK(seen.events[1]->get_pointer_type() == "touch");
	view->process_frame_for_test(1.0);
	CHECK(seen.log.size() == 2); // once per touch
	view->gui_input(touch(0, Vector2(100, 100), false));
	// A long press is not a swipe or a tap.
	CHECK(seen.log.size() == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] long press: cancelled by moving, by cancelling the event, and tuned by the setting") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	// Moving past the slop before the time is up: no long press.
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->process_frame_for_test(0.3);
	view->gui_input(touch_drag(0, Vector2(130, 100), Vector2(30, 0)));
	view->process_frame_for_test(0.5);
	CHECK(seen.joined() == "");
	view->gui_input(touch(0, Vector2(130, 100), false));

	// preventDefault on the long press: no context menu.
	seen.clear();
	seen.prevent = true;
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->process_frame_for_test(0.6);
	CHECK(seen.joined() == "-godot-long-press@t");
	view->gui_input(touch(0, Vector2(100, 100), false));

	// The time is a project setting.
	seen.clear();
	seen.prevent = false;
	{
		SettingScope quick("html_ui/gestures/long_press_time", 200.0);
		view->gui_input(touch(0, Vector2(100, 100), true));
		view->process_frame_for_test(0.25);
		CHECK(seen.joined() == "-godot-long-press@t,contextmenu@t");
		view->gui_input(touch(0, Vector2(100, 100), false));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] double tap: two quick taps close together") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	auto tap = [&](const Vector2 &p_pos) {
		view->gui_input(touch(0, p_pos, true));
		view->process_frame_for_test(0.05);
		view->gui_input(touch(0, p_pos, false));
	};
	tap(Vector2(100, 100));
	CHECK(seen.joined() == "");
	view->process_frame_for_test(0.1);
	tap(Vector2(110, 105));
	CHECK(seen.joined() == "-godot-doubletap@t");
	CHECK(seen.events[0]->get_position() == Vector2(110, 105));
	// A third tap starts over.
	seen.clear();
	view->process_frame_for_test(0.1);
	tap(Vector2(110, 105));
	CHECK(seen.joined() == "");

	// Too slow.
	seen.clear();
	view->process_frame_for_test(0.6);
	tap(Vector2(100, 100));
	view->process_frame_for_test(0.5);
	tap(Vector2(100, 100));
	CHECK(seen.joined() == "");
	// Too far apart.
	view->process_frame_for_test(0.6);
	tap(Vector2(20, 20));
	view->process_frame_for_test(0.1);
	tap(Vector2(200, 200));
	CHECK(seen.joined() == "");
	// A wider window by the setting.
	{
		SettingScope wide("html_ui/gestures/double_tap_time", 1000.0);
		view->process_frame_for_test(1.5);
		tap(Vector2(100, 100));
		view->process_frame_for_test(0.7);
		tap(Vector2(100, 100));
		CHECK(seen.joined() == "-godot-doubletap@t");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] swipe: direction and velocity, and what is too short or too slow") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	auto swipe = [&](const Vector2 &p_from, const Vector2 &p_to, double p_seconds) {
		view->gui_input(touch(0, p_from, true));
		view->gui_input(touch_drag(0, (p_from + p_to) * 0.5f, (p_to - p_from) * 0.5f));
		view->process_frame_for_test(p_seconds);
		view->gui_input(touch_drag(0, p_to, (p_to - p_from) * 0.5f));
		view->gui_input(touch(0, p_to, false));
	};
	swipe(Vector2(50, 100), Vector2(250, 110), 0.2);
	REQUIRE(seen.log.size() == 1);
	CHECK(seen.log[0] == "-godot-swipe@t");
	CHECK(seen.events[0]->get_direction() == "right");
	CHECK(seen.events[0]->get_velocity().x > 900.0f);
	CHECK(seen.events[0]->get_delta() == Vector2(200, 10));
	CHECK(seen.events[0]->get_position() == Vector2(50, 100)); // at the start of the gesture

	seen.clear();
	swipe(Vector2(250, 250), Vector2(240, 100), 0.2);
	CHECK(seen.events[0]->get_direction() == "up");
	CHECK(seen.events[0]->get_velocity().y < -500.0f);
	seen.clear();
	swipe(Vector2(250, 100), Vector2(50, 90), 0.2);
	CHECK(seen.events[0]->get_direction() == "left");
	seen.clear();
	swipe(Vector2(100, 50), Vector2(110, 250), 0.2);
	CHECK(seen.events[0]->get_direction() == "down");

	seen.clear();
	swipe(Vector2(100, 100), Vector2(130, 100), 0.1); // 30 px: too short
	CHECK(seen.joined() == "");
	swipe(Vector2(50, 100), Vector2(250, 100), 1.5); // too slow
	CHECK(seen.joined() == "");
	{
		SettingScope patient("html_ui/gestures/swipe_time", 2000.0);
		SettingScope slow("html_ui/gestures/swipe_velocity", 50.0);
		swipe(Vector2(50, 100), Vector2(250, 100), 1.5);
		CHECK(seen.joined() == "-godot-swipe@t");
	}
	{
		SettingScope distant("html_ui/gestures/swipe_distance", 300.0);
		seen.clear();
		swipe(Vector2(50, 100), Vector2(250, 100), 0.2);
		CHECK(seen.joined() == "");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] pinch and rotate from two touches, with thresholds") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->gui_input(touch(1, Vector2(200, 100), true));
	CHECK(seen.joined() == "-godot-gesturestart@t");
	CHECK(seen.events[0]->get_position() == Vector2(150, 100));
	CHECK(seen.events[0]->get_touch_count() == 2);
	CHECK(seen.events[0]->get_scale() == 1.0f);

	// A change under the threshold is not a pinch yet.
	seen.clear();
	view->gui_input(touch_drag(1, Vector2(202, 100), Vector2(2, 0)));
	CHECK(seen.joined() == "");

	// Spreading: scale since the start, and the step.
	view->gui_input(touch_drag(1, Vector2(300, 100), Vector2(98, 0)));
	REQUIRE(seen.log.size() == 1);
	CHECK(seen.log[0] == "-godot-pinch@t");
	CHECK(seen.events[0]->get_scale() == doctest::Approx(2.0f));
	CHECK(seen.events[0]->get_scale_delta() == doctest::Approx(2.0f));
	CHECK(seen.events[0]->get_position() == Vector2(200, 100));
	view->gui_input(touch_drag(1, Vector2(400, 100), Vector2(100, 0)));
	CHECK(seen.events[1]->get_scale() == doctest::Approx(3.0f));
	CHECK(seen.events[1]->get_scale_delta() == doctest::Approx(1.5f));

	// Turning the second finger a quarter turn around the first at the same distance: a rotation, no pinch.
	seen.clear();
	view->gui_input(touch_drag(1, Vector2(100, 400), Vector2(-300, 300)));
	bool rotated = false;
	for (int i = 0; i < seen.log.size(); i++) {
		if (seen.log[i] == "-godot-rotate@t") {
			rotated = true;
			CHECK(seen.events[i]->get_rotation() == doctest::Approx((float)Math::PI / 2.0f));
			CHECK(seen.events[i]->get_rotation_delta() == doctest::Approx((float)Math::PI / 2.0f));
		}
	}
	CHECK(rotated);

	seen.clear();
	view->gui_input(touch(1, Vector2(100, 400), false));
	CHECK(seen.joined() == "-godot-gestureend@t");
	CHECK(seen.events[0]->get_scale() == doctest::Approx(3.0f));
	view->gui_input(touch(0, Vector2(100, 100), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] pinch thresholds are project settings; cancelling gesturestart stops the gesture") {
	Seen seen;
	HtmlView *view = make_view(PAGE, seen);
	{
		SettingScope fine("html_ui/gestures/pinch_threshold", 0.0);
		view->gui_input(touch(0, Vector2(100, 100), true));
		view->gui_input(touch(1, Vector2(200, 100), true));
		seen.clear();
		view->gui_input(touch_drag(1, Vector2(202, 100), Vector2(2, 0)));
		CHECK(seen.joined() == "-godot-pinch@t");
		view->gui_input(touch(1, Vector2(202, 100), false));
		view->gui_input(touch(0, Vector2(100, 100), false));
	}
	{
		SettingScope coarse("html_ui/gestures/rotate_threshold", 60.0);
		view->gui_input(touch(0, Vector2(100, 100), true));
		view->gui_input(touch(1, Vector2(200, 100), true));
		seen.clear();
		view->gui_input(touch_drag(1, Vector2(100 + 86, 100 + 50), Vector2(-14, 50))); // 30 degrees
		CHECK_FALSE(seen.joined().contains("-godot-rotate"));
		view->gui_input(touch(1, Vector2(186, 150), false));
		view->gui_input(touch(0, Vector2(100, 100), false));
	}
	// The page claims the gesture: no pinch, no rotate, and no gestureend for a gesture it declined.
	seen.clear();
	seen.prevent = true;
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->gui_input(touch(1, Vector2(200, 100), true));
	view->gui_input(touch_drag(1, Vector2(300, 100), Vector2(100, 0)));
	view->gui_input(touch(1, Vector2(300, 100), false));
	CHECK(seen.joined() == "-godot-gesturestart@t");
	view->gui_input(touch(0, Vector2(100, 100), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] trackpad: magnify makes pinch events, pan scrolls unless cancelled") {
	Seen seen;
	HtmlView *view = make_view("<style>body{margin:0} #t{width:300px;height:100px;overflow:auto} #in{height:600px}</style><div id='t'><div id='in'></div></div>", seen);
	auto magnify = [&](float p_factor) {
		Ref<InputEventMagnifyGesture> g;
		g.instantiate();
		g->set_position(Vector2(100, 50));
		g->set_factor(p_factor);
		view->gui_input(g);
	};
	magnify(1.02); // under the threshold
	CHECK(seen.joined() == "-godot-gesturestart@t");
	magnify(1.05);
	REQUIRE(seen.log.size() == 2);
	CHECK(seen.log[1] == "-godot-pinch@t");
	CHECK(seen.events[1]->get_scale() == doctest::Approx(1.02f * 1.05f));
	CHECK(seen.events[1]->get_touch_count() == 0);
	magnify(1.1);
	CHECK(seen.events[2]->get_scale_delta() == doctest::Approx(1.1f));
	view->process_frame_for_test(0.5); // the gesture ends when the events stop
	CHECK(seen.log[seen.log.size() - 1] == "-godot-gestureend@t");

	auto pan = [&](const Vector2 &p_delta) {
		Ref<InputEventPanGesture> g;
		g.instantiate();
		g->set_position(Vector2(100, 50));
		g->set_delta(p_delta);
		view->gui_input(g);
	};
	const BoxId box = view->get_layout_tree().node_to_box[view->get_element_by_id("t")->get_node()];
	seen.clear();
	pan(Vector2(0, 2));
	CHECK(seen.joined() == "-godot-pan@t");
	CHECK(seen.events[0]->get_delta() == Vector2(0, 2));
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y > 0.0f);
	const float at = view->get_layout_tree().boxes[box].scroll_offset.y;
	seen.prevent = true;
	pan(Vector2(0, 2));
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y == at);
	memdelete(view);
}

// A real finger is not a clean line: these are the sequences a screen gives (injected as touch and drag events, since a real device is
// not here), on content that is turned or tilted.
TEST_CASE("[HtmlUI][Gestures] on a transformed element the gestures reach the element under the fingers, in screen coordinates") {
	// A 200x100 box turned a quarter circle about its middle (300, 300) covers x 250..350, y 200..400 on the screen.
	Seen seen;
	HtmlView *view = make_view("<style>body{margin:0} #t{position:absolute;left:200px;top:250px;width:200px;height:100px;transform:rotate(90deg)}</style><div id='t'>t</div>", seen);
	// Outside the turned box (but inside its untransformed one): nothing.
	view->gui_input(touch(0, Vector2(210, 300), true));
	view->gui_input(touch(1, Vector2(230, 300), true));
	CHECK(seen.joined() == "");
	view->gui_input(touch(1, Vector2(230, 300), false));
	view->gui_input(touch(0, Vector2(210, 300), false));

	// A pinch inside it: the middle of the fingers is where the event says, scale from their distance on the screen.
	view->gui_input(touch(0, Vector2(300, 250), true));
	view->gui_input(touch(1, Vector2(300, 350), true));
	CHECK(seen.joined() == "-godot-gesturestart@t");
	CHECK(seen.events[0]->get_position() == Vector2(300, 300));
	seen.clear();
	view->gui_input(touch_drag(1, Vector2(300, 380), Vector2(0, 30)));
	REQUIRE(seen.log.size() >= 1);
	CHECK(seen.events[0]->get_scale() == doctest::Approx(1.3f));
	view->gui_input(touch(1, Vector2(300, 380), false));
	view->gui_input(touch(0, Vector2(300, 250), false));

	// A swipe down the screen along the turned box is "down", whatever the box's own axes are.
	seen.clear();
	view->gui_input(touch(0, Vector2(300, 220), true));
	view->gui_input(touch_drag(0, Vector2(300, 300), Vector2(0, 80)));
	view->process_frame_for_test(0.2);
	view->gui_input(touch_drag(0, Vector2(300, 380), Vector2(0, 80)));
	view->gui_input(touch(0, Vector2(300, 380), false));
	REQUIRE(seen.log.size() == 1);
	CHECK(seen.log[0] == "-godot-swipe@t");
	CHECK(seen.events[0]->get_direction() == "down");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] on a tilted plane the fingers hit what the projection draws there") {
	Seen seen;
	// The plane is turned about the vertical axis in perspective: its left edge is nearer and taller than its right.
	HtmlView *view = make_view("<style>body{margin:0} #w{position:absolute;left:0;top:0;width:400px;height:300px;perspective:400px} #t{width:400px;height:300px;transform:rotateY(60deg);transform-origin:0 50%}</style><div id='w'><div id='t'>t</div></div>", seen);
	// Far to the right of where the plane ends up on the screen: nothing.
	view->gui_input(touch(0, Vector2(380, 150), true));
	view->gui_input(touch(1, Vector2(395, 150), true));
	CHECK(seen.joined() == "");
	view->gui_input(touch(1, Vector2(395, 150), false));
	view->gui_input(touch(0, Vector2(380, 150), false));
	// Near its left edge: on it.
	view->gui_input(touch(0, Vector2(60, 150), true));
	view->gui_input(touch(1, Vector2(100, 150), true));
	CHECK(seen.joined() == "-godot-gesturestart@t");
	view->gui_input(touch(1, Vector2(100, 150), false));
	view->gui_input(touch(0, Vector2(60, 150), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Gestures] a long press on a draggable element picks it up, and a second finger does not make a pinch of it") {
	Seen seen;
	HtmlView *view = make_view("<style>body{margin:0} #t{width:300px;height:300px}</style><div id='t' draggable='true'>t</div>", seen);
	view->gui_input(touch(0, Vector2(100, 100), true));
	view->process_frame_for_test(0.6);
	CHECK(view->is_dragging());
	CHECK(seen.joined().contains("-godot-long-press@t")); // the page hears the long press as well
	seen.clear();
	view->gui_input(touch(1, Vector2(200, 100), true));
	view->gui_input(touch_drag(1, Vector2(300, 100), Vector2(100, 0)));
	CHECK_FALSE(seen.joined().contains("-godot-pinch"));
	view->gui_input(touch(1, Vector2(300, 100), false));
	CHECK(view->is_dragging()); // the first finger's drag goes on
	view->gui_input(touch(0, Vector2(100, 100), false));
	CHECK_FALSE(view->is_dragging());
	memdelete(view);
}

struct TapEmulation {
	bool old;
	TapEmulation(bool p_value) {
		old = Input::get_singleton()->is_emulating_mouse_from_touch();
		Input::get_singleton()->set_emulate_mouse_from_touch(p_value);
	}
	~TapEmulation() { Input::get_singleton()->set_emulate_mouse_from_touch(old); }
};

TEST_CASE("[SceneTree][HtmlUI][Gestures] a tap clicks without emulate_mouse_from_touch, once, and a moved or second finger does not") {
	Seen seen;
	HtmlView *view = make_view("<style>body{margin:0} #t{width:200px;height:100px}</style><button id='t'>t</button>", seen);
	for (const char *type : { "mousedown", "mouseup", "click" }) {
		view->get_element_by_id("t")->add_event_listener(type, callable_mp(&seen, &Seen::on).bind(String("t")));
	}
	auto tap = [&](const Vector2 &p_from, const Vector2 &p_to) {
		view->gui_input(touch(0, p_from, true));
		view->process_frame_for_test(0.05);
		if (p_to != p_from) {
			view->gui_input(touch_drag(0, p_to, p_to - p_from));
		}
		view->gui_input(touch(0, p_to, false));
		view->process_frame_for_test(0.5); // no double tap between the cases
	};
	{
		TapEmulation off(false);
		tap(Vector2(50, 50), Vector2(50, 50));
		CHECK(seen.joined() == "mousedown@t,mouseup@t,click@t");
		CHECK(view->get_focused_element().is_valid());
		CHECK(view->get_focused_element()->get_id() == "t");
		seen.clear();
		tap(Vector2(50, 50), Vector2(53, 52)); // within the touch slop
		CHECK(seen.joined() == "mousedown@t,mouseup@t,click@t");
		seen.clear();
		tap(Vector2(50, 50), Vector2(120, 50)); // a swipe across it
		CHECK(seen.joined() == "-godot-swipe@t");
		// Two fingers are a pinch, not a tap.
		view->gui_input(touch(0, Vector2(40, 50), true));
		view->gui_input(touch(1, Vector2(90, 50), true));
		view->gui_input(touch(1, Vector2(90, 50), false));
		view->gui_input(touch(0, Vector2(40, 50), false));
		CHECK(seen.joined().find("click") == -1);
		seen.clear();
		// Held into a long press: the long press, not a click.
		view->gui_input(touch(0, Vector2(50, 50), true));
		view->process_frame_for_test(0.8);
		view->gui_input(touch(0, Vector2(50, 50), false));
		CHECK(seen.joined().find("click") == -1);
		view->process_frame_for_test(0.5);
		seen.clear();
	}
	{
		// Godot makes the mouse events itself then: the touch alone makes none, so there is no second click.
		TapEmulation on(true);
		tap(Vector2(50, 50), Vector2(50, 50));
		CHECK(seen.joined() == "");
		// A tap that turns the emulation off (the kit's toggle: Godot's mouse click comes before the finger lifts) clicks once.
		view->gui_input(touch(0, Vector2(50, 50), true));
		Input::get_singleton()->set_emulate_mouse_from_touch(false);
		view->gui_input(touch(0, Vector2(50, 50), false));
		CHECK(seen.joined() == "");
	}
	memdelete(view);
}

} // namespace TestHtmlUIGestures
