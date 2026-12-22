/**************************************************************************/
/*  test_html_ui_touch_selection.h                                        */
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

#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Selecting page text by touch (HtmlView.touch_text_selection): a long press selects the word under the finger, two handles and the
// bar do the rest, a tap elsewhere ends it. Time is the test's: HtmlView::process_frame_for_test() advances the clock the gesture
// code reads.

namespace TestHtmlUITouchSelection {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> entries;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { entries.push_back(p_event->get_type() + "@" + p_name); }
	String joined() const { return String(",").join(entries); }
	bool has(const String &p_type) const {
		for (const String &e : entries) {
			if (e.begins_with(p_type + "@")) {
				return true;
			}
		}
		return false;
	}
};

static const char *PAGE =
		"<style>body{margin:0;font-size:20px} div{margin:0} p{margin:0;display:inline-block} #n{user-select:none}"
		" #tall{height:2000px}</style>"
		"<div><p id='a'>Hello brave world</p></div>"
		"<div><p id='b'>second paragraph here</p></div>"
		"<div id='n'>no select text</div>"
		"<div><input id='i' value='field text'></div>"
		"<div><a id='l' href='#x'>link text</a></div>"
		"<div id='tall'></div>";

static HtmlView *make_view(Log &p_log, bool p_enabled = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_touch_text_selection(p_enabled);
	view->load_html_string(PAGE);
	view->update_now();
	view->process_frame_for_test(0.0);
	for (const char *id : { "a", "b", "n", "i", "l" }) {
		Ref<HtmlElement> el = view->get_element_by_id(id);
		REQUIRE(el.is_valid());
		for (const char *type : { "-godot-long-press", "contextmenu", "pointerdown", "pointerup", "pointercancel", "mousedown", "mouseup", "click" }) {
			el->add_event_listener(type, callable_mp(&p_log, &Log::on).bind(String(id)));
		}
	}
	return view;
}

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

// A point p_fraction of the way along the (one line) element p_id, in the middle of its line.
static Vector2 along(HtmlView *p_view, const char *p_id, float p_fraction) {
	const Rect2 r = p_view->get_element_by_id(p_id)->get_bounding_rect();
	return Vector2(r.position.x + r.size.x * p_fraction, r.position.y + r.size.y * 0.5f);
}

static void long_press(HtmlView *p_view, const Vector2 &p_pos, bool p_release = true) {
	p_view->gui_input(touch(0, p_pos, true));
	p_view->process_frame_for_test(0.6);
	if (p_release) {
		p_view->gui_input(touch(0, p_pos, false));
		p_view->process_frame_for_test(0.05);
	}
}

static void tap(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(touch(0, p_pos, true));
	p_view->process_frame_for_test(0.05);
	p_view->gui_input(touch(0, p_pos, false));
	p_view->process_frame_for_test(0.5);
}

// The finger position that puts a dragged handle's line at p_target: the finger holds the handle where it is drawn, under the line.
static Vector2 finger_for(HtmlView *p_view, bool p_end, const char *p_line_id, const Vector2 &p_target) {
	const Vector2 center = p_view->touch_selection_for_test().get_handle_center(*p_view, p_end);
	const Rect2 line = p_view->get_element_by_id(p_line_id)->get_bounding_rect();
	const float x_on_line = center.x + (p_end ? -8.0f : 8.0f);
	return center + (p_target - Vector2(x_on_line, line.position.y + line.size.y * 0.5f));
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

TEST_CASE("[HtmlUI][TouchSelection] off by default: a long press on text is the long press it always was") {
	Log log;
	HtmlView *view = make_view(log, false);
	CHECK(view->get_touch_text_selection() == false);
	long_press(view, along(view, "a", 0.5f));
	CHECK(log.joined() == "pointerdown@a,-godot-long-press@a,contextmenu@a,pointerup@a");
	CHECK(view->get_selected_text() == "");
	CHECK(view->touch_selection_for_test().is_active() == false);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] the project setting is the default of the property") {
	{
		SettingScope on("html_ui/gestures/touch_text_selection", true);
		HtmlView *view = memnew(HtmlView);
		CHECK(view->get_touch_text_selection() == true);
		memdelete(view);
	}
	HtmlView *view = memnew(HtmlView);
	CHECK(view->get_touch_text_selection() == false);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] a long press selects the word under the finger, and the page sees no context menu") {
	Log log;
	HtmlView *view = make_view(log);
	long_press(view, along(view, "a", 0.5f), false);
	// The page's own long press goes first (it may cancel), then nothing: no context menu, no click, the pointer is cancelled.
	CHECK(log.joined() == "pointerdown@a,-godot-long-press@a,pointercancel@a");
	CHECK(view->get_selected_text() == "brave");
	CHECK(view->touch_selection_for_test().is_active());
	CHECK(view->touch_selection_for_test().get_highlights(*view) != nullptr);
	view->gui_input(touch(0, along(view, "a", 0.5f), false));
	view->process_frame_for_test(0.05);
	CHECK(log.joined() == "pointerdown@a,-godot-long-press@a,pointercancel@a"); // no pointerup, no click
	CHECK(view->get_selected_text() == "brave");
	// The other words.
	view->clear_selection();
	long_press(view, along(view, "a", 0.1f));
	CHECK(view->get_selected_text() == "Hello");
	view->clear_selection();
	long_press(view, along(view, "a", 0.9f));
	CHECK(view->get_selected_text() == "world");
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] the page can cancel the long press, and what is no selectable text is left to the long press") {
	Log log;
	HtmlView *view = make_view(log);
	// A page that cancels -godot-long-press keeps the long press.
	Ref<HtmlElement> a = view->get_element_by_id("a");
	struct Canceller : public Object {
		void on(const Ref<HtmlEvent> &p_event) { p_event->prevent_default(); }
	} canceller;
	a->add_event_listener("-godot-long-press", callable_mp(&canceller, &Canceller::on));
	long_press(view, along(view, "a", 0.5f));
	CHECK(view->get_selected_text() == "");
	CHECK(view->touch_selection_for_test().is_active() == false);
	a->remove_event_listener("-godot-long-press", callable_mp(&canceller, &Canceller::on));
	log.entries.clear();
	// user-select: none, a field's text and a link are not selected by a long press: the long press asks for the context menu as before.
	for (const char *id : { "n", "l" }) {
		log.entries.clear();
		long_press(view, along(view, id, 0.5f));
		CHECK(view->get_selected_text() == "");
		CHECK(log.has("contextmenu"));
	}
	log.entries.clear();
	long_press(view, along(view, "i", 0.3f));
	CHECK(view->get_selected_text() == "");
	CHECK(log.has("contextmenu"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] handles at both ends are 44 px or larger touch targets, drawn under the text") {
	CHECK(TouchSelection::TOUCH_TARGET >= 44.0f);
	Log log;
	HtmlView *view = make_view(log);
	long_press(view, along(view, "a", 0.5f));
	TouchSelection &sel = view->touch_selection_for_test();
	REQUIRE(sel.is_handle_shown(*view, false));
	REQUIRE(sel.is_handle_shown(*view, true));
	const Rect2 line = view->get_element_by_id("a")->get_bounding_rect();
	CHECK(sel.get_handle_center(*view, false).y > line.get_end().y);
	CHECK(sel.get_handle_center(*view, true).x > sel.get_handle_center(*view, false).x);
	// A finger a little off the handle (inside the 48 px square) holds it; outside it does not.
	log.entries.clear();
	const Vector2 end = sel.get_handle_center(*view, true);
	view->gui_input(touch(0, end + Vector2(22, 22), true));
	CHECK(sel.get_drag() == TouchSelection::DRAG_HANDLE);
	view->gui_input(touch(0, end + Vector2(22, 22), false));
	CHECK(sel.get_drag() == TouchSelection::DRAG_NONE);
	// A finger on a handle is the selection's: the page saw no pointer at all.
	log.entries.clear();
	view->gui_input(touch(0, end, true));
	view->gui_input(touch_drag(0, end + Vector2(30, 0), Vector2(30, 0)));
	view->gui_input(touch(0, end + Vector2(30, 0), false));
	CHECK(log.joined() == "");
	// Outside the square it is a press on the page (and a tap there ends the selection).
	view->gui_input(touch(0, sel.get_handle_center(*view, true) + Vector2(27, 0), true));
	CHECK(sel.get_drag() == TouchSelection::DRAG_NONE);
	view->gui_input(touch(0, sel.get_handle_center(*view, true) + Vector2(27, 0), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] dragging a handle extends and shrinks the selection: by character in the first word, then word by word") {
	Log log;
	HtmlView *view = make_view(log);
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(view->get_selected_text() == "brave");
	// The end handle to the middle of "world": the whole word.
	auto drag_handle = [&](bool p_end, const Vector2 &p_target) {
		const Vector2 from = view->touch_selection_for_test().get_handle_center(*view, p_end);
		const Vector2 to = finger_for(view, p_end, "a", p_target);
		view->gui_input(touch(0, from, true));
		view->gui_input(touch_drag(0, (from + to) * 0.5f, (to - from) * 0.5f));
		view->gui_input(touch_drag(0, to, (to - from) * 0.5f));
		view->process_frame_for_test(0.05);
		view->gui_input(touch(0, to, false));
		view->process_frame_for_test(0.05);
	};
	drag_handle(true, along(view, "a", 0.82f));
	CHECK(view->get_selected_text() == "brave world");
	// The start handle to the middle of "Hello".
	drag_handle(false, along(view, "a", 0.1f));
	CHECK(view->get_selected_text() == "Hello brave world");
	// Back in: the start handle past "Hello", to the middle of "brave".
	drag_handle(false, along(view, "a", 0.5f));
	CHECK(view->get_selected_text() == "brave world");
	// Inside the word the press began on, by character: the end handle back into "brave" gives a piece of it.
	view->clear_selection();
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(view->get_selected_text() == "brave");
	drag_handle(true, along(view, "a", 0.46f));
	const String piece = view->get_selected_text();
	CHECK(piece.length() >= 1);
	CHECK(piece.length() < 5);
	CHECK(String("brave").begins_with(piece));
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] the finger of the long press goes on extending the selection, and the page sees nothing of it") {
	Log log;
	HtmlView *view = make_view(log);
	const Vector2 start = along(view, "a", 0.5f);
	long_press(view, start, false);
	REQUIRE(view->get_selected_text() == "brave");
	CHECK(view->touch_selection_for_test().get_drag() == TouchSelection::DRAG_CONTINUE);
	log.entries.clear();
	const Vector2 to = along(view, "a", 0.85f);
	view->gui_input(touch_drag(0, to, to - start));
	CHECK(view->get_selected_text() == "brave world");
	CHECK(view->get_scroll_offset() == Vector2());
	view->gui_input(touch(0, to, false));
	view->process_frame_for_test(0.05);
	CHECK(view->touch_selection_for_test().get_drag() == TouchSelection::DRAG_NONE);
	CHECK(view->get_selected_text() == "brave world");
	CHECK(view->touch_selection_for_test().is_bar_shown(*view));
	CHECK(log.has("pointermove") == false);
	CHECK(log.has("click") == false);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] the bar copies or selects all, hides while a handle drags, and a tap elsewhere clears the selection") {
	Log log;
	HtmlView *view = make_view(log);
	TouchSelection &sel = view->touch_selection_for_test();
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_bar_shown(*view));
	CHECK(sel.get_bar_rect(*view).size.y >= 44.0f);
	// The bar goes while a handle is held.
	const Vector2 end = sel.get_handle_center(*view, true);
	view->gui_input(touch(0, end, true));
	CHECK(sel.is_bar_shown(*view) == false);
	view->gui_input(touch(0, end, false));
	CHECK(sel.is_bar_shown(*view));
	// Select All.
	log.entries.clear();
	tap(view, sel.get_select_all_rect(*view).get_center());
	CHECK(view->get_selected_text() == "Hello brave world\nsecond paragraph here\nlink text");
	CHECK(log.joined() == ""); // the page saw none of it
	// Copy: the text is on the clipboard, and the selection is over.
	view->clear_selection();
	long_press(view, along(view, "a", 0.5f));
	clipboard_write("");
	tap(view, sel.get_copy_rect(*view).get_center());
	CHECK(clipboard_read() == "brave");
	CHECK(view->get_selected_text() == "");
	CHECK(sel.is_active() == false);
	// A tap anywhere else clears it, and goes on to the page as a tap does.
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_active());
	tap(view, Vector2(350, 300));
	CHECK(sel.is_active() == false);
	// A scroll (a finger that travels) does not.
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_active());
	view->gui_input(touch(0, Vector2(350, 300), true));
	view->gui_input(touch_drag(0, Vector2(350, 250), Vector2(0, -50)));
	view->gui_input(touch(0, Vector2(350, 250), false));
	view->process_frame_for_test(0.1);
	CHECK(sel.is_active());
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] near the edge the view scrolls while a handle is dragged") {
	Log log;
	HtmlView *view = make_view(log);
	TouchSelection &sel = view->touch_selection_for_test();
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(view->get_selected_text() == "brave");
	const Vector2 from = sel.get_handle_center(*view, true);
	view->gui_input(touch(0, from, true));
	const Vector2 low(from.x, 396.0f); // the bottom edge of the 400 px view
	view->gui_input(touch_drag(0, low, low - from));
	CHECK(view->get_scroll_offset().y == 0.0f);
	for (int i = 0; i < 10; i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(view->get_scroll_offset().y > 20.0f);
	view->gui_input(touch(0, low, false));
	const real_t stopped = view->get_scroll_offset().y; // real_t: a double build keeps more than a float holds
	for (int i = 0; i < 4; i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(view->get_scroll_offset().y == stopped); // released: it stops
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][TouchSelection] the mouse events Godot makes of a touch on a handle or the bar do not click the page below") {
	Log log;
	HtmlView *view = make_view(log);
	TouchSelection &sel = view->touch_selection_for_test();
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_active());
	REQUIRE(sel.is_bar_shown(*view));
	auto mouse = [&](const Vector2 &p_pos, bool p_pressed, bool p_emulated) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		if (p_emulated) {
			mb->set_device(InputEvent::DEVICE_ID_EMULATION);
		}
		mb->set_button_index(MouseButton::LEFT);
		mb->set_button_mask(p_pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
		mb->set_pressed(p_pressed);
		mb->set_position(p_pos);
		mb->set_global_position(p_pos);
		view->gui_input(mb);
	};
	const Vector2 handle = sel.get_handle_center(*view, true);
	log.entries.clear();
	mouse(handle, true, true);
	mouse(handle, false, true);
	// (On the first line below the text sits the second paragraph's row: the handle is over one of the page's own elements.)
	CHECK(log.has("mousedown") == false);
	CHECK(log.has("click") == false);
	// The same press by a real mouse is the page's.
	mouse(handle, true, false);
	mouse(handle, false, false);
	CHECK(log.has("mousedown"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] turning the option off, or removing the text, ends the selection") {
	Log log;
	HtmlView *view = make_view(log);
	TouchSelection &sel = view->touch_selection_for_test();
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_active());
	view->set_touch_text_selection(false);
	CHECK(sel.is_active() == false);
	CHECK(view->get_selected_text() == "");
	view->set_touch_text_selection(true);
	long_press(view, along(view, "a", 0.5f));
	REQUIRE(sel.is_active());
	view->get_element_by_id("a")->set_text_content("gone");
	view->update_now();
	view->process_frame_for_test(0.05);
	CHECK(sel.is_active() == false);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TouchSelection] the spaces of the text are copied, including those a line break swallowed between inline elements") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_touch_text_selection(true);
	view->load_html_string("<style>body{margin:0;font-size:20px}</style><div style='width:70px'><span>alpha</span> <span>beta</span> <span>gamma</span><b>delta</b></div><p>one <i>two</i> three</p>");
	view->update_now();
	view->select_all_text();
	// (The narrow box wraps after every word: the layout drops the space at the end of each line.)
	CHECK(view->get_selected_text() == "alpha beta gammadelta\none two three");
	memdelete(view);
}

} // namespace TestHtmlUITouchSelection
