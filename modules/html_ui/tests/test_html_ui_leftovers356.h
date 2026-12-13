/**************************************************************************/
/*  test_html_ui_leftovers356.h                                           */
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

// The leftovers of the containment and find in page work (board task 356): find in page ignores accents as Chrome's does, an element with
// style containment has a counter scope of its own, and an inline-table sits on the bottom of its first cell's content.

namespace TestHtmlUILeftovers356 {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

static const char *FONT_STYLE = "@font-face{font-family:Parity;src:url(res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2)}html{font-family:Parity;font-size:16px;line-height:20px}";

TEST_CASE("[HtmlUI][Leftovers356][Find] find in page is accent-insensitive in both directions, and a ligature or an eszett matches its letters (Chrome's window.find)") {
	HtmlView *view = make_view(String("<style>") + FONT_STYLE + "</style>" + String::utf8("<p>café cafe CAFÉ Cafe naïve naive ﬁne fine straße strasse</p>"), Size2(800, 300));
	CHECK(view->find_text(String::utf8("cafe")) == 4);
	CHECK(view->find_text(String::utf8("café")) == 4);
	CHECK(view->find_text(String::utf8("CAFE")) == 4);
	CHECK(view->find_text(String::utf8("naive")) == 2);
	CHECK(view->find_text(String::utf8("naïve")) == 2);
	CHECK(view->find_text(String::utf8("fine")) == 2);
	CHECK(view->find_text(String::utf8("strasse")) == 2);
	CHECK(view->find_text(String::utf8("straße")) == 2);
	CHECK(view->find_text(String::utf8("é")) == 10); // an accent in the query is not significant either: every e, é and É
	CHECK(view->find_text(String::utf8("café"), true) == 1); // with the case kept, the accent is kept too
	CHECK(view->find_text(String::utf8("cafe"), true) == 1);
	// The highlight covers the characters of the page, not the folded ones: the ligature is one character, the eszett too.
	CHECK(view->find_text(String::utf8("fine")) == 2);
	CHECK(view->get_find_match_rects(0).size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers356][Counters] an element with style containment scopes counters: nothing outside is seen inside, nothing inside escapes, its own increment and set reach the outside, its own reset is not applied") {
	struct Case {
		const char *html;
		const char *expect; // the values of the spans with class i, as a space separated list
	};
	// Chrome 159 (parity fixture contain_style_counters).
	const Case cases[] = {
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:style'><span class=i></span><span class=i></span></div><span class=i></span></div>", "1 1 2 2" },
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:style;counter-increment:c 3'><span class=i></span></div><span class=i></span></div>", "1 1 5" },
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:style;counter-reset:c 5'><span class=i></span></div><span class=i></span></div>", "1 1 2" },
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:style'><span class=i></span><div style='counter-reset:c 7'><span class=i></span></div></div><span class=i></span></div>", "1 1 8 2" },
		{ "<div style='counter-reset:c'><span class=i></span><span class=i style='contain:style;counter-increment:c 2'></span><span class=i></span></div>", "1 3 4" },
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:content'><span class=i></span></div><span class=i></span></div>", "1 1 2" },
		{ "<div style='counter-reset:c'><span class=i></span><div style='contain:none'><span class=i></span></div><span class=i></span></div>", "1 2 3" },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String("<style>") + FONT_STYLE + ".i{counter-increment:c}.i::before{content:counter(c)}</style>" + c.html, Size2(800, 300));
		String got;
		for (const Box &b : view->get_layout_tree().boxes) {
			if (b.type == BOX_TEXT && b.pseudo == PSEUDO_ELEMENT_BEFORE) {
				got += (got.is_empty() ? "" : " ") + b.text;
			}
		}
		CHECK_MESSAGE(got == String(c.expect), c.html);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Leftovers356][Table] an inline-table sits on the bottom of the content box of its first row's cells, not on their first line (Chrome 159)") {
	// Parity fixture table_baseline_inline: a cell of one line (20px, padding 3px, border 1px, spacing 2px) puts the baseline 26px from the top of
	// the table, two lines 46px; a taller cell is in the parity fixture (the unit test page is in quirks mode, where a cell's height is its border box's).
	const struct {
		const char *table;
		float baseline;
	} cases[] = {
		{ "<tr><td>one</td></tr>", 26 },
		{ "<tr><td>one<br>two</td></tr>", 46 },
		{ "<tr><td>one</td></tr><tr><td>two</td></tr>", 26 },
	};
	for (const auto &c : cases) {
		HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}table{display:inline-table;border-spacing:2px}td{border:1px solid #333;padding:3px 5px}</style><div style='height:120px'><b id='m' style='display:inline-block;width:1px;height:0'></b><table id='t'>" + c.table + "</table></div>", Size2(800, 300));
		view->update_now();
		const float table_top = rect_of(view, el(view, "t")->get_node()).position.y;
		const float m_bottom = rect_of(view, el(view, "m")->get_node()).get_end().y;
		CHECK_MESSAGE(m_bottom - table_top == c.baseline, c.table);
		memdelete(view);
	}
}

} // namespace TestHtmlUILeftovers356
