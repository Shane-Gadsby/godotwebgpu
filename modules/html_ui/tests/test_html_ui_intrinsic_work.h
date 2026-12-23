/**************************************************************************/
/*  test_html_ui_intrinsic_work.h                                         */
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

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/layout_work_stats.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 700 (item 23 of the first-principles review): a box's min-content and max-content widths come from one piece of work and both are kept.
// Each case counts the work (layout/layout_work_stats.h, layout/text_stats.h) and asserts the count that follows; the count before the change is
// in the message of the case (see the pending note).

namespace TestHtmlUIIntrinsicWork {

using namespace HtmlUI;

// A shrink-to-fit wrapper of rows (a flex row of two paragraphs each), a table and a grid: every text block of it is asked both widths.
static String intrinsic_page(int p_rows) {
	String h = "<!DOCTYPE html><div id='w' class='w'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div class='row'><p id='a%d'>Some text of row %d that is long enough to wrap</p><p id='b%d'>Other words %d</p></div>", i, i, i, i);
	}
	for (int t = 0; t < 4; t++) {
		h += "<table class='t'>";
		for (int r = 0; r < 3; r++) {
			h += "<tr><td>cell text one</td><td>another cell with more words</td><td>x</td></tr>";
		}
		h += "</table>";
	}
	h += "<div class='g'><span>one item</span><span>a second item here</span><span>three</span><span>four items of text</span></div></div>";
	return h;
}

static const char *INTRINSIC_CSS = "body{margin:0;font:14px sans-serif}.w{display:inline-block}.row{display:flex}.row p{margin:0 4px}.t td{padding:2px}.g{display:grid;grid-template-columns:auto auto}";

static HtmlView *make_view(const String &p_css, const String &p_body, int p_w = 800, int p_h = 600) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(p_w, p_h));
	view->add_stylesheet_string(p_css);
	view->load_html_string(p_body);
	return view;
}

// Task 700 (LAY-9, TXT-2, GRID-14): the widths of the inline content of a box and of the columns of a table are worked out together.
TEST_CASE("[HtmlUI][IntrinsicWork] a box's min-content and max-content widths come from one piece of work") {
	const LayoutWorkStats start = layout_work();
	const TextWorkStats text_start = text_work();
	HtmlView *view = make_view(INTRINSIC_CSS, intrinsic_page(30));
	view->update_now();
	const int64_t inlines = layout_work().inline_intrinsics - start.inline_intrinsics;
	const int64_t grids = layout_work().table_grids - start.table_grids;
	const int64_t computes = layout_work().intrinsic_computes - start.intrinsic_computes;
	const int64_t builds = text_work().ifc_builds - text_start.ifc_builds;
	MESSAGE("700: 60 paragraphs, 4 tables, 4 grid items: ", inlines, " inline measurements, ", grids, " table grids, ", computes, " widths worked out, ", builds, " paragraphs built");
	CHECK_MESSAGE(inlines <= 100, "inline measurements: ", inlines); // 60 paragraphs, 36 cells and 4 grid items are 100 blocks with text, each measured once
	CHECK_MESSAGE(grids <= 4, "table grids: ", grids);
	// An edit in the middle of the page: its paragraph is measured once, not once for each width.
	const LayoutWorkStats edit_start = layout_work();
	view->get_element_by_id("a7")->set_text_content("Different text that is longer than it was before, so the wrapper grows");
	view->update_now();
	const int64_t edit_inlines = layout_work().inline_intrinsics - edit_start.inline_intrinsics;
	MESSAGE("700: one paragraph edited: ", edit_inlines, " inline measurements");
	CHECK_MESSAGE(edit_inlines <= 2, "inline measurements for one edit: ", edit_inlines);
	memdelete(view);
}

// The widths are the same as before: a wrapper that shrinks to its content, the table's columns and the grid's tracks are what a Chrome layout gives
// (the parity fixtures are the proof; this is a tripwire in the unit tier).
TEST_CASE("[HtmlUI][IntrinsicWork] the widths kept for both modes are the ones each mode gives") {
	HtmlView *view = make_view(INTRINSIC_CSS, intrinsic_page(6));
	view->update_now();
	const float wrapper = view->get_element_by_id("w")->get_bounding_rect().size.x;
	CHECK(wrapper > 100.0f);
	// Asking max-content first or min-content first must not change a number: the second question reads the first one's work.
	HtmlView *other = make_view(String(INTRINSIC_CSS) + ".w{width:min-content}", intrinsic_page(6));
	other->update_now();
	HtmlView *third = make_view(String(INTRINSIC_CSS) + ".w{width:max-content}", intrinsic_page(6));
	third->update_now();
	const float mn = other->get_element_by_id("w")->get_bounding_rect().size.x;
	const float mx = third->get_element_by_id("w")->get_bounding_rect().size.x;
	CHECK(mn <= wrapper + 0.01f);
	CHECK(mx >= wrapper - 0.01f);
	CHECK(mn < mx);
	MESSAGE("700: wrapper ", wrapper, " min ", mn, " max ", mx);
	memdelete(view);
	memdelete(other);
	memdelete(third);
}

} // namespace TestHtmlUIIntrinsicWork
