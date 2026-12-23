/**************************************************************************/
/*  test_html_ui_field_sizing.h                                           */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

// field-sizing: content (CSS Forms 1; task 639): an input, a textarea or a select as big as what it shows, and following it as it is typed
// into or changed. The widths and heights against Chrome 159 are in the parity fixture form_field_sizing (the fonts of this run are not
// that fixture's), so these look at how the size follows the content.

namespace TestHtmlUIFieldSizing {

using namespace HtmlUI;

static Ref<HtmlUITester> make(const String &p_html) {
	Ref<HtmlUITester> t = HtmlUITester::from_html(p_html, Vector2(800, 600));
	t->set_print_failures(false);
	return t;
}

static Rect2 rect_of(const Ref<HtmlUITester> &p_t, const String &p_selector) {
	return p_t->query(p_selector)->get_bounding_rect();
}

static const char *HEAD = "<style>body{margin:0} input,textarea{font:inherit;padding:0;border:0;margin:0;display:block} select{font:inherit;padding:0;border:0;margin:0;display:inline-block} .fc{field-sizing:content}</style>";

TEST_CASE("[HtmlUI][FieldSizing] the property parses and is not inherited") {
	Ref<HtmlUITester> t = make(String(HEAD) + "<div class='fc' id='d'><input id='a'></div><input id='b' style='field-sizing:content'><input id='c' style='field-sizing:bogus'>");
	CHECK(t->query("#d")->get_computed_style("field-sizing") == "content");
	CHECK(t->query("#a")->get_computed_style("field-sizing") == "fixed");
	CHECK(t->query("#b")->get_computed_style("field-sizing") == "content");
	CHECK(t->query("#c")->get_computed_style("field-sizing") == "fixed");
}

TEST_CASE("[HtmlUI][FieldSizing] an input is as wide as its value, its placeholder when it has none, and 1px for neither") {
	Ref<HtmlUITester> t = make(String(HEAD) + "<input id='fixed' value='hello'><input id='a' class='fc' value='hello'><input id='b' class='fc' value='hello hello hello'>"
											  "<input id='c' class='fc' placeholder='type here'><input id='d' class='fc'><input id='e' class='fc' value='hello' placeholder='type here a lot of text'>"
											  "<input id='f' class='fc' type='password' value='hello'><input id='g' class='fc' value='hello' style='padding:0 5px;border:3px solid;max-width:40px;box-sizing:border-box'>"
											  "<input id='h' class='fc' value='hello' style='width:300px'>");
	const float fixed = rect_of(t, "#fixed").size.x;
	const float a = rect_of(t, "#a").size.x;
	const float b = rect_of(t, "#b").size.x;
	CHECK(fixed > a * 2.0f); // (a fixed input is 20 characters wide)
	CHECK(b > a * 2.0f);
	CHECK(b < a * 4.0f);
	CHECK(rect_of(t, "#c").size.x > 20.0f);
	CHECK(rect_of(t, "#d").size.x == doctest::Approx(1.0f));
	CHECK(rect_of(t, "#e").size.x == doctest::Approx(a)); // the value, not the placeholder
	CHECK(rect_of(t, "#f").size.x > 20.0f);
	CHECK(rect_of(t, "#g").size.x == doctest::Approx(40.0f)); // max-width clamps the border box
	CHECK(rect_of(t, "#h").size.x == doctest::Approx(300.0f)); // and a width wins
	CHECK(rect_of(t, "#a").size.y == rect_of(t, "#fixed").size.y); // the height is the line's
}

TEST_CASE("[HtmlUI][FieldSizing] an input follows what is typed into it") {
	Ref<HtmlUITester> t = make(String(HEAD) + "<input id='a' class='fc'><input id='b'>");
	const float empty = rect_of(t, "#a").size.x;
	CHECK(empty == doctest::Approx(1.0f));
	t->type_text("hello", "#a");
	t->type_text("hello", "#b");
	t->settle();
	const float typed = rect_of(t, "#a").size.x;
	CHECK(typed > 20.0f);
	CHECK(typed < rect_of(t, "#b").size.x);
	t->type_text(" world", "#a");
	t->settle();
	CHECK(rect_of(t, "#a").size.x > typed + 5.0f);
	t->query("#a")->set_value("");
	t->settle();
	CHECK(rect_of(t, "#a").size.x == doctest::Approx(1.0f));
}

TEST_CASE("[HtmlUI][FieldSizing] a textarea has the longest line and the lines of its text, rows and cols left out") {
	Ref<HtmlUITester> t = make(String(HEAD) + "<textarea id='fixed'>a\nb</textarea><textarea id='a' class='fc'>a\nbb\ncccc</textarea><textarea id='b' class='fc' rows='9' cols='50'>a</textarea>"
											  "<textarea id='c' class='fc'></textarea><textarea id='d' class='fc' placeholder='say it'></textarea>"
											  "<textarea id='e' class='fc' style='width:80px'>one two three four five six seven eight nine ten</textarea>"
											  "<textarea id='f' class='fc' style='width:80px;max-height:45px'>one two three four five six seven eight nine ten</textarea>"
											  "<textarea id='g' class='fc' style='max-width:60px'>one two three four five six seven eight nine ten</textarea>");
	const float line = rect_of(t, "#b").size.y; // one line
	CHECK(line > 5.0f);
	CHECK(rect_of(t, "#a").size.y == doctest::Approx(3.0f * line));
	CHECK(rect_of(t, "#b").size.x < rect_of(t, "#fixed").size.x);
	CHECK(rect_of(t, "#c").size.x == doctest::Approx(1.0f));
	CHECK(rect_of(t, "#c").size.y == doctest::Approx(line));
	CHECK(rect_of(t, "#d").size.x > 20.0f); // the placeholder gives the size while the value is empty
	CHECK(rect_of(t, "#e").size.x == doctest::Approx(80.0f));
	CHECK(rect_of(t, "#e").size.y > 3.0f * line); // it wraps at the width it was given, and grows with the lines
	CHECK(rect_of(t, "#f").size.y == doctest::Approx(45.0f));
	CHECK(rect_of(t, "#g").size.x == doctest::Approx(60.0f));
	CHECK(rect_of(t, "#g").size.y > 3.0f * line);
	// Typing a new line grows it.
	t->query("#b")->set_value("a\nb");
	t->settle();
	CHECK(rect_of(t, "#b").size.y == doctest::Approx(2.0f * line));
}

TEST_CASE("[HtmlUI][FieldSizing] a select is as wide as the option it shows") {
	Ref<HtmlUITester> t = make(String(HEAD) + "<select id='fixed'><option>a</option><option selected>a much longer option</option></select>"
											  "<select id='a' class='fc'><option>a</option><option>a much longer option</option></select>"
											  "<select id='b' class='fc'><option>a</option><option selected>a much longer option</option></select>"
											  "<select id='c' class='fc' multiple><option>a</option><option>a much longer option</option></select>");
	const float narrow = rect_of(t, "#a").size.x;
	const float wide = rect_of(t, "#b").size.x;
	CHECK(wide > narrow + 40.0f);
	CHECK(rect_of(t, "#fixed").size.x >= wide - 1.0f); // a fixed one has the widest option's
	CHECK(rect_of(t, "#a").size.y == doctest::Approx(rect_of(t, "#fixed").size.y));
	CHECK(rect_of(t, "#c").size.x > narrow); // a list box is not sized by this
	t->query("#a")->set_value("a much longer option");
	t->settle();
	CHECK(rect_of(t, "#a").size.x == doctest::Approx(wide));
}

} // namespace TestHtmlUIFieldSizing
