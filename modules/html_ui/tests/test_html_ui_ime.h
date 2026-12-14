/**************************************************************************/
/*  test_html_ui_ime.h                                                    */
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
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// IME composition and the virtual keyboard in text fields (view/form_controls.cpp). The display server's answers are played
// through HtmlView::_ime_test_set() and _vk_test_set(), which send the same MainLoop::NOTIFICATION_OS_IME_UPDATE a platform does.
// What LineEdit does is the model: the pre-edit text is shown at the caret and never written to the value, the commit arrives
// as key events carrying the text, and a field that loses focus mid-composition keeps what it was composing.

namespace TestHtmlUIIme {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> events;
	int count(const String &p_type) const {
		int n = 0;
		for (const String &s : events) {
			n += s == p_type ? 1 : 0;
		}
		return n;
	}
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { events.push_back(p_name); }
};

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// A commit as the platforms deliver it: a key event that has no key but the text.
static void commit(HtmlView *p_view, const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		Ref<InputEventKey> k;
		k.instantiate();
		k->set_unicode(p_text[i]);
		k->set_pressed(true);
		p_view->gui_input(k);
	}
}

TEST_CASE("[HtmlUI][IME] the pre-edit text is shown, underlined, and kept out of the value") {
	HtmlView *view = make_view("<body><input id='a' value='ab'><input id='b'>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Log log;
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	a->focus();
	a->set_selection_range(2, 2);

	view->_ime_test_set("ni", 0, 2);
	CHECK(a->get_value() == "ab");
	CHECK(view->get_forms().preedit_text(a->get_node()) == "ni");
	CHECK(view->get_forms().preedit_underlines(a->get_node()).size() >= 2); // the whole pre-edit, and the clause on top
	CHECK(log.events.is_empty());

	// The composition changes as the user picks a candidate: still nothing in the value, no event.
	view->_ime_test_set(String::utf8("你"), 0, 1);
	CHECK(a->get_value() == "ab");
	CHECK(view->get_forms().preedit_text(a->get_node()) == String::utf8("你"));
	CHECK(log.events.is_empty());

	// The commit: the display server empties the pre-edit text, then the text arrives as key events.
	view->_ime_test_end();
	CHECK(view->get_forms().preedit_text(a->get_node()).is_empty());
	CHECK(view->get_forms().preedit_underlines(a->get_node()).is_empty());
	CHECK(a->get_value() == "ab");
	commit(view, String::utf8("你"));
	CHECK(a->get_value() == String::utf8("ab你"));
	CHECK(log.count("input") == 1);
	CHECK(log.count("change") == 0);

	// `change` is for when the field loses focus with a new value.
	view->get_element_by_id("b")->focus();
	CHECK(log.count("change") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][IME] a field that loses focus mid-composition keeps the pre-edit text") {
	HtmlView *view = make_view("<body><input id='a' value='x'><input id='b'>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Log log;
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	a->focus();
	a->set_selection_range(1, 1);
	view->_ime_test_set("ka", 0, 2);
	CHECK(a->get_value() == "x");
	view->get_element_by_id("b")->focus();
	CHECK(a->get_value() == "xka");
	CHECK(log.count("input") == 1);
	CHECK(log.count("change") == 1);
	CHECK(view->get_forms().preedit_text(a->get_node()).is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][IME] starting a composition replaces the selection, and a field that cannot be edited takes none") {
	HtmlView *view = make_view("<body><input id='a' value='hello'><input id='r' value='ro' readonly><input id='d' value='dis' disabled><textarea id='t'>t</textarea>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->focus();
	a->set_selection_range(1, 3);
	view->_ime_test_set("e", 0, 1);
	CHECK(a->get_value() == "hlo");
	view->_ime_test_end();

	Ref<HtmlElement> r = view->get_element_by_id("r");
	r->focus();
	view->_ime_test_set("x", 0, 1);
	CHECK(view->get_forms().preedit_text(r->get_node()).is_empty());
	view->_ime_test_end();

	Ref<HtmlElement> t = view->get_element_by_id("t");
	t->focus();
	view->_ime_test_set("line", 0, 4);
	CHECK(view->get_forms().preedit_text(t->get_node()) == "line");
	CHECK(t->get_value() == "t");
	view->_ime_test_end();
	memdelete(view);
}

TEST_CASE("[HtmlUI][IME] the text of a virtual keyboard's own input replaces the value") {
	HtmlView *view = make_view("<body><input id='a' value='old'>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Log log;
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->focus();
	view->call("_set_text", "hello", true); // what Viewport::push_text_input() does, as the web keyboard reports it
	CHECK(a->get_value() == "hello");
	CHECK(log.count("input") == 1);
	CHECK(a->get_selection_range() == Vector2i(0, 0)); // the platform then moves the caret with arrow keys
	view->call("_set_text", "hello", true);
	CHECK(log.count("input") == 1); // the same text is not a change
	memdelete(view);
}

TEST_CASE("[HtmlUI][IME] a field under the virtual keyboard is scrolled clear of it") {
	// The page is 600 px tall in a 300 px view; the field sits at y=250, which a 150 px keyboard covers.
	HtmlView *view = make_view("<style>body{margin:0}#pad{height:240px}#a{display:block;height:20px;margin:0;box-sizing:border-box}#tail{height:340px}</style>"
							   "<body><div id='pad'></div><input id='a'><div id='tail'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->focus();
	CHECK(view->get_scroll_offset().y == 0.0f);
	view->_vk_test_set(150);
	view->update_now();
	// The field's bottom edge (260 + 0 scroll) now sits above the keyboard's top edge (300 - 150 = 150).
	const float bottom = a->get_bounding_rect().position.y + a->get_bounding_rect().size.y;
	CHECK(bottom <= 150.0f);
	CHECK(view->get_scroll_offset().y >= 110.0f);
	// The keyboard going away lets the document go back within its own range.
	view->_vk_test_set(0);
	view->update_now();
	CHECK(view->get_scroll_offset().y <= 300.0f);
	memdelete(view);
}

} // namespace TestHtmlUIIme
