/**************************************************************************/
/*  test_html_ui_bench_700.h                                              */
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

#include "modules/html_ui/tests/test_html_ui_intrinsic_work.h"
#include "modules/html_ui/tests/test_html_ui_min_size_work.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Tasks 700 and 701 (and 707 TXT-3): the time of a view that shrinks to its content with changing counters, of the first layout of a nested
// flex and grid page and of a table page, and of the first display of a view that was asked its minimum size, for the build queue's bench (a
// doctest case that does nothing unless HTML_UI_BENCH_700 is set). It prints one line, BENCH_RESULT {...}, microseconds, the median of several.

namespace TestHtmlUIBench700 {

using namespace HtmlUI;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static String nested_page() {
	String h = "<!DOCTYPE html><div class='o'>";
	for (int i = 0; i < 6; i++) {
		h += "<div class='f'>";
		for (int j = 0; j < 3; j++) {
			h += "<div class='card'><h3>Title of card</h3><div class='gr'><span>first label here</span><span>second</span><span>a third, longer label</span><span>four</span></div>";
			h += "<div class='f2'><p>Some text that wraps when it has to, in a flex item</p><p>and another paragraph beside it</p></div></div>";
		}
		h += "</div>";
	}
	return h + "</div>";
}

static const char *NESTED_CSS = "body{margin:0;font:14px sans-serif}.o{display:inline-block}.f{display:flex;gap:8px}.card{padding:6px;border:1px solid #888}.gr{display:grid;grid-template-columns:auto 1fr}.f2{display:flex}.f2 p{margin:2px}h3{margin:2px}";

static String table_page() {
	String h = "<!DOCTYPE html>";
	for (int t = 0; t < 12; t++) {
		h += "<table class='t'>";
		for (int r = 0; r < 10; r++) {
			h += "<tr>";
			for (int c = 0; c < 6; c++) {
				h += vformat("<td>cell %d %d with some words</td>", r, c);
			}
			h += "</tr>";
		}
		h += "</table>";
	}
	return h;
}

static const char *TABLE_CSS = "body{margin:0;font:14px sans-serif}.t{border-collapse:collapse;margin:4px}.t td{padding:2px 4px;border:1px solid #888}";

TEST_CASE("[HtmlUI][Bench700] the intrinsic widths and the minimum size of tasks 700 and 701") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_700").is_empty()) {
		return;
	}
	double counters = 0.0, nested = 0.0, table = 0.0, first = 0.0;
	{
		// 20 counters in a view that is as big as its minimum size, all changing each frame: one frame and the minimum size that follows.
		HtmlView *view = memnew(HtmlView);
		view->add_stylesheet_string(TestHtmlUIMinSizeWork::COUNTERS_CSS);
		view->load_html_string(TestHtmlUIMinSizeWork::counters_page(20));
		view->set_size(Size2(300, 200));
		view->update_now();
		Size2 min = view->get_combined_minimum_size();
		view->set_size(min);
		view->update_now();
		Vector<double> times;
		for (int f = 0; f < 60; f++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 20; i++) {
				view->get_element_by_id(vformat("n%d", i))->set_text_content(String::num_int64(1000 + f * 37 + i * 11));
			}
			view->update_now();
			const Size2 m = view->get_combined_minimum_size();
			if (m != view->get_size()) {
				view->set_size(m);
				view->update_now();
			}
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (f >= 4) {
				times.push_back(double(t1 - t0));
			}
		}
		counters = median(times);
		memdelete(view);
	}
	{
		Vector<double> times;
		const String page = nested_page();
		for (int rep = 0; rep < 25; rep++) {
			HtmlView *view = TestHtmlUIIntrinsicWork::make_view(NESTED_CSS, page);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			view->update_now();
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
			memdelete(view);
		}
		nested = median(times);
	}
	{
		Vector<double> times;
		const String page = table_page();
		for (int rep = 0; rep < 25; rep++) {
			HtmlView *view = TestHtmlUIIntrinsicWork::make_view(TABLE_CSS, page);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			view->update_now();
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
			memdelete(view);
		}
		table = median(times);
	}
	{
		// The first display of a view that is asked its minimum size before it is laid out, and is then given a size.
		Vector<double> times;
		const String page = nested_page();
		for (int rep = 0; rep < 25; rep++) {
			HtmlView *view = memnew(HtmlView);
			view->add_stylesheet_string(NESTED_CSS);
			view->load_html_string(page);
			view->set_size(Size2(900, 700));
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			(void)view->get_combined_minimum_size();
			view->update_now();
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
			memdelete(view);
		}
		first = median(times);
	}
	print_line(vformat("BENCH_RESULT {\"b700\":{\"counters_us\":%.1f,\"nested_first_us\":%.1f,\"table_us\":%.1f,\"first_display_us\":%.1f}}", counters, nested, table, first));
}

} // namespace TestHtmlUIBench700
