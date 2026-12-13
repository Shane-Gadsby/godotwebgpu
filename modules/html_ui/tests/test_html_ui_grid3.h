/**************************************************************************/
/*  test_html_ui_grid3.h                                                  */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Subgrid (CSS Grid 2) and masonry (CSS Grid 3). Subgrid is held to Chrome by the parity fixtures (subgrid_*); these pin the
// numbers with sizes that need no font, and the cases the fixtures leave out. Chrome 159 has no masonry without a flag, and
// even with `--enable-experimental-web-platform-features` it spells it `display: grid-lanes`, not `grid-template-rows:
// masonry`: the expected numbers below are what that flagged Chrome gave for the same items.

namespace TestHtmlUIGrid3 {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

static void check_rect(HtmlView *p_view, const String &p_id, float p_x, float p_y, float p_w, float p_h) {
	const Rect2 r = rect_of(p_view, p_id);
	CHECK_MESSAGE(r.position.x == doctest::Approx(p_x).epsilon(0.002), vformat("%s x", p_id));
	CHECK_MESSAGE(r.position.y == doctest::Approx(p_y).epsilon(0.002), vformat("%s y", p_id));
	CHECK_MESSAGE(r.size.x == doctest::Approx(p_w).epsilon(0.002), vformat("%s w", p_id));
	CHECK_MESSAGE(r.size.y == doctest::Approx(p_h).epsilon(0.002), vformat("%s h", p_id));
}

TEST_CASE("[HtmlUI][Subgrid] a subgrid in the columns uses its parent's tracks, inside its own border and padding") {
	HtmlView *view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:100px 1fr 50px;column-gap:10px;width:400px}"
							   "#s{display:grid;grid-template-columns:subgrid;grid-column:1 / 4;padding:0 5px;border:1px solid}"
							   "#s>div{height:20px}</style><div id='g'><div id='s'><div id='a'></div><div id='b'></div><div id='c'></div></div></div>");
	// The outer columns are 100 and 50, the middle one 400 - 150 - 20 = 230. The first and last items keep clear of the 6px edges.
	check_rect(view, "a", 6, 1, 94, 20);
	check_rect(view, "b", 110, 1, 230, 20);
	check_rect(view, "c", 350, 1, 44, 20);
	check_rect(view, "s", 0, 0, 400, 22);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] the items of a subgrid size the parent's auto tracks") {
	HtmlView *view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:auto auto;width:300px}"
							   "#s{display:grid;grid-template-columns:subgrid;grid-column:1 / 3}"
							   "#a{width:70px;height:10px}#b{width:30px;height:10px}#x{height:10px}</style>"
							   "<div id='g'><div id='s'><div id='a'></div><div id='b'></div></div><div id='x'></div></div>");
	// The auto tracks share the 200px left over their contents (70 and 30), 100 each: the items sit at the start of those tracks (the numbers of
	// the parity fixture subgrid_auto_tracks).
	check_rect(view, "a", 0, 0, 70, 10);
	check_rect(view, "b", 170, 0, 30, 10);
	check_rect(view, "x", 0, 10, 170, 10);
	memdelete(view);
	// With nothing to share the tracks are exactly what the subgrid's items ask, plus the subgrid's padding at the ends.
	view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:auto auto;width:fit-content}"
					 "#s{display:grid;grid-template-columns:subgrid;grid-column:1 / 3;padding:0 4px}"
					 "#a{width:70px;height:10px}#b{width:30px;height:10px}</style>"
					 "<div id='g'><div id='s'><div id='a'></div><div id='b'></div></div></div>");
	check_rect(view, "a", 4, 0, 70, 10);
	check_rect(view, "b", 74, 0, 30, 10);
	check_rect(view, "g", 0, 0, 108, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] subgrids in the rows line the rows of cards up") {
	HtmlView *view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:100px 100px;width:200px}"
							   ".c{display:grid;grid-template-rows:subgrid;grid-row:span 2}"
							   ".t{height:20px}.u{height:40px}.b{height:50px}.v{height:30px}</style>"
							   "<div id='g'><div class='c' id='c1'><div class='t' id='t1'></div><div class='b' id='b1'></div></div>"
							   "<div class='c' id='c2'><div class='u' id='t2'></div><div class='v' id='b2'></div></div></div>");
	// The first row is as tall as the taller title (40), the second as the taller body (50), in both cards.
	check_rect(view, "t1", 0, 0, 100, 20);
	check_rect(view, "b1", 0, 40, 100, 50);
	check_rect(view, "t2", 100, 0, 100, 40);
	check_rect(view, "b2", 100, 40, 100, 30);
	check_rect(view, "c1", 0, 0, 100, 90);
	check_rect(view, "c2", 100, 0, 100, 90);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] gaps are inherited and can be replaced") {
	const String page = "<style>body{margin:0}#g{display:grid;grid-template-columns:50px 50px 50px;column-gap:20px;row-gap:10px;width:190px}"
						"#s{display:grid;grid-template-columns:subgrid;grid-column:1 / 4;%s}#s>div{height:10px}</style>"
						"<div id='g'><div id='s'><div id='a'></div><div id='b'></div><div id='c'></div></div></div>";
	// Inherited: the items sit in the parent's columns, 20px apart.
	HtmlView *view = make_view(vformat(page, ""));
	check_rect(view, "a", 0, 0, 50, 10);
	check_rect(view, "b", 70, 0, 50, 10);
	check_rect(view, "c", 140, 0, 50, 10);
	memdelete(view);
	// Replaced: the gap between its tracks is 4px, the difference going into the tracks beside it, so the lines do not move.
	view = make_view(vformat(page, "column-gap:4px"));
	check_rect(view, "a", 0, 0, 58, 10);
	check_rect(view, "b", 62, 0, 66, 10); // 50 + 8 + 8 on both sides
	check_rect(view, "c", 132, 0, 58, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] line names: the parent's are visible inside, and the subgrid adds its own") {
	HtmlView *view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:[a] 80px [b] 1fr [c] 80px [d];width:400px}"
							   "#s{display:grid;grid-template-columns:subgrid [x] [y] [z] [w];grid-column:a / d}"
							   "#s>div{height:10px}#i1{grid-column:x / y}#i2{grid-column:b / c}#i3{grid-column:z / w}</style>"
							   "<div id='g'><div id='s'><div id='i1'></div><div id='i2'></div><div id='i3'></div></div></div>");
	check_rect(view, "i1", 0, 0, 80, 10);
	check_rect(view, "i2", 80, 0, 240, 10);
	check_rect(view, "i3", 320, 0, 80, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] `subgrid` parses with names and reads back; elsewhere it acts as none") {
	HtmlView *view = make_view("<style>body{margin:0}#a{grid-template-columns:subgrid [x] [y z]}#b{grid-template-rows:subgrid repeat(2, [r]) repeat(auto-fill, [q])}"
							   "#c{display:grid;grid-template-columns:subgrid;width:200px}#c>div{height:10px}#d{grid-template-rows:masonry}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'><div id='c1'></div><div id='c2'></div></div><div id='d'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("grid-template-columns") == "subgrid [x] [y z]");
	CHECK(view->get_element_by_id("b")->get_computed_style("grid-template-rows") == "subgrid [r] [r] repeat(auto-fill, [q])");
	CHECK(view->get_element_by_id("d")->get_computed_style("grid-template-rows") == "masonry");
	// No parent grid: the container has the single implicit column of `none`: its items stack.
	check_rect(view, "c1", 0, 0, 200, 10);
	check_rect(view, "c2", 0, 10, 200, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] a subgrid inside a subgrid sizes the root's tracks, and keeps clear of every edge it touches") {
	HtmlView *view = make_view("<style>body{margin:0}#g{display:grid;grid-template-columns:auto auto auto;width:fit-content;gap:4px}"
							   "#s{display:grid;grid-template-columns:subgrid;grid-column:1 / 4;padding:0 3px;border:2px solid}"
							   "#t{display:grid;grid-template-columns:subgrid;grid-column:2 / 4;padding:0 2px}"
							   "#u{display:grid;grid-template-columns:subgrid;grid-column:2 / 3}#a,#b,#c{height:10px}#a{width:20px}#b{width:30px}#c{width:90px}</style>"
							   "<div id='g'><div id='s'><div id='a'></div><div id='t'><div id='b'></div><div id='u'><div id='c'></div></div></div></div></div>");
	// Column 1 is a (20) and the 5px edge of s; column 2 is b (30) and t's 2px; column 3 is c (90) and the edges t (2) and s (5) share at
	// the end. Only the grandchild c (three levels down) makes the third one 97 wide: the numbers of the parity fixture subgrid_deep.
	check_rect(view, "g", 0, 0, 162, 14);
	check_rect(view, "a", 5, 2, 20, 10);
	check_rect(view, "b", 31, 2, 30, 10);
	check_rect(view, "u", 65, 2, 90, 10);
	check_rect(view, "c", 65, 2, 90, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] a grid-template with area strings has no subgrid rows") {
	HtmlView *view = make_view("<style>#a{display:grid;grid-template:subgrid / 1fr 1fr}#b{display:grid;grid-template:'x y' subgrid / subgrid}#c{display:grid;grid-template:1fr 1fr / subgrid}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div>");
	// The first and the last are valid: subgrid rows with two columns, two rows with subgrid columns.
	CHECK(view->get_element_by_id("a")->get_computed_style("grid-template-rows") == "subgrid");
	CHECK(view->get_element_by_id("c")->get_computed_style("grid-template-columns") == "subgrid");
	// Area strings name the rows themselves: `subgrid` after one makes the declaration invalid, so everything stays `none`.
	CHECK(view->get_element_by_id("b")->get_computed_style("grid-template-areas") == "none");
	CHECK(view->get_element_by_id("b")->get_computed_style("grid-template-rows") == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Subgrid] incremental layout equals a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page("<div id='g' style='display:grid;grid-template-columns:70px auto 1fr;width:420px;gap:6px'><div id='top' class='card' style='grid-column:1/4'>head</div>"
				 "<div id='s' class='card' style='display:grid;grid-template-columns:subgrid;grid-column:1 / 4;column-gap:2px'><div id='a'>a</div><div id='b'>bbb bbb</div><div id='c'>c</div></div>"
				 "<div id='r1' class='card' style='display:grid;grid-template-rows:subgrid;grid-row:span 2'><div id='r1a'>one</div><div id='r1b'>two</div></div>"
				 "<div id='r2' class='card' style='display:grid;grid-template-rows:subgrid;grid-row:span 2'><div id='r2a'>one</div><div id='r2b'>two</div></div></div>",
			"");
	const Fixture::Edit edits[] = {
		{ "b", "t", LONG_TEXT },
		{ "b", "t", "x" },
		{ "r2a", "t", LONG_TEXT },
		{ "r1b", "t", LONG_TEXT },
		{ "r1b", "t", "two" },
		{ "s", "s", "column-gap: 10px" },
		{ "s", "s", "padding: 8px" },
		{ "a", "s", "width: 100px" },
		{ "top", "t", LONG_TEXT },
		{ "g", "s", "display:grid;grid-template-columns:70px auto 1fr;width:300px;gap:6px" },
		{ "r2", "a", "extra" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
}

// ---- Masonry

static const char *MASONRY_PAGE = "<style>body{margin:0}.w{display:grid;grid-template-columns:repeat(3,100px);grid-template-rows:masonry;gap:10px 8px;width:400px}"
								  "#w>div,#w2>div{background:#ccf}</style>";

TEST_CASE("[HtmlUI][Masonry] items go to the column where they end up highest, and the container is as tall as the tallest column") {
	// What Chrome (display: grid-lanes, behind its experimental flag) gives for the same nine items.
	HtmlView *view = make_view(String(MASONRY_PAGE) + "<div class='w' id='w'><div id='a' style='height:50px'></div><div id='b' style='height:30px'></div><div id='c' style='height:80px'></div>"
													  "<div id='d' style='height:20px'></div><div id='e' style='height:44px'></div><div id='f' style='height:20px'></div>"
													  "<div id='g' style='grid-column:2;height:25px'></div><div id='h' style='grid-column:span 2;height:25px'></div><div id='i' style='height:60px'></div></div>");
	check_rect(view, "w", 0, 0, 400, 160);
	check_rect(view, "a", 0, 0, 100, 50);
	check_rect(view, "b", 108, 0, 100, 30);
	check_rect(view, "c", 216, 0, 100, 80);
	check_rect(view, "d", 108, 40, 100, 20);
	check_rect(view, "e", 0, 60, 100, 44);
	check_rect(view, "f", 108, 70, 100, 20);
	check_rect(view, "g", 108, 100, 100, 25);
	check_rect(view, "h", 0, 135, 208, 25);
	check_rect(view, "i", 216, 90, 100, 60);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] a column within 1em of the best is as good as the best, and the first one after the last item's wins") {
	HtmlView *view = make_view(String(MASONRY_PAGE) + "<div class='w' id='w'><div id='a' style='height:100px'></div><div id='b' style='height:60px'></div><div id='c' style='height:52px'></div>"
													  "<div id='d' style='height:20px'></div><div id='e' style='height:20px'></div></div>");
	// After the first three the columns end at 110, 70 and 62: 70 is within 16px of 62, so d goes to the second column; e then goes to the third (62).
	check_rect(view, "d", 108, 70, 100, 20);
	check_rect(view, "e", 216, 62, 100, 20);
	check_rect(view, "w", 0, 0, 400, 100);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] display: grid-lanes packs like grid-template-rows: masonry, with the ties Chrome's flagged build breaks") {
	// The numbers of Chrome 159 with --enable-experimental-web-platform-features (display: grid-lanes is not on by default).
	HtmlView *view = make_view("<style>body{margin:0;font-size:14px}.m{display:grid-lanes;width:300px;gap:10px;grid-template-columns:100px 100px 80px}</style>"
							   "<div class='m' id='a'><div id='a1' style='height:50px'></div><div id='a2' style='height:30px'></div><div id='a3' style='height:40px'></div>"
							   "<div id='a4' style='height:20px'></div><div id='a5' style='height:60px'></div></div>");
	// a5 sees the lanes end at 60, 70 and 50: all within 14px of the best (50), and the first after the lane of a4 (the second) is the third.
	check_rect(view, "a", 0, 0, 300, 110);
	check_rect(view, "a4", 110, 40, 100, 20);
	check_rect(view, "a5", 220, 50, 80, 60);
	CHECK(view->get_element_by_id("a")->get_computed_style("display") == "grid-lanes");
	memdelete(view);
	// Auto-fill lanes with their own gaps; the rows of the template are not used.
	view = make_view("<style>body{margin:0;font-size:14px}.m{display:grid-lanes;width:300px;grid-template-columns:repeat(auto-fill,minmax(80px,1fr));column-gap:7px;row-gap:3px;grid-template-rows:60px 60px}</style>"
					 "<div class='m' id='e'><div id='e1' style='height:50px'></div><div id='e2' style='height:30px'></div><div id='e3' style='height:40px'></div>"
					 "<div id='e4' style='height:20px'></div><div id='e5' style='height:60px'></div><div id='e6' style='height:10px'></div></div>");
	check_rect(view, "e", 0, 0, 300, 103);
	check_rect(view, "e4", 102.328125, 33, 95.328125, 20);
	check_rect(view, "e5", 204.65625, 43, 95.328125, 60);
	check_rect(view, "e6", 0, 53, 95.328125, 10);
	memdelete(view);
	// inline-grid-lanes, and the values that read back.
	view = make_view("<style>#a{display:inline-grid-lanes;grid-lanes-direction:column}#b{display:grid-lanes;grid-lanes-direction:row;flow-tolerance:5px}#c{display:grid;item-tolerance:2em}#d{flow-tolerance:-1px;grid-lanes-direction:diagonal}</style>"
					 "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("display") == "inline-grid-lanes");
	CHECK(view->get_element_by_id("a")->get_computed_style("grid-lanes-direction") == "column");
	CHECK(view->get_element_by_id("b")->get_computed_style("grid-lanes-direction") == "row");
	CHECK(view->get_element_by_id("b")->get_computed_style("flow-tolerance") == "5px");
	CHECK(view->get_element_by_id("c")->get_computed_style("flow-tolerance") == "32px");
	CHECK(view->get_element_by_id("d")->get_computed_style("flow-tolerance") == "normal");
	CHECK(view->get_element_by_id("d")->get_computed_style("grid-lanes-direction") == "normal");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] flow-tolerance sets how far a lane may be from the best, and 0 always takes the best") {
	const String page = "<style>body{margin:0;font-size:20px}.m{display:grid-lanes;width:200px;grid-template-columns:100px 100px}</style>";
	// The second lane ends 15px above the first: within 1em (20px), so c goes first-after-b's-lane, the first lane; with flow-tolerance: 0 it goes to the best.
	const String items = "<div id='a' style='height:65px'></div><div id='b' style='height:50px'></div><div id='c' style='height:10px'></div>";
	HtmlView *view = make_view(page + "<div class='m' id='m'>" + items + "</div>");
	check_rect(view, "c", 0, 65, 100, 10);
	memdelete(view);
	view = make_view(page + "<div class='m' id='m' style='flow-tolerance:0'>" + items + "</div>");
	check_rect(view, "c", 100, 50, 100, 10);
	memdelete(view);
	view = make_view(page + "<div class='m' id='m' style='item-tolerance:10px'>" + items + "</div>");
	check_rect(view, "c", 100, 50, 100, 10);
	memdelete(view);
	view = make_view(page + "<div class='m' id='m' style='flow-tolerance:15px'>" + items + "</div>");
	check_rect(view, "c", 0, 65, 100, 10);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] auto-height items, margins, padding on the container, and 1fr columns") {
	HtmlView *view = make_view("<style>body{margin:0}#w2{display:grid;grid-template-columns:100px 1fr 2fr;grid-template-rows:masonry;gap:10px 8px;padding:5px;border:2px solid red}"
							   "#w2>div{background:#ccf}</style><div id='w2'><div id='a2' style='height:40px'></div><div id='b2' style='height:60px'></div>"
							   "<div id='c2' style='width:50px;height:20px;margin:3px'></div><div id='d2' style='height:20px'></div></div>");
	// The same as Chrome's flagged grid-lanes: the third item's margin counts in its column, the fourth goes first to the column within 1em.
	check_rect(view, "a2", 7, 7, 100, 40);
	check_rect(view, "b2", 115, 7, 223.328125, 60);
	check_rect(view, "c2", 349.328125, 10, 50, 20);
	check_rect(view, "d2", 7, 57, 100, 20);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] a definite height is not exceeded and an empty masonry is empty") {
	HtmlView *view = make_view(String(MASONRY_PAGE) + "<div class='w' id='w' style='height:50px'><div id='a' style='height:40px'></div><div id='b' style='height:40px'></div><div id='c' style='height:40px'></div><div id='d' style='height:40px'></div></div>"
													  "<div class='w' id='e'></div>");
	check_rect(view, "w", 0, 0, 400, 50);
	check_rect(view, "d", 0, 50, 100, 40); // overflows: the container keeps its height
	check_rect(view, "e", 0, 50, 400, 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] incremental layout equals a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page("<div id='w' style='display:grid;grid-template-columns:repeat(3,110px);grid-template-rows:masonry;gap:6px;width:360px'><div id='a' class='card'>a</div><div id='b' class='card'>bbb</div>"
				 "<div id='c' class='card'>c</div><div id='d' class='card'>d</div><div id='e' class='card' style='grid-column:span 2'>e</div></div><div id='after' class='card'>after</div>",
			"");
	const Fixture::Edit edits[] = {
		{ "a", "t", LONG_TEXT },
		{ "b", "t", LONG_TEXT },
		{ "a", "t", "a" },
		{ "d", "s", "height: 90px" },
		{ "w", "a", "added" },
		{ "e", "s", "grid-column: 2" },
		{ "w", "s", "display:grid;grid-template-columns:repeat(2,110px);grid-template-rows:masonry;gap:6px;width:240px" },
		{ "w", "r", "" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
}

TEST_CASE("[HtmlUI][Masonry] flow-tolerance: a percentage is of the container's width, infinite deals the items out in order") {
	const String page = "<style>body{margin:0;font-size:20px}.m{display:grid-lanes;width:200px;grid-template-columns:100px 100px}</style>";
	const String items = "<div id='a' style='height:65px'></div><div id='b' style='height:50px'></div><div id='c' style='height:10px'></div>";
	// 10% of the 200px is 20px: the first lane, 15px lower than the best, is within it; 5% is 10px, it is not.
	HtmlView *view = make_view(page + "<div class='m' style='flow-tolerance:10%'>" + items + "</div>");
	check_rect(view, "c", 0, 65, 100, 10);
	memdelete(view);
	view = make_view(page + "<div class='m' style='flow-tolerance:5%'>" + items + "</div>");
	check_rect(view, "c", 100, 50, 100, 10);
	memdelete(view);
	// infinite: the first lane after the one the last item went to, however much lower it is.
	const String four = "<div id='a' style='height:100px'></div><div id='b' style='height:10px'></div><div id='c' style='height:10px'></div><div id='d' style='height:10px'></div>";
	view = make_view(page + "<div class='m'>" + four + "</div>");
	check_rect(view, "c", 100, 10, 100, 10);
	check_rect(view, "d", 100, 20, 100, 10);
	memdelete(view);
	view = make_view(page + "<div class='m' id='m' style='flow-tolerance:infinite'>" + four + "</div>");
	check_rect(view, "c", 0, 100, 100, 10);
	check_rect(view, "d", 100, 10, 100, 10);
	CHECK(view->get_element_by_id("m")->get_computed_style("flow-tolerance") == "infinite");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Masonry] grid-lanes-direction: row deals the items out along rows, as wide as their content") {
	const String page = "<style>body{margin:0}.m{display:grid-lanes;grid-lanes-direction:row;grid-template-rows:repeat(3,40px);width:300px;gap:10px 8px}</style>";
	const String items = "<div id='a' style='width:50px;height:30px'></div><div id='b' style='width:80px;height:30px'></div><div id='c' style='width:30px;height:30px'></div><div id='d' style='width:60px;height:30px'></div>";
	HtmlView *view = make_view(page + "<div class='m' id='m'>" + items + "</div>");
	// Chrome 159 (display: grid-lanes behind its flag): the numbers of the parity fixture lanes_row_ties.
	check_rect(view, "m", 0, 0, 300, 140);
	check_rect(view, "a", 0, 0, 50, 30);
	check_rect(view, "b", 0, 50, 80, 30);
	check_rect(view, "c", 0, 100, 30, 30);
	check_rect(view, "d", 38, 100, 60, 30);
	memdelete(view);
	// Without a direction the templates decide: only grid-template-rows given, the lanes are rows.
	view = make_view("<style>body{margin:0}.m{display:grid-lanes;grid-template-rows:40px 40px;width:300px}</style><div class='m'><div id='a' style='width:50px'>x</div><div id='b' style='width:20px'>y</div><div id='c' style='width:30px'>z</div></div>");
	check_rect(view, "b", 0, 40, 20, 40);
	check_rect(view, "c", 20, 40, 30, 40);
	memdelete(view);
}

} // namespace TestHtmlUIGrid3
