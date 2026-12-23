/**************************************************************************/
/*  test_html_ui_placement.h                                              */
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

#include "modules/html_ui/view/html_view.h"

// Task 695: placing a box. A box is laid out at the origin and its parent then moves it (and everything in it) to where it goes, so a box at
// depth D was visited once for each ancestor that placed it. Counts, never times: shift_boxes_total is the boxes visited by those moves.

namespace TestHtmlUIPlacement {

using namespace HtmlUI;

// A column of `p_depth` nested cards, each with a heading row, the next level and a footer row.
static String nested_cards(int p_depth) {
	String s = "<div class='leaf'>end</div>";
	for (int i = 0; i < p_depth; i++) {
		s = "<div class='card'><div class='row'>head</div>" + s + "<div class='row'>foot</div></div>";
	}
	return s;
}

static const char *CARD_CSS = "body { margin: 0; } .card { padding: 4px 6px; margin: 2px; border: 1px solid #888; } .row { height: 10px; margin-bottom: 3px; } .leaf { height: 12px; }";

struct Counts {
	int64_t boxes = 0;
	int64_t calls = 0;
	int64_t visited = 0;
};

static Counts counts_of(HtmlView *p_view) {
	const Dictionary d = p_view->get_update_stats();
	Counts c;
	c.boxes = int64_t(d["boxes"]);
	c.calls = int64_t(d["shift_calls_total"]);
	c.visited = int64_t(d["shift_boxes_total"]);
	return c;
}

static HtmlView *make_view(const String &p_body) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(1200, 800));
	view->add_stylesheet_string(CARD_CSS);
	view->load_html_string("<!DOCTYPE html>" + p_body);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Perf][Counts][Placement] a full layout walks each box once for each ancestor that places it, no more") {
	// The recorded state of task 695 (the measurement that decided to leave the representation alone, webgpu_notes/pending/695.md): a box at
	// depth D is visited by the moves of its ancestors, so the visits are the sum of the box depths. This is the ceiling a change must not
	// raise; a parent-relative representation would bring it down to the box count.
	int64_t visited[2] = { 0, 0 };
	int64_t boxes[2] = { 0, 0 };
	const int depths[2] = { 10, 40 };
	for (int i = 0; i < 2; i++) {
		HtmlView *view = make_view(nested_cards(depths[i]));
		const Counts c = counts_of(view);
		boxes[i] = c.boxes;
		visited[i] = c.visited;
		memdelete(view);
	}
	print_line(vformat("COUNTS placement: 10 levels %d boxes, %d box visits; 40 levels %d boxes, %d box visits", boxes[0], visited[0], boxes[1], visited[1]));
	CHECK_MESSAGE(visited[0] > 0, "no box was moved: the counter is not counting");
	CHECK_MESSAGE(visited[1] <= boxes[1] * (40 + 2), "40 levels visited ", visited[1], " boxes in moves, ", boxes[1], " boxes in the page");
	CHECK_MESSAGE(visited[0] <= boxes[0] * (10 + 2), "10 levels visited ", visited[0], " boxes in moves, ", boxes[0], " boxes in the page");
}

TEST_CASE("[HtmlUI][Perf][Counts][Placement] a panel of rows that moves is walked once, and a box with no children is one visit") {
	String rows;
	for (int i = 0; i < 400; i++) {
		rows += "<div class='card'><div class='row'>a</div><div class='row'>b</div></div>";
	}
	HtmlView *view = make_view("<div id='above' style='height:20px'></div><div id='panel'>" + rows + "</div><div id='lone' class='row'></div>");
	const Counts base = counts_of(view);
	view->get_element_by_id("above")->set_style("height", "30px");
	view->update_now();
	const Counts moved = counts_of(view);
	const int64_t visits = moved.visited - base.visited;
	print_line(vformat("COUNTS placement: panel of 400 rows (%d boxes) moved by %d moves visiting %d boxes", moved.boxes, moved.calls - base.calls, visits));
	CHECK_MESSAGE(visits > 400, "the panel's rows were not moved with it: ", visits, " visits");
	CHECK_MESSAGE(visits <= moved.boxes + 8, "the move visited ", visits, " boxes, in a page of ", moved.boxes);
	CHECK_MESSAGE(moved.calls - base.calls <= 4, "the move took ", moved.calls - base.calls, " walks");
	memdelete(view);
}

} // namespace TestHtmlUIPlacement
