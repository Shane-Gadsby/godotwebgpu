/**************************************************************************/
/*  test_html_ui_field_parts.h                                                  */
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

#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_formparts.h"

// The parts inside a text field (task 221): the number field's spin button and the search field's cancel button, in Chrome 159's geometry.

namespace TestHtmlUIFieldParts {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

struct Log : public Object {
	Vector<String> log;
	int count(const String &p_type) const {
		int n = 0;
		for (const String &s : log) {
			n += s == p_type ? 1 : 0;
		}
		return n;
	}
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
};

static const char *PAGE = "<style>body{margin:0}input{position:absolute;left:10px;top:10px;margin:0}</style>";

TEST_CASE("[HtmlUI][FieldParts] a number field's spin button is 15px wide at the end of its content box, one line tall, hidden until the field is hovered or focused") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5'>");
	const NodeId spin = part_of(view, "a", "inner-spin-button");
	REQUIRE(spin != INVALID_NODE);
	const Rect2 r = rect_of(view, spin);
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(r.size.x == 15.0f);
	CHECK(r.position.x + r.size.x == doctest::Approx(host.position.x + host.size.x - 4.0f)); // the 2px border and 2px padding
	CHECK(r.size.y == doctest::Approx(15.0f)); // the line of the text, centred in the 21px field
	CHECK(r.position.y == doctest::Approx(host.position.y + 3.0f));
	// Hidden at rest, drawn and clickable with the pointer over the field or the focus in it.
	CHECK(style_of(view, spin)->opacity == 0.0f);
	CHECK_FALSE(style_of(view, spin)->pointer_events);
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 1.0f);
	CHECK(style_of(view, spin)->pointer_events);
	view->gui_input(mouse_motion(Vector2(300, 250)));
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 0.0f);
	el(view, "a")->focus();
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 1.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] only an enabled, writable number field shows the spin button; other types have none") {
	HtmlView *view = make_view(String(PAGE) + "<input id='d' type='number' disabled><input id='r' type='number' readonly style='top:40px'><input id='t' style='top:70px'><input id='s' type='search' style='top:100px'>");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, part_of(view, "d", "inner-spin-button"))->opacity == 0.0f);
	view->gui_input(mouse_motion(Vector2(30, 50)));
	view->update_now();
	CHECK(style_of(view, part_of(view, "r", "inner-spin-button"))->opacity == 0.0f);
	CHECK(part_of(view, "t", "inner-spin-button") == INVALID_NODE);
	CHECK(part_of(view, "t", "search-cancel-button") == INVALID_NODE);
	CHECK(part_of(view, "s", "inner-spin-button") == INVALID_NODE);
	CHECK(part_of(view, "s", "search-cancel-button") != INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a press on the upper half steps up, on the lower half down; `input` fires with each step and `change` on release") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5' min='0' max='6'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const NodeId spin = part_of(view, "a", "inner-spin-button");
	const Rect2 r = rect_of(view, spin);
	const Vector2 up = r.position + Vector2(7, 3);
	const Vector2 down = r.position + Vector2(7, 12);
	view->gui_input(mouse_motion(up));
	view->update_now();
	view->gui_input(mouse_button(up, true));
	CHECK(a->get_value() == "6");
	CHECK(log.count("input") == 1);
	CHECK(log.count("change") == 0); // not until the button is let go
	view->gui_input(mouse_button(up, false));
	CHECK(log.count("change") == 1);
	CHECK(view->get_focused_element() == a); // the press focused the field
	view->gui_input(mouse_button(up, true)); // at max already: the value stays
	view->gui_input(mouse_button(up, false));
	CHECK(a->get_value() == "6");
	view->gui_input(mouse_motion(down));
	view->update_now();
	view->gui_input(mouse_button(down, true));
	view->gui_input(mouse_button(down, false));
	CHECK(a->get_value() == "5");
	CHECK(log.count("input") >= 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a held spin button repeats after 250 ms, every 50 ms") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='0'>");
	Ref<HtmlElement> a = el(view, "a");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Rect2 r = rect_of(view, part_of(view, "a", "inner-spin-button"));
	const Vector2 up = r.position + Vector2(7, 3);
	view->gui_input(mouse_motion(up));
	view->update_now();
	view->gui_input(mouse_button(up, true));
	CHECK(a->get_value() == "1");
	view->get_forms().tick(*view, 0.2);
	CHECK(a->get_value() == "1");
	view->get_forms().tick(*view, 0.1); // 300 ms: the repeats at 250 and 300
	CHECK(a->get_value() == "3");
	view->get_forms().tick(*view, 0.25); // 550 ms: the repeats at 350, 400, ..., 550
	CHECK(a->get_value() == "8");
	view->gui_input(mouse_button(up, false));
	view->get_forms().tick(*view, 1.0);
	CHECK(a->get_value() == "8"); // let go: no more
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a disabled or readonly field's spin button does not step") {
	HtmlView *view = make_view(String(PAGE) + "<input id='r' type='number' value='3' readonly>");
	const Rect2 r = rect_of(view, part_of(view, "r", "inner-spin-button"));
	// Hidden (pointer-events: none), so the press lands on the field itself; and the step guards stand even if it were reached.
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	view->gui_input(mouse_button(r.position + Vector2(7, 3), true));
	view->gui_input(mouse_button(r.position + Vector2(7, 3), false));
	CHECK(el(view, "r")->get_value() == "3");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the spin button is a styleable part: appearance none leaves no width, an author width and background are used") {
	HtmlView *view = make_view(String(PAGE) + "<style>#n::-webkit-inner-spin-button,#n::-webkit-outer-spin-button{-webkit-appearance:none;margin:0}#w::-webkit-inner-spin-button{appearance:none;width:20px;background:lime}#h::-webkit-inner-spin-button{display:none}</style>"
													 "<input id='n' type='number'><input id='w' type='number' style='top:40px'><input id='h' type='number' style='top:70px'><input id='p' type='number' style='top:100px'>");
	CHECK(rect_of(view, part_of(view, "n", "inner-spin-button")).size.x == 0.0f); // Chrome: 0 wide, the text gets the room
	CHECK(rect_of(view, part_of(view, "w", "inner-spin-button")).size.x == 20.0f);
	CHECK(style_of(view, part_of(view, "w", "inner-spin-button"))->background_color.g == doctest::Approx(1.0f));
	CHECK_FALSE(has_box(view, part_of(view, "h", "inner-spin-button")));
	CHECK(rect_of(view, part_of(view, "p", "inner-spin-button")).size.x == 15.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the spin button sits at the left of a right-to-left number field") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5' dir='rtl'>");
	const Rect2 r = rect_of(view, part_of(view, "a", "inner-spin-button"));
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(r.position.x == doctest::Approx(host.position.x + 4.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the search field's cancel button: 0.7em, inset 1px and 3px, shown over a field with text, and a click on it empties the field") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='search' value='abc'><input id='e' type='search' style='top:40px'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	const NodeId btn = part_of(view, "a", "search-cancel-button");
	const Rect2 r = rect_of(view, btn);
	const Rect2 host = a->get_bounding_rect();
	CHECK(r.size == Size2(9, 9));
	CHECK(r.position.x + r.size.x == doctest::Approx(host.position.x + host.size.x - 4.0f - 3.0f));
	CHECK(r.position.y == doctest::Approx(host.position.y + 6.0f)); // centred in the 15px line: (15 - 9) / 2, below the 3px of border and padding
	CHECK(style_of(view, btn)->opacity == 0.0f);
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, btn)->opacity == 1.0f);
	// An empty field shows none even under the pointer.
	view->gui_input(mouse_motion(Vector2(30, 50)));
	view->update_now();
	const NodeId ebtn = part_of(view, "e", "search-cancel-button");
	CHECK(style_of(view, ebtn)->opacity == 0.0f);
	// Press and release on the button: the field is emptied and keeps the focus; a press alone does nothing yet.
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Vector2 c = r.position + r.size / 2.0f;
	view->gui_input(mouse_motion(c));
	view->update_now();
	view->gui_input(mouse_button(c, true));
	CHECK(a->get_value() == "abc");
	view->gui_input(mouse_button(c, false));
	CHECK(a->get_value() == "");
	CHECK(log.count("input") == 1);
	CHECK(view->get_focused_element() == a);
	view->update_now();
	CHECK(style_of(view, btn)->opacity == 0.0f); // empty again: hidden
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] releasing away from the cancel button leaves the text") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='search' value='abc'>");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Rect2 r = rect_of(view, part_of(view, "a", "search-cancel-button"));
	const Vector2 c = r.position + r.size / 2.0f;
	view->gui_input(mouse_motion(c));
	view->update_now();
	view->gui_input(mouse_button(c, true));
	view->gui_input(mouse_button(Vector2(30, 20), false));
	CHECK(el(view, "a")->get_value() == "abc");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] ArrowUp and ArrowDown in a number field fire `change` after `input`, as the spin button does") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='1'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	a->focus();
	press(view, Key::UP);
	CHECK(a->get_value() == "2");
	CHECK(log.log == Vector<String>({ "input", "change" }));
	memdelete(view);
}

} // namespace TestHtmlUIFieldParts
