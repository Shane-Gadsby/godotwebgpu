/**************************************************************************/
/*  test_html_ui_bench_687_703.h                                          */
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

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_anchor_reposition.h"
#include "modules/html_ui/tests/test_html_ui_resize_counters.h"

// Tasks 687 and 703: the time of a resize and of a scroll that moves one anchor, for the build queue's bench (a doctest case that does
// nothing unless HTML_UI_BENCH_687 is set to "new" or "old"; "old" turns every rule of the two tasks off in the same binary, so the two
// variants differ in nothing else). It prints one line, BENCH687 {...}: microseconds for the whole sequence, the median of the rounds.

namespace TestHtmlUIBench687703 {

using namespace HtmlUI;
using TestHtmlUIResizeCounters::Old;

static double median_of(Vector<double> &p_values) {
	p_values.sort();
	return p_values.is_empty() ? 0.0 : p_values[p_values.size() / 2];
}

// `p_steps` resizes, from `p_from` by `p_by` each, and back the next round: the median of the time of one sequence.
static double time_resizes(const String &p_css, const String &p_body, const Old &p_old, bool p_width, float p_from, float p_by, int p_rounds) {
	HtmlView *view = TestHtmlUIResizeCounters::make_toggled(p_css, p_body, p_width ? Size2(p_from, 600) : Size2(800, p_from), p_old);
	Vector<double> times;
	for (int round = 0; round < p_rounds + 2; round++) {
		const float dir = (round % 2 == 0) ? 1.0f : -1.0f;
		const float start = (round % 2 == 0) ? p_from : p_from + p_by * 20.0f;
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 1; i <= 20; i++) {
			const float v = start + dir * p_by * i;
			view->set_size(p_width ? Size2(v, 600) : Size2(800, v));
			view->update_now();
		}
		if (round >= 2) {
			times.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
	}
	memdelete(view);
	return median_of(times);
}

static double time_anchors(bool p_reuse, int p_rounds) {
	HtmlView *view = TestHtmlUIAnchorReposition::make_view(TestHtmlUIAnchorReposition::tooltip_page(50), p_reuse);
	Ref<HtmlElement> sc = view->get_element_by_id("sc");
	Vector<double> times;
	for (int round = 0; round < p_rounds + 2; round++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 40; i++) {
			sc->scroll_to(Vector2(0, (i % 2 == 0) ? 85 + (i % 7) : 5 + (i % 5)));
			view->update_now();
		}
		if (round >= 2) {
			times.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
	}
	memdelete(view);
	return median_of(times);
}

TEST_CASE("[HtmlUI][Bench687703] a resize of a page of 2,000 elements, a media query that flips, and fifty anchored tooltips with one anchor scrolling") {
	const String mode = OS::get_singleton()->get_environment("HTML_UI_BENCH_687");
	if (mode.is_empty()) {
		return;
	}
	const bool old = mode == "old";
	const Old o = { !old, !old, !old };
	const int rounds = 15;
	const int cards = 500;
	const double resize_vw = time_resizes(".vw{width:50vw;height:20px}", TestHtmlUIResizeCounters::card_html(cards, "<div class='vw'></div>"), o, true, 800, -7, rounds);
	const double resize_plain = time_resizes("", TestHtmlUIResizeCounters::card_html(cards), o, true, 800, -7, rounds);
	const double height_plain = time_resizes("", TestHtmlUIResizeCounters::card_html(cards), o, false, 600, -5, rounds);
	const double media_flip = time_resizes("@media (min-width: 700px){.card b{color:#f00}}", TestHtmlUIResizeCounters::card_html(cards), o, true, 800, -7, rounds);
	const double anchors = time_anchors(!old, rounds);
	print_line(vformat("BENCH687 {\"resize_vw\":{\"p50\":%d},\"resize_plain\":{\"p50\":%d},\"height_plain\":{\"p50\":%d},\"media_flip\":{\"p50\":%d},\"anchors_50\":{\"p50\":%d}}", (int64_t)resize_vw, (int64_t)resize_plain, (int64_t)height_plain, (int64_t)media_flip, (int64_t)anchors));
	CHECK(resize_vw >= 0);
}

} // namespace TestHtmlUIBench687703
