/**************************************************************************/
/*  test_html_ui_find.h                                                   */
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
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Find in page (board task 343): HtmlView::find_text() and its neighbours: what is matched, the highlights painted behind the text
// (yellow, the current match orange), going to a match, and revealing hidden content as Chrome's find does.

namespace TestHtmlUIFind {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string("<style>body{margin:0;font:16px/20px sans-serif}</style>" + p_html, String());
	view->update_now();
	return view;
}

static int count_color(const DisplayList &p_list, const Color &p_color) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == PAINT_BOX && op.color.is_equal_approx(p_color) ? 1 : 0;
	}
	return n;
}

struct FindLog : public Object {
	Vector<Vector2i> log;
	void on(int p_index, int p_count) { log.push_back(Vector2i(p_index, p_count)); }
};

struct BeforeMatchLog : public Object {
	Vector<String> log;
	HtmlView *view = nullptr;
	void on(const Ref<HtmlEvent> &p_event) {
		log.push_back(p_event->get_target()->get_id() + (p_event->get_target()->has_attribute("hidden") ? " (still hidden)" : " (shown)"));
	}
};

TEST_CASE("[HtmlUI][Find] find_text counts matches, ignores case unless asked, and finds across inline elements") {
	HtmlView *view = make_view("<p id='a'>The cat and the Cat; a bo<b>ld</b> move.</p><p>THE end <span>of</span> the story</p>");
	CHECK(view->find_text("the") == 4);
	CHECK(view->get_find_match_count() == 4);
	CHECK(view->get_find_current_index() == 0);
	CHECK(view->find_text("the", true) == 2);
	CHECK(view->find_text("Cat", true) == 1);
	CHECK(view->find_text("bold") == 1); // across the <b> boundary
	CHECK(view->get_find_match_rects(0).size() == 2); // a rectangle for each text node it touches
	CHECK(view->find_text("d of t") == 1); // and a span
	CHECK(view->find_text("nothing like this") == 0);
	CHECK(view->get_find_current_index() == -1);
	CHECK(view->find_text("") == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] a match does not run past a block, a br or an inline-block") {
	HtmlView *view = make_view("<div>one</div><div>two</div><p>a<br>b</p><p>c<span style='display:inline-block'>d</span>e</p>");
	CHECK(view->find_text("onetwo") == 0);
	CHECK(view->find_text("ab") == 0);
	CHECK(view->find_text("cd") == 0);
	CHECK(view->find_text("one") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] find_next and find_previous move round the matches, wrapping, and report it") {
	HtmlView *view = make_view("<p>x one x two x three</p>");
	FindLog log;
	view->connect("find_changed", callable_mp(&log, &FindLog::on));
	CHECK(view->find_text("x") == 3);
	CHECK(view->get_find_current_index() == 0);
	CHECK(view->find_next() == 1);
	CHECK(view->find_next() == 2);
	CHECK(view->find_next() == 0); // wraps
	CHECK(view->find_previous() == 2);
	CHECK(view->find_previous() == 1);
	REQUIRE(log.log.size() >= 2);
	CHECK(log.log[0] == Vector2i(0, 3));
	CHECK(log.log[log.log.size() - 1] == Vector2i(1, 3));
	view->clear_find();
	CHECK(view->get_find_match_count() == 0);
	CHECK(view->get_find_current_index() == -1);
	CHECK(view->find_next() == -1);
	CHECK(log.log[log.log.size() - 1] == Vector2i(-1, 0));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] matches are highlighted behind the text, the current one in orange, and the highlight goes with clear_find") {
	HtmlView *view = make_view("<p>one two one two one</p>");
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 0);
	CHECK(view->find_text("one") == 3);
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 2);
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 1);
	// The highlight is painted before the text it is behind.
	int bg = -1, text = -1;
	const DisplayList &list = view->get_display_list();
	for (int i = 0; i < list.ops.size(); i++) {
		if (bg < 0 && list.ops[i].type == PAINT_BOX && list.ops[i].color.is_equal_approx(FIND_CURRENT_COLOR)) {
			bg = i;
		}
		if (text < 0 && list.ops[i].type == PAINT_TEXT) {
			text = i;
		}
	}
	CHECK(bg >= 0);
	CHECK(bg < text);
	// The rectangle covers the word and no more: 3 characters of a 16px sans-serif, well under the paragraph's width.
	const Vector<Rect2> rects = view->get_find_match_rects(0);
	REQUIRE(rects.size() == 1);
	CHECK(rects[0].size.x > 15.0f);
	CHECK(rects[0].size.x < 40.0f);
	CHECK(rects[0].size.y > 10.0f);
	view->find_next();
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 1); // it moved: still one
	view->clear_find();
	view->update_now();
	CHECK(count_color(view->get_display_list(), FIND_MATCH_COLOR) == 0);
	CHECK(count_color(view->get_display_list(), FIND_CURRENT_COLOR) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] the current match is scrolled to the middle of the view, and not when it is in view already") {
	String html = "<p id='top'>first match</p>";
	for (int i = 0; i < 30; i++) {
		html += "<p>filler</p>";
	}
	html += "<p id='far'>second match</p>";
	for (int i = 0; i < 30; i++) {
		html += "<p>filler</p>"; // room below it, so the middle of the view can be reached
	}
	HtmlView *view = make_view(html, Size2(400, 200));
	CHECK(view->find_text("match") == 2);
	CHECK(view->get_scroll_offset().y == doctest::Approx(0.0f)); // the first is on screen
	CHECK(view->find_next() == 1);
	const Vector<Rect2> rects = view->get_find_match_rects(1);
	REQUIRE(rects.size() == 1);
	CHECK(view->get_scroll_offset().y > 400.0f);
	CHECK(rects[0].get_center().y == doctest::Approx(100.0f).epsilon(0.05));
	CHECK(view->find_next() == 0);
	CHECK(view->get_scroll_offset().y == doctest::Approx(0.0f).epsilon(0.5));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] text that is not shown is not found: display: none, visibility: hidden, content-visibility: hidden; a textarea's value is (task 368)") {
	HtmlView *view = make_view(
			"<p>shown needle</p><p style='display:none'>needle none</p><p style='visibility:hidden'>needle invisible</p>"
			"<div style='content-visibility:hidden'>needle skipped</div><script>needle</script><textarea>needle area</textarea>"
			"<p style='opacity:0'>needle transparent</p>");
	CHECK(view->find_text("needle") == 3); // opacity: 0 is found in Chrome too, and so is the textarea's value (find in form values, task 368)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] a match in a closed <details> opens it, and not for text in its summary") {
	HtmlView *view = make_view("<details id='d'><summary>needle in summary</summary><p id='in'>and a needle inside</p></details>");
	CHECK(view->find_text("needle") == 2);
	CHECK(view->get_find_current_index() == 0);
	CHECK_FALSE(view->get_element_by_id("d")->has_attribute("open")); // the summary was on screen
	CHECK(view->find_next() == 1);
	CHECK(view->get_element_by_id("d")->has_attribute("open"));
	const Vector<Rect2> rects = view->get_find_match_rects(1); // laid out now, so it has a rectangle
	REQUIRE(rects.size() == 1);
	CHECK(rects[0].position.y > 20.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] a match under hidden=until-found fires beforematch, then shows the content") {
	HtmlView *view = make_view("<p>visible</p><div id='u' hidden='until-found'>some hidden needle text<div id='v' hidden='until-found'>another needle</div></div>");
	BeforeMatchLog log;
	log.view = view;
	view->get_element_by_id("u")->add_event_listener("beforematch", callable_mp(&log, &BeforeMatchLog::on));
	CHECK(view->find_text("needle") == 2);
	// Counting does not reveal; going to the first does, and the nested one only when it is the match.
	CHECK(view->get_find_current_index() == 0);
	REQUIRE(log.log.size() == 1);
	CHECK(log.log[0] == "u (still hidden)");
	CHECK_FALSE(view->get_element_by_id("u")->has_attribute("hidden"));
	CHECK(view->get_element_by_id("v")->has_attribute("hidden"));
	CHECK(view->find_next() == 1);
	CHECK_FALSE(view->get_element_by_id("v")->has_attribute("hidden"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] a match in content-visibility: auto content that is skipped is found, laid out and scrolled to") {
	String html;
	for (int i = 0; i < 40; i++) {
		html += "<div style='content-visibility:auto;contain-intrinsic-size:auto 60px'><p>section " + itos(i) + (i == 37 ? " with the needle" : "") + "</p></div>";
	}
	HtmlView *view = make_view(html, Size2(400, 200));
	CHECK(view->find_text("needle") == 1);
	view->update_now();
	CHECK(view->get_scroll_offset().y > 1500.0f);
	const Vector<Rect2> rects = view->get_find_match_rects(0);
	REQUIRE(rects.size() == 1);
	CHECK(rects[0].position.y > 0.0f);
	CHECK(rects[0].position.y < 200.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Find] the matches follow a change of the page") {
	HtmlView *view = make_view("<p id='p'>one two</p>");
	CHECK(view->find_text("o") == 2);
	view->get_element_by_id("p")->set_text_content("one two one oo");
	view->update_now();
	CHECK(view->get_find_match_count() == 5);
	memdelete(view);
}

} // namespace TestHtmlUIFind
