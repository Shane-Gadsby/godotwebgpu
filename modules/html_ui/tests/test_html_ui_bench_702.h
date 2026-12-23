/**************************************************************************/
/*  test_html_ui_bench_702.h                                              */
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
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_grid_work.h"
#include "modules/html_ui/tests/test_html_ui_table_grid_work.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Tasks 702 and 704: the time of the first layout and of one edit of a table of 30 rows of 20 cells (automatic and fixed), of a grid of 200 items
// in fixed tracks, and of a three-column article, for the build queue's bench (a doctest case that does nothing unless HTML_UI_BENCH_702 is set).
// It prints one line, BENCH_RESULT {...}, microseconds, the median of several.

namespace TestHtmlUIBench702 {

using namespace HtmlUI;
namespace W = TestHtmlUITableGridWork;
namespace G = TestHtmlUIGridWork;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// The first layout of a page, the median of p_reps views (the first is thrown away).
static double first_layout(const char *p_css, const String &p_page, int p_reps) {
	Vector<double> times;
	for (int rep = 0; rep < p_reps; rep++) {
		HtmlView *view = W::make_view(p_css, p_page);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (rep > 0) {
			times.push_back(double(t1 - t0));
		}
		memdelete(view);
	}
	return median(times);
}

// One edit of one element and the layout that follows, the median over p_edits edits of one view.
static double edit_layout(const char *p_css, const String &p_page, const String &p_id, const String &p_a, const String &p_b, int p_edits) {
	HtmlView *view = W::make_view(p_css, p_page);
	view->update_now();
	Vector<double> times;
	for (int i = 0; i < p_edits; i++) {
		Ref<HtmlElement> el = view->get_element_by_id(p_id);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		el->set_text_content(i % 2 == 0 ? p_a : p_b);
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (i >= 4) {
			times.push_back(double(t1 - t0));
		}
	}
	memdelete(view);
	return median(times);
}

TEST_CASE("[HtmlUI][Bench702] tables, grids and columns of tasks 702 and 704") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_702").is_empty()) {
		return;
	}
	const String table = W::table_page(30, 20, false);
	const String fixed = W::table_page(30, 20, true);
	const double table_first = first_layout(W::TABLE_CSS, table, 25);
	const double fixed_first = first_layout(W::TABLE_CSS, fixed, 25);
	const double table_edit = edit_layout(W::TABLE_CSS, table, "d12_7", "a\nb\nc\nd", "r12 c7", 60);
	const String grid = G::grid_page(200);
	const double grid_first = first_layout(G::GRID_FIXED_CSS, grid, 25);
	const double grid_edit = edit_layout(G::GRID_FIXED_CSS, grid, "i77", "Another longer item", "Item 77", 60);
	const String article = G::article_page(100);
	const char *article_css = "body{margin:0;font:14px sans-serif}.a{column-count:3;column-gap:20px;width:600px}p{margin:0 0 6px}";
	const double article_first = first_layout(article_css, article, 25);
	const double article_edit = edit_layout(article_css, article, "p40", "A shorter paragraph.", "Paragraph 40 of the article, with enough words in it to take several lines of a narrow column when it is laid out in three of them side by side.", 60);
	print_line(vformat("BENCH_RESULT {\"b702\":{\"table_first_us\":%.1f,\"fixed_first_us\":%.1f,\"table_edit_us\":%.1f,\"grid_first_us\":%.1f,\"grid_edit_us\":%.1f,\"article_first_us\":%.1f,\"article_edit_us\":%.1f}}", table_first, fixed_first, table_edit, grid_first, grid_edit, article_first, article_edit));
}

} // namespace TestHtmlUIBench702
