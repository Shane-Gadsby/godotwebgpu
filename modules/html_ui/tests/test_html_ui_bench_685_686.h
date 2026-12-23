/**************************************************************************/
/*  test_html_ui_bench_685_686.h                                          */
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

#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_event_cost.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// Tasks 685 and 686: the time of what they are about, for the build queue's bench (a doctest case that does nothing unless
// HTML_UI_BENCH_685_686 is set). It prints one line, BENCH_RESULT {...}, microseconds a repetition (the median of several). Public API
// only, so the same file builds on the tree before the change.

namespace TestHtmlUIBench685686 {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static String rows_page(int p_rows) {
	String h = "<div id='w' class='wrap'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div id='r%d' class='row'><span>%d</span></div>", i, i);
	}
	return h + "</div>";
}

TEST_CASE("[HtmlUI][Bench685686] declared transitions at rest, one animation per frame, 50 colour transitions per frame") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_685_686").is_empty()) {
		return;
	}
	double declared_change = 0.0, plain_change = 0.0, anim_frame = 0.0, colour_frame = 0.0, settled_frame = 0.0;
	const String declared_css = ".row { height: 10px; background-color: #123456; transition: background-color 0.15s ease, transform 0.2s } .wrap.on .row { color: #ff0000 }";
	const String plain_css = ".row { height: 10px; background-color: #123456 } .wrap.on .row { color: #ff0000 }";
	for (int k = 0; k < 2; k++) {
		// 2,000 elements (1,000 rows of two), a class change of the wrapper that changes what no transition names.
		Page p(rows_page(1000), k == 0 ? declared_css : plain_css);
		Vector<double> times;
		for (int rep = 0; rep < 31; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			p.set_attr("w", "class", rep % 2 == 0 ? "wrap on" : "wrap");
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
		}
		(k == 0 ? declared_change : plain_change) = median(times);
	}
	{
		// One element moving and fading on a page of 2,000: a frame of the view (style, layout, display list, painter without a GPU).
		String h = "<style>body{margin:0} .row{height:10px;width:100px} #m{width:50px;height:50px;background:#369;animation:mv 2s linear infinite} @keyframes mv{from{opacity:.2;transform:translateX(0px)}to{opacity:1;transform:translateX(200px)}}</style><div id='m'></div>";
		for (int i = 0; i < 1000; i++) {
			h += vformat("<div class='row'><span>%d</span></div>", i);
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h);
		for (int i = 0; i < 10; i++) {
			view->process_frame_for_test(0.016);
		}
		Vector<double> times;
		for (int rep = 0; rep < 21; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 30; i++) {
				view->process_frame_for_test(0.016);
			}
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0) / 30.0);
			}
		}
		anim_frame = median(times);
		memdelete(view);
	}
	{
		// The same page where 40 rows have ended an animation that holds its last frame, and one element still moves.
		String h = "<style>body{margin:0} .row{height:10px;width:100px} .d{animation:f 0.2s linear forwards} #m{width:50px;height:50px;background:#369;animation:mv 2s linear infinite} @keyframes mv{from{opacity:.2;transform:translateX(0px)}to{opacity:1;transform:translateX(200px)}} @keyframes f{from{opacity:.3}to{opacity:.8}}</style><div id='m'></div>";
		for (int i = 0; i < 1000; i++) {
			h += vformat("<div class='row%s'><span>%d</span></div>", i < 400 ? " d" : "", i);
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h);
		for (int i = 0; i < 40; i++) {
			view->process_frame_for_test(0.016);
		}
		Vector<double> times;
		for (int rep = 0; rep < 21; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 30; i++) {
				view->process_frame_for_test(0.016);
			}
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0) / 30.0);
			}
		}
		settled_frame = median(times);
		memdelete(view);
	}
	{
		// 50 elements whose background colour transitions at once, a long transition, so every frame ticks 50.
		String h = "<style>body{margin:0} .c{height:10px;width:100px;background:#102030;transition:background-color 100s linear} .c.on{background:#a0c0e0}</style>";
		for (int i = 0; i < 50; i++) {
			h += vformat("<div class='c' id='c%d'>%d</div>", i, i);
		}
		for (int i = 0; i < 1950; i++) {
			h += "<span>x</span>";
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h);
		for (int i = 0; i < 50; i++) {
			view->get_element_by_id(vformat("c%d", i))->set_attribute("class", "c on");
		}
		for (int i = 0; i < 10; i++) {
			view->process_frame_for_test(0.016);
		}
		Vector<double> times;
		for (int rep = 0; rep < 21; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 30; i++) {
				view->process_frame_for_test(0.016);
			}
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0) / 30.0);
			}
		}
		colour_frame = median(times);
		memdelete(view);
	}
	print_line(vformat("BENCH_RESULT {\"b685\":{\"declared_change_us\":%.1f,\"plain_change_us\":%.1f},\"b686\":{\"anim_frame_us\":%.1f,\"settled_frame_us\":%.1f,\"colour_frame_us\":%.1f}}", declared_change, plain_change, anim_frame, settled_frame, colour_frame));
}

} // namespace TestHtmlUIBench685686
