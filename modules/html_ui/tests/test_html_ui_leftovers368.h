/**************************************************************************/
/*  test_html_ui_leftovers368.h                                           */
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

#pragma once

#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_find.h"

// The leftovers of find in page (board task 368): the values of text fields and textareas are found and painted inside the control,
// ::search-text styles the matches, and quotes (open-quote, close-quote, the quotes property) nest as Chrome's.

namespace TestHtmlUILeftovers368 {

using namespace HtmlUI;
using namespace TestHtmlUIFind;

TEST_CASE("[HtmlUI][Leftovers368][Find] the value of a text field or a textarea is found, and the placeholder of an empty one; a password is not") {
	HtmlView *view = make_view("<p>needle text</p><input id='a' value='an input needle'><textarea id='t'>line one\nneedle two</textarea>"
							   "<input type='password' value='needle'><input placeholder='needle'><input type='checkbox' value='needle'>");
	CHECK(view->find_text("needle") == 4); // the paragraph, the field, the textarea and the placeholder
	CHECK(view->find_text("input needle") == 1);
	CHECK(view->get_find_match_rects(0).size() == 1);
	CHECK(view->get_find_match_rects(0)[0].position.y > 10.0f); // inside the field, below the paragraph
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers368][Find] a match in a field is painted behind its text, the current one in orange") {
	HtmlView *view = make_view("<input id='a' value='one needle two needle' style='width:300px'>");
	CHECK(view->find_text("needle") == 2);
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 1);
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 1);
	CHECK(view->find_next() == 1);
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 1);
	view->clear_find();
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 0);
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers368][Find] a field that is hidden is not searched, and an edit changes what is found") {
	HtmlView *view = make_view("<input id='a' value='needle'><input style='display:none' value='needle'><input style='visibility:hidden' value='needle'>");
	CHECK(view->find_text("needle") == 1);
	view->get_element_by_id("a")->set_attribute("value", "a needle and a needle");
	view->update_now();
	CHECK(view->find_text("needle") == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers368][Find] ::search-text and ::search-text:current style the matches, in text and inside a field") {
	HtmlView *view = make_view("<style>::search-text{background-color:rgb(0,255,0)}::search-text:current{background-color:rgb(0,0,255)}</style>"
							   "<p>needle one needle</p><input value='a needle' style='width:200px'>");
	CHECK(view->find_text("needle") == 3);
	view->update_now();
	CHECK(count_color(view->get_display_list(), Color(0, 0, 1)) == 1); // the current one
	CHECK(count_color(view->get_display_list(), Color(0, 1, 0)) == 2); // the others
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 0);
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 0);
	CHECK(view->find_next() == 1);
	view->update_now();
	CHECK(count_color(view->get_display_list(), Color(0, 0, 1)) == 1);
	CHECK(count_color(view->get_display_list(), Color(0, 1, 0)) == 2);
	memdelete(view);
	// Without a rule Chrome's yellow and orange stay.
	view = make_view("<p>needle needle</p>");
	CHECK(view->find_text("needle") == 2);
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 1);
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 1);
	memdelete(view);
}

static String quote_marks(const String &p_html, const char *p_pseudo = "before") {
	HtmlView *view = make_view("<style>.o::before{content:open-quote}.c::before{content:close-quote}.no::before{content:no-open-quote}.nc::before{content:no-close-quote}.n{contain:style}</style>" + p_html);
	String got;
	for (const Box &b : view->get_layout_tree().boxes) {
		if (b.type == BOX_TEXT && b.pseudo == PSEUDO_ELEMENT_BEFORE) {
			got += (got.is_empty() ? "" : "|") + b.text;
		}
	}
	memdelete(view);
	return got;
}

TEST_CASE("[HtmlUI][Leftovers368][Quotes] open-quote and close-quote follow the depth of nesting, style containment restores it, and `quotes` and the language choose the marks (Chrome 159, parity fixture content_quotes_depth)") {
	const String lq = String::chr(0x201C), rq = String::chr(0x201D), ls = String::chr(0x2018), rs = String::chr(0x2019);
	CHECK(quote_marks("<i class=o></i><i class=o></i><i class=o></i><i class=c></i><i class=c></i><i class=c></i><i class=c></i><i class=o></i>") == lq + "|" + ls + "|" + ls + "|" + rs + "|" + rs + "|" + rq + "|" + lq);
	CHECK(quote_marks("<i class=o></i><i class=nc></i><i class=o></i>") == lq + "|" + lq);
	CHECK(quote_marks("<i class=no></i><i class=o></i>") == ls);
	// Inside style containment the depth goes on from outside and is put back on leaving.
	CHECK(quote_marks("<i class=o></i><span class=n><i class=o></i><i class=o></i></span><i class=o></i>") == lq + "|" + ls + "|" + ls + "|" + ls);
	CHECK(quote_marks("<i class=o></i><span class=n><i class=c></i></span><i class=c></i>") == lq + "|" + rq + "|" + rq);
	CHECK(quote_marks("<div style='quotes:\"<<\" \">>\" \"<\" \">\"'><i class=o></i><i class=o></i><i class=o></i><i class=c></i></div>") == String("<<|<|<|>"));
	CHECK(quote_marks("<div style='quotes:none'><i class=o></i><i class=c></i></div>") == String());
	CHECK(quote_marks("<div lang=fr><i class=o></i><i class=o></i></div>") == String::chr(0xAB) + "|" + String::chr(0xAB));
	CHECK(quote_marks("<div lang=de><i class=o></i><i class=o></i></div>") == String::chr(0x201E) + "|" + String::chr(0x201A));
	// The marks of a <q> follow the language of its parent: its own lang is not looked at (Chrome 159), where an element's is.
	CHECK(quote_marks("<q lang=de>x</q>") == lq);
	CHECK(quote_marks("<div lang=de><q>x</q></div>") == String::chr(0x201E));
	CHECK(quote_marks("<div lang=de><q lang=en>x</q></div>") == String::chr(0x201E));
	CHECK(quote_marks("<div lang=en><i class=o lang=de></i></div>") == String::chr(0x201E));
}

} // namespace TestHtmlUILeftovers368
