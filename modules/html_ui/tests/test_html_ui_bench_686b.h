/**************************************************************************/
/*  test_html_ui_bench_686b.h                                             */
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
#include "modules/html_ui/view/html_view.h"

// Task 686, the second round (VAL-4, VAL-9, VIEW-21): the time of a frame with 100 animated shader uniforms, 100 animated transform and
// shadow lists, and 200 scroll-driven animations, for the build queue's bench (a doctest case that does nothing unless
// HTML_UI_BENCH_686B is set). It prints one line, BENCH_RESULT {...}, microseconds a frame (the median of several runs of 30 frames).
// Public API only, so the same file builds on the tree before the change.

namespace TestHtmlUIBench686b {

using namespace HtmlUI;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static double frame_us(HtmlView *p_view, const bool p_scroll) {
	Vector<double> times;
	float y = 0.0f;
	for (int rep = 0; rep < 21; rep++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 30; i++) {
			if (p_scroll) {
				y += 3.0f;
				p_view->scroll_to(Vector2(0, Math::fmod(y, 4000.0f)), HtmlView::SCROLL_BEHAVIOR_INSTANT);
			}
			p_view->process_frame_for_test(0.016);
		}
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (rep > 0) {
			times.push_back(double(t1 - t0) / 30.0);
		}
	}
	return median(times);
}

static String filler(int p_count) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='row'><span>%d</span></div>", i);
	}
	return h;
}

TEST_CASE("[HtmlUI][Bench686b] 100 animated uniforms, 100 animated transform and shadow lists, 200 scroll-driven animations") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_686B").is_empty()) {
		return;
	}
	double uniform_us = 0.0, list_us = 0.0, scroll_us = 0.0;
	{
		// 100 leaf elements, each with a --shader-* uniform and a number that no shader reads, animating, on a page of 2,000 elements.
		String h = "<style>body{margin:0} .row{height:10px;width:100px} .g{width:20px;height:10px;animation:u 2s linear infinite} @keyframes u{from{--shader-progress:0;--shader-tint:#ff0000}to{--shader-progress:1;--shader-tint:#0000ff}}</style>";
		for (int i = 0; i < 100; i++) {
			h += "<div class='g'></div>";
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h + filler(950));
		for (int i = 0; i < 10; i++) {
			view->process_frame_for_test(0.016);
		}
		uniform_us = frame_us(view, false);
		memdelete(view);
	}
	{
		// 100 elements whose transform (two functions), filter, box-shadow and text-shadow lists animate.
		String h = "<style>body{margin:0} .row{height:10px;width:100px} .t{width:20px;height:10px;animation:l 2s ease-in-out infinite alternate} @keyframes l{from{transform:translate(0px,0px) scale(1);filter:blur(0px) brightness(1);box-shadow:0 0 0 0 #000;text-shadow:1px 1px 2px #f00}to{transform:translate(40px,10px) scale(1.5);filter:blur(4px) brightness(.5);box-shadow:2px 3px 4px 1px #369,5px 5px 0 #f00;text-shadow:3px 3px 4px #0f0}}</style>";
		for (int i = 0; i < 100; i++) {
			h += "<div class='t'>x</div>";
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h + filler(950));
		for (int i = 0; i < 10; i++) {
			view->process_frame_for_test(0.016);
		}
		list_us = frame_us(view, false);
		memdelete(view);
	}
	{
		// 200 rows in a page that scrolls, each with a view() timeline animation; the page scrolls every frame.
		String h = "<style>body{margin:0} .s{height:20px;width:100px;opacity:.2;animation:r linear both;animation-timeline:view()} @keyframes r{from{opacity:.2}to{opacity:1}}</style>";
		for (int i = 0; i < 200; i++) {
			h += vformat("<div class='s'>%d</div>", i);
		}
		HtmlView *view = TestHtmlUIEventCost::make_view(h);
		for (int i = 0; i < 10; i++) {
			view->process_frame_for_test(0.016);
		}
		scroll_us = frame_us(view, true);
		memdelete(view);
	}
	print_line(vformat("BENCH_RESULT {\"b686b\":{\"uniform_frame_us\":%.1f,\"list_frame_us\":%.1f,\"scroll_frame_us\":%.1f}}", uniform_us, list_us, scroll_us));
}

} // namespace TestHtmlUIBench686b
