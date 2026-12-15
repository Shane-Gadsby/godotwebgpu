/**************************************************************************/
/*  test_html_ui_tables.h                                                 */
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

#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Tables and position: sticky. The numbers that matter against Chrome are the parity fixtures (table_*, pos_sticky_*);
// these cover what the fixtures cannot: a scrolled sticky box, the anonymous boxes, the row group order.

namespace TestHtmlUITables {

using namespace HtmlUI;

static HtmlView *make_table_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

TEST_CASE("[HtmlUI][Tables] a table lays its cells out in a grid") {
	HtmlView *view = make_table_view("<style>body{margin:0}table{border-spacing:0}td{padding:0;height:20px}</style>"
									 "<table id='t'><tr><td id='a' style='width:50px'></td><td id='b' style='width:70px'></td></tr>"
									 "<tr><td id='c' colspan='2'></td></tr></table>");
	CHECK(border_rect_of(view, "a") == Rect2(0, 0, 50, 20));
	CHECK(border_rect_of(view, "b") == Rect2(50, 0, 70, 20));
	CHECK(border_rect_of(view, "c") == Rect2(0, 20, 120, 20));
	CHECK(border_rect_of(view, "t") == Rect2(0, 0, 120, 40));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] a percentage width is truncated to 1/64 px and the columns add up to it, as in Blink") {
	// 97.3% of 400 is 389.2 in a float and 389.1875 (24908 / 64) as a LayoutUnit; 33.3% columns are truncated too, and the last takes
	// what that leaves, so the grid ends where the table does (and so does the line of a collapsed border).
	HtmlView *view = make_table_view("<style>body{margin:0}table{border-collapse:collapse;position:absolute;left:0;top:0;width:97.3%}"
									 "td{width:33.3%;padding:0;height:10px}</style>"
									 "<table id='t'><tr><td id='a'></td><td id='b'></td><td id='c'></td></tr></table>");
	CHECK(border_rect_of(view, "t").size.x == 389.1875f);
	const Rect2 a = border_rect_of(view, "a");
	const Rect2 b = border_rect_of(view, "b");
	const Rect2 c = border_rect_of(view, "c");
	CHECK(Math::fmod(a.size.x * 64, (real_t)1.0) == 0.0f);
	CHECK(Math::fmod(b.size.x * 64, (real_t)1.0) == 0.0f);
	CHECK(c.position.x + c.size.x == doctest::Approx(389.1875f).epsilon(0.00001));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] border-spacing and rowspan") {
	HtmlView *view = make_table_view("<style>body{margin:0}table{border-spacing:4px 2px}td{padding:0;width:30px;height:10px}</style>"
									 "<table id='t'><tr><td id='a' rowspan='2'></td><td id='b'></td></tr><tr><td id='c'></td></tr></table>");
	CHECK(border_rect_of(view, "a") == Rect2(4, 2, 30, 22));
	CHECK(border_rect_of(view, "b") == Rect2(38, 2, 30, 10));
	CHECK(border_rect_of(view, "c") == Rect2(38, 14, 30, 10));
	CHECK(border_rect_of(view, "t") == Rect2(0, 0, 72, 26));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] tfoot is laid out last and thead first, whatever the source order") {
	HtmlView *view = make_table_view("<style>body{margin:0}table{border-spacing:0}td{padding:0;width:20px;height:10px}</style>"
									 "<table><tfoot><tr><td id='f'></td></tr></tfoot><tbody><tr><td id='b'></td></tr></tbody><thead><tr><td id='h'></td></tr></thead></table>");
	CHECK(border_rect_of(view, "h").position.y == 0.0f);
	CHECK(border_rect_of(view, "b").position.y == 10.0f);
	CHECK(border_rect_of(view, "f").position.y == 20.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] loose cells get an anonymous table, row and cell around them") {
	HtmlView *view = make_table_view("<style>body{margin:0}</style><div id='w'><div id='c' style='display:table-cell'>x</div></div><div id='t' style='display:table'>text</div>");
	const LayoutTree &tree = view->get_layout_tree();
	Ref<HtmlElement> c = view->get_element_by_id("c");
	const Box &cell = tree.boxes[tree.node_to_box[c->get_node()]];
	REQUIRE(cell.parent != INVALID_BOX);
	const Box &row = tree.boxes[cell.parent];
	CHECK(row.anonymous);
	CHECK(row.style->display == DISPLAY_TABLE_ROW);
	CHECK(tree.boxes[row.parent].style->display == DISPLAY_TABLE);
	// Text directly in a table is wrapped too: the table grows a row holding a cell.
	Ref<HtmlElement> t = view->get_element_by_id("t");
	const Box &table = tree.boxes[tree.node_to_box[t->get_node()]];
	REQUIRE(table.first_child != INVALID_BOX);
	CHECK(tree.boxes[table.first_child].style->display == DISPLAY_TABLE_ROW);
	CHECK(tree.boxes[tree.boxes[table.first_child].first_child].style->display == DISPLAY_TABLE_CELL);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] border-collapse shares each border between the cells") {
	HtmlView *view = make_table_view("<style>body{margin:0}table{border-collapse:collapse}td{padding:0;border:2px solid;width:20px;height:10px}</style>"
									 "<table id='t'><tr><td id='a'></td><td id='b'></td></tr></table>");
	const Box &a = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("a")->get_node()]];
	CHECK(a.border.left == 1.0f);
	CHECK(a.border.right == 1.0f);
	// The table has half of the outer borders; the cells add up to its width.
	CHECK(border_rect_of(view, "t").size.x == doctest::Approx(border_rect_of(view, "a").size.x + border_rect_of(view, "b").size.x + 2.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] table-layout: fixed shares the width left over by the first row equally") {
	HtmlView *view = make_table_view("<style>body{margin:0}table{table-layout:fixed;width:300px;border-spacing:0}td{padding:0}</style>"
									 "<table><tr><td id='a' style='width:100px'>a long text that would widen an automatic column</td><td id='b'>x</td><td id='c'>y</td></tr></table>");
	CHECK(border_rect_of(view, "a").size.x == doctest::Approx(100.0f));
	CHECK(border_rect_of(view, "b").size.x == doctest::Approx(100.0f));
	CHECK(border_rect_of(view, "c").size.x == doctest::Approx(100.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] position: sticky follows the scroll offset and stays inside its containing block") {
	HtmlView *view = make_table_view("<style>body{margin:0}#w{height:1000px;margin-top:20px}#bar{position:sticky;top:10px;height:30px}</style>"
									 "<div id='w'><div id='bar'>bar</div></div>",
			Size2(400, 300));
	CHECK(border_rect_of(view, "bar").position.y == 20.0f); // at scroll 0 it is where flow put it
	view->set_scroll_offset(Vector2(0, 100));
	view->update_now();
	CHECK(border_rect_of(view, "bar").position.y == 110.0f); // drawn 10 px below the top of the view
	view->set_scroll_offset(Vector2(0, 5));
	view->update_now();
	CHECK(border_rect_of(view, "bar").position.y == 20.0f); // 5 + 10 is still above its flow position
	view->set_scroll_offset(Vector2(0, 700));
	view->update_now();
	CHECK(border_rect_of(view, "bar").position.y == 710.0f);
	view->set_scroll_offset(Vector2(0, 0));
	view->update_now();
	CHECK(border_rect_of(view, "bar").position.y == 20.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tables] position: sticky is bounded by the parent's end") {
	HtmlView *view = make_table_view("<style>body{margin:0}#w{height:150px}#s{height:600px}#bar{position:sticky;top:0;height:30px}</style>"
									 "<div id='w'><div id='bar'>bar</div></div><div id='s'></div>",
			Size2(400, 300));
	view->set_scroll_offset(Vector2(0, 400));
	view->update_now();
	CHECK(border_rect_of(view, "bar").position.y == 120.0f); // the bottom of its 150 px parent
	memdelete(view);
}

struct ToggleCounter : public Object {
	int count = 0;
	void on(const Ref<HtmlEvent> &) { count++; }
};

TEST_CASE("[HtmlUI][Tables] a closed <details> shows only its summary, and clicking the summary toggles it") {
	HtmlView *view = make_table_view("<style>body{margin:0}summary{height:20px}#c{height:30px}</style>"
									 "<details id='d'><summary id='s'>sum</summary><div id='c'>body</div></details>");
	ToggleCounter counter;
	Ref<HtmlElement> d = view->get_element_by_id("d");
	d->add_event_listener("toggle", callable_mp(&counter, &ToggleCounter::on), false);
	CHECK_FALSE(view->get_layout_tree().node_to_box.has(view->get_element_by_id("c")->get_node()));
	CHECK(border_rect_of(view, "d").size.y == 20.0f);
	view->click_node(view->get_element_by_id("s")->get_node());
	view->update_now();
	CHECK(d->has_attribute("open"));
	CHECK(counter.count == 1);
	CHECK(border_rect_of(view, "c").size.y == 30.0f);
	CHECK(border_rect_of(view, "d").size.y == 50.0f);
	view->click_node(view->get_element_by_id("s")->get_node());
	view->update_now();
	CHECK_FALSE(d->has_attribute("open"));
	CHECK(counter.count == 2);
	CHECK(border_rect_of(view, "d").size.y == 20.0f);
	memdelete(view);
}

} // namespace TestHtmlUITables
