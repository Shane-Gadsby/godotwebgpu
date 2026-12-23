/**************************************************************************/
/*  test_html_ui_mouse_selection.h                                        */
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
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Selecting page text with the mouse (HtmlView.mouse_text_selection, off by default, task 638): a drag, a double click for a word, a
// triple click for the block, Shift+click, Ctrl+C, and user-select. It is the touch selection's model, so what is proven here is the
// mouse's way in and the user-select rules; the model has its own tests (test_html_ui_touch_selection.h).

namespace TestHtmlUIMouseSelection {

using namespace HtmlUI;

static const char *PAGE =
		"<style>body{margin:0;font-size:20px} div{margin:0} p{margin:0;display:inline-block} #n{user-select:none} #n span{user-select:text}"
		" #all{user-select:all} #tall{height:2000px}</style>"
		"<div id='d1'><p id='a'>Hello brave world</p></div>"
		"<div id='d2'><p id='b'>second paragraph here</p></div>"
		"<div id='para'>First <b>bold</b> sentence.</div>"
		"<div id='n'>no select text <span id='back'>but this one</span></div>"
		"<div id='all'>code ABC-123</div>"
		"<div><input id='i' value='field text'></div>"
		"<div><a id='l' href='#x'>link text</a></div>"
		"<div id='tall'></div>";

struct Log : public Object {
	Vector<String> entries;
	bool prevent_mousedown = false;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		entries.push_back(p_event->get_type() + "@" + p_name);
		if (prevent_mousedown && p_event->get_type() == "mousedown") {
			p_event->prevent_default();
		}
	}
	String joined() const { return String(",").join(entries); }
};

static HtmlView *make_view(Log &p_log, bool p_enabled = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_mouse_text_selection(p_enabled);
	view->load_html_string(PAGE);
	view->update_now();
	view->process_frame_for_test(0.0);
	for (const char *id : { "a", "b", "n", "l" }) {
		Ref<HtmlElement> el = view->get_element_by_id(id);
		REQUIRE(el.is_valid());
		for (const char *type : { "mousedown", "mouseup", "click", "dblclick" }) {
			el->add_event_listener(type, callable_mp(&p_log, &Log::on).bind(String(id)));
		}
	}
	return view;
}

static Ref<InputEventMouseButton> press(const Vector2 &p_pos, bool p_pressed, bool p_shift = false, bool p_double = false) {
	Ref<InputEventMouseButton> b;
	b.instantiate();
	b->set_position(p_pos);
	b->set_button_index(MouseButton::LEFT);
	b->set_pressed(p_pressed);
	b->set_shift_pressed(p_shift);
	b->set_double_click(p_double);
	if (p_pressed) {
		b->set_button_mask(MouseButtonMask::LEFT);
	}
	return b;
}

static Ref<InputEventMouseMotion> move(const Vector2 &p_pos, bool p_down = true) {
	Ref<InputEventMouseMotion> m;
	m.instantiate();
	m->set_position(p_pos);
	if (p_down) {
		m->set_button_mask(MouseButtonMask::LEFT);
	}
	return m;
}

static Vector2 along(HtmlView *p_view, const char *p_id, float p_fraction) {
	const Rect2 r = p_view->get_element_by_id(p_id)->get_bounding_rect();
	return Vector2(r.position.x + r.size.x * p_fraction, r.position.y + r.size.y * 0.5f);
}

static void drag(HtmlView *p_view, const Vector2 &p_from, const Vector2 &p_to) {
	p_view->gui_input(press(p_from, true));
	const int steps = 6;
	for (int i = 1; i <= steps; i++) {
		p_view->gui_input(move(p_from.lerp(p_to, (float)i / steps)));
		p_view->process_frame_for_test(0.01);
	}
	p_view->gui_input(press(p_to, false));
	p_view->process_frame_for_test(0.01);
}

// A click. The next one is a double click when it follows within the multi-click time, so a test that wants a plain click first waits.
static void click(HtmlView *p_view, const Vector2 &p_pos, bool p_shift = false, bool p_double = false) {
	p_view->gui_input(press(p_pos, true, p_shift, p_double));
	p_view->gui_input(press(p_pos, false, p_shift));
	p_view->process_frame_for_test(0.05);
}

static void wait(HtmlView *p_view) {
	p_view->process_frame_for_test(1.0);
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

TEST_CASE("[HtmlUI][MouseSelection] off by default: a drag over text selects nothing, the project setting is the default") {
	Log log;
	HtmlView *view = make_view(log, false);
	CHECK(view->get_mouse_text_selection() == false);
	drag(view, along(view, "a", 0.1f), along(view, "a", 0.8f));
	CHECK(view->get_selected_text() == "");
	CHECK(view->touch_selection_for_test().is_active() == false);
	memdelete(view);
	{
		SettingScope on("html_ui/gestures/mouse_text_selection", true);
		HtmlView *with = memnew(HtmlView);
		CHECK(with->get_mouse_text_selection() == true);
		memdelete(with);
	}
	HtmlView *without = memnew(HtmlView);
	CHECK(without->get_mouse_text_selection() == false);
	memdelete(without);
}

TEST_CASE("[HtmlUI][MouseSelection] a drag selects from where it began to where it is, by character, across blocks, and either way round") {
	Log log;
	HtmlView *view = make_view(log);
	drag(view, along(view, "a", 0.0f) + Vector2(2, 0), along(view, "a", 0.5f));
	String got = view->get_selected_text();
	CHECK_MESSAGE(got.length() > 3, got);
	CHECK_MESSAGE(String("Hello brave world").begins_with(got), got);
	CHECK(got.length() < 17);
	// Across two blocks: the text of each block on its own line.
	wait(view);
	drag(view, along(view, "a", 0.6f), along(view, "b", 0.4f));
	got = view->get_selected_text();
	CHECK_MESSAGE(got.contains("\n"), got);
	CHECK(got.begins_with(String("Hello brave world").substr(String("Hello brave world").length() - got.split("\n")[0].length())));
	CHECK(got.split("\n")[1].length() > 2);
	// Backwards.
	wait(view);
	const Vector2 a_from = along(view, "a", 0.9f);
	drag(view, a_from, along(view, "a", 0.3f));
	got = view->get_selected_text();
	CHECK(got.length() > 3);
	CHECK(String("Hello brave world").contains(got));
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] a click selects nothing, clears a selection, and the page still sees its mouse events") {
	Log log;
	HtmlView *view = make_view(log);
	drag(view, along(view, "a", 0.1f), along(view, "a", 0.9f));
	REQUIRE(view->get_selected_text().length() > 3);
	log.entries.clear();
	wait(view);
	click(view, along(view, "b", 0.5f));
	CHECK(view->get_selected_text() == "");
	CHECK(view->touch_selection_for_test().is_active() == false);
	CHECK(log.joined() == "mousedown@b,mouseup@b,click@b");
	// A press on empty space ends it as well.
	wait(view);
	drag(view, along(view, "a", 0.1f), along(view, "a", 0.9f));
	REQUIRE(view->get_selected_text().length() > 3);
	wait(view);
	click(view, Vector2(390, 390));
	CHECK(view->get_selected_text() == "");
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] a double click selects the word, a triple click the block, and the drag after it goes by word or block") {
	Log log;
	HtmlView *view = make_view(log);
	const Vector2 brave = along(view, "a", 0.5f);
	click(view, brave);
	click(view, brave, false, true); // (what Godot marks the second press of a double click)
	CHECK(view->get_selected_text() == "brave");
	CHECK(log.joined().contains("dblclick@a"));
	click(view, brave);
	CHECK(view->get_selected_text() == "Hello brave world");
	// The sentence of a block with an element inside it: one line.
	wait(view);
	const Vector2 sentence = along(view, "para", 0.3f);
	click(view, sentence);
	click(view, sentence);
	click(view, sentence);
	CHECK(view->get_selected_text() == "First bold sentence.");
	// A double click that drags goes by word: the whole word under the pointer is in, the whole word it began on stays.
	wait(view);
	const Vector2 start = along(view, "a", 0.1f);
	view->gui_input(press(start, true));
	view->gui_input(press(start, false));
	view->gui_input(press(start, true));
	view->gui_input(move(along(view, "a", 0.55f)));
	view->gui_input(press(along(view, "a", 0.55f), false));
	CHECK(view->get_selected_text() == "Hello brave");
	// Then a click after the time it takes goes back to a plain press.
	wait(view);
	click(view, along(view, "b", 0.3f));
	CHECK(view->get_selected_text() == "");
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] Shift+click extends the selection from its fixed end") {
	Log log;
	HtmlView *view = make_view(log);
	const Vector2 brave = along(view, "a", 0.5f);
	click(view, brave);
	click(view, brave);
	REQUIRE(view->get_selected_text() == "brave");
	wait(view);
	click(view, along(view, "b", 0.5f), true);
	String got = view->get_selected_text();
	CHECK_MESSAGE(got.begins_with("brave world\nsecond"), got);
	// Shift+click before the anchor flips it.
	wait(view);
	click(view, along(view, "a", 0.05f), true);
	got = view->get_selected_text();
	CHECK_MESSAGE(got.length() > 0, got);
	CHECK_MESSAGE(got.length() < 12, got);
	CHECK(String("Hello brave").contains(got));
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] Ctrl+C copies the selection to the clipboard, and does nothing with none") {
	Log log;
	HtmlView *view = make_view(log);
	view->grab_focus();
	clipboard_write("before");
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(Key::C);
	key->set_ctrl_pressed(true);
	key->set_pressed(true);
	view->gui_input(key);
	CHECK(clipboard_read() == "before");
	const Vector2 brave = along(view, "a", 0.5f);
	click(view, brave);
	click(view, brave);
	REQUIRE(view->get_selected_text() == "brave");
	view->gui_input(key);
	CHECK(clipboard_read() == "brave");
	CHECK(view->get_selected_text() == "brave"); // (it stays selected, as in a browser)
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] the page can take the press, and links, fields and user-select: none are not selected") {
	Log log;
	HtmlView *view = make_view(log);
	log.prevent_mousedown = true;
	drag(view, along(view, "a", 0.1f), along(view, "a", 0.9f));
	CHECK(view->get_selected_text() == "");
	log.prevent_mousedown = false;
	wait(view);
	// A press on a link does not start one, and the text of a field is the field's.
	drag(view, along(view, "l", 0.1f), along(view, "l", 0.9f));
	CHECK(view->get_selected_text() == "");
	// user-select: none text is skipped, and a child with `text` is not.
	wait(view);
	drag(view, along(view, "a", 0.9f), Vector2(300, view->get_element_by_id("all")->get_bounding_rect().position.y + 4));
	const String got = view->get_selected_text();
	CHECK_MESSAGE(!got.contains("no select text"), got);
	CHECK_MESSAGE(got.contains("but this one"), got);
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] user-select: all selects the whole element at one click") {
	Log log;
	HtmlView *view = make_view(log);
	click(view, along(view, "all", 0.3f));
	CHECK(view->get_selected_text() == "code ABC-123");
	// A drag that reaches into it takes all of it.
	wait(view);
	const Rect2 all = view->get_element_by_id("all")->get_bounding_rect();
	drag(view, along(view, "b", 0.5f), Vector2(all.position.x + 30, all.position.y + all.size.y * 0.5f));
	const String got = view->get_selected_text();
	CHECK_MESSAGE(got.ends_with("code ABC-123"), got);
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] the highlight is the touch selection's, and the handles and the bar are not drawn for a mouse") {
	Log log;
	HtmlView *view = make_view(log);
	drag(view, along(view, "a", 0.1f), along(view, "a", 0.9f));
	REQUIRE(view->get_selected_text().length() > 3);
	TouchSelection &selection = view->touch_selection_for_test();
	CHECK(selection.get_highlights(*view) != nullptr);
	CHECK(selection.is_handle_shown(*view, false) == false);
	CHECK(selection.is_handle_shown(*view, true) == false);
	CHECK(selection.is_bar_shown(*view) == false);
	// Turning the option off ends a selection that was made with it.
	view->set_mouse_text_selection(false);
	CHECK(view->get_selected_text() == "");
	// select_all_text() for a script's own copy button is the same selection, whatever made it.
	view->set_mouse_text_selection(true);
	view->select_all_text();
	CHECK(view->get_selected_text().contains("Hello brave world"));
	view->process_frame_for_test(0.0);
	CHECK(view->get_selected_text().contains("Hello brave world"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] a drag that reaches the edge of a scrolling box scrolls it") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_mouse_text_selection(true);
	String lines;
	for (int i = 0; i < 60; i++) {
		lines += vformat("<div id='t%d' style='height:20px'>text of line %d</div>", i, i);
	}
	view->load_html_string(vformat("<style>body{margin:0;font-size:16px} #box{height:200px;overflow-y:auto}</style><div id='box'>%s</div>", lines));
	view->update_now();
	view->process_frame_for_test(0.0);
	const Vector2 from = along(view, "t1", 0.2f);
	view->gui_input(press(from, true));
	view->gui_input(move(from + Vector2(40, 40)));
	const Vector2 edge(from.x + 40, 196);
	view->gui_input(move(edge));
	for (int i = 0; i < 20; i++) {
		view->process_frame_for_test(0.05);
	}
	view->gui_input(press(edge, false));
	CHECK(view->get_element_by_id("box")->get_scroll_position().y > 30.0f);
	CHECK(view->get_selected_text().split("\n").size() > 8);
	memdelete(view);
}

TEST_CASE("[HtmlUI][MouseSelection] text under a user-select: none parent is selectable again by a child that says text") {
	Log log;
	HtmlView *view = make_view(log);
	// (the touch long press shares the model: the rule is the same for both)
	const Vector2 back = along(view, "back", 0.5f);
	click(view, back);
	click(view, back);
	CHECK(view->get_selected_text() == "this");
	memdelete(view);
}

} // namespace TestHtmlUIMouseSelection
