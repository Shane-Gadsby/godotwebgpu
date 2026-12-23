/**************************************************************************/
/*  test_html_ui_min_size_work.h                                          */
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

// Tasks 701 and 707 (TXT-3), item 24 of the first-principles review: a view's minimum size does not cost a second layout and a second box
// tree when the layout it just made answers it, and the first display does not lay the page out at the view's size to find the width. Each case
// counts the work (layout/layout_work_stats.h, layout/text_stats.h) and asserts the count that follows; the count before the change is in the
// message of the case (see the pending note).

namespace TestHtmlUIMinSizeWork {

using namespace HtmlUI;

// A panel that shrinks to its content with p_counters changing counters in it: the view is as big as its minimum size, as a container that sizes
// to it makes it.
static String counters_page(int p_counters) {
	String h = "<!DOCTYPE html><div id='p' class='p'>";
	for (int i = 0; i < p_counters; i++) {
		h += vformat("<div class='c'><span class='l'>counter %d</span><span class='n' id='n%d'>0</span></div>", i, i);
	}
	return h + "</div>";
}

// The counters are 40 px wide boxes: the panel is a whole number of pixels wide, as a HUD of fixed columns is, and the view that is as wide as its minimum size is
// laid out at exactly that width. COUNTERS_FRACTIONAL_CSS gives them the width of their text, which is not.
static const char *COUNTERS_CSS = "body{margin:0;font:14px sans-serif}.p{display:inline-block;padding:4px}.c{display:flex;gap:6px}.l{width:80px}.n{width:40px;text-align:right}";
static const char *COUNTERS_FRACTIONAL_CSS = "body{margin:0;font:14px sans-serif}.p{display:inline-block;padding:4px}.c{display:flex;gap:6px}.l{width:80px}.n{min-width:30px;text-align:right}";

struct CounterRun {
	int64_t min_size_layouts = 0;
	int64_t trees = 0;
	int64_t answers = 0;
	int64_t builds = 0;
	int64_t full_layouts = 0;
	int64_t incremental_layouts = 0;
	int64_t computes = 0;
	int64_t frames = 0;
	int64_t mismatches = 0;
	Size2 last_min;
};

static CounterRun run_counters(int p_counters, int p_frames, const char *p_css = COUNTERS_CSS, bool p_check = false) {
	HtmlView *view = memnew(HtmlView);
	view->add_stylesheet_string(p_css);
	view->load_html_string(counters_page(p_counters));
	view->set_size(Size2(300, 200));
	view->update_now();
	Size2 min = view->get_combined_minimum_size();
	view->set_size(min); // what a container that sizes the view to its content does
	view->update_now();
	min = view->get_combined_minimum_size();
	view->set_size(min);
	view->update_now();
	CounterRun run;
	const LayoutWorkStats start = layout_work();
	const TextWorkStats text_start = text_work();
	for (int f = 0; f < p_frames; f++) {
		for (int i = 0; i < p_counters; i++) {
			view->get_element_by_id(vformat("n%d", i))->set_text_content(String::num_int64(1000 + f * 37 + i * 11));
		}
		view->update_now();
		const Size2 m = view->get_combined_minimum_size();
		if (p_check) {
			// The minimum from the layout just made is the one a scratch layout gives (this makes scratch layouts: the counters of a checked run mean nothing).
			const Size2 had = view->get_measured_min_size();
			run.mismatches += had != view->measure_min_size_for_test() ? 1 : 0;
		}
		if (m != view->get_size()) {
			view->set_size(m);
			view->update_now();
		}
		run.frames++;
	}
	run.min_size_layouts = layout_work().min_size_layouts - start.min_size_layouts;
	run.trees = layout_work().min_size_trees - start.min_size_trees;
	run.answers = layout_work().min_size_answers - start.min_size_answers;
	run.full_layouts = layout_work().full_layouts - start.full_layouts;
	run.incremental_layouts = layout_work().incremental_layouts - start.incremental_layouts;
	run.computes = layout_work().intrinsic_computes - start.intrinsic_computes;
	run.builds = text_work().ifc_builds - text_start.ifc_builds;
	run.last_min = view->get_measured_min_size();
	memdelete(view);
	return run;
}

TEST_CASE("[HtmlUI][MinSizeWork] a view that shrinks to its content with 20 changing counters measures its minimum size from its own layout") {
	const CounterRun run = run_counters(20, 12);
	MESSAGE("701: 20 counters, 12 frames: ", run.min_size_layouts, " scratch layouts, ", run.trees, " scratch trees made, ", run.answers, " answered without a layout, ",
			run.full_layouts, " full and ", run.incremental_layouts, " incremental layouts in all, ", run.computes, " widths worked out, ", run.builds, " paragraphs built (", double(run.builds) / double(run.frames), " a frame), minimum ", run.last_min);
	CHECK_MESSAGE(run.min_size_layouts == 0, "scratch layouts: ", run.min_size_layouts);
	CHECK_MESSAGE(run.trees == 0, "scratch trees made after the start: ", run.trees);
	CHECK(run_counters(20, 12, COUNTERS_CSS, true).mismatches == 0);
	CHECK(run.last_min.x > 100.0f);
}

// A panel as wide as its text is a fraction of a pixel wider than its minimum width says: the view's layout is at another width than the scratch one,
// so the scratch layout stays, and the numbers are the same as they were.
TEST_CASE("[HtmlUI][MinSizeWork] a minimum width that is not a whole number of pixels still takes the scratch layout") {
	const CounterRun run = run_counters(20, 12, COUNTERS_FRACTIONAL_CSS);
	MESSAGE("701: 20 counters of the width of their text, 12 frames: ", run.min_size_layouts, " scratch layouts, ", run.computes, " widths worked out, ", run.builds, " paragraphs built (", double(run.builds) / double(run.frames), " a frame), minimum ", run.last_min);
	CHECK(run_counters(20, 12, COUNTERS_FRACTIONAL_CSS, true).mismatches == 0);
	CHECK(run.last_min.x > 100.0f);
}

// A page that reads the height of its containing block (a percentage height down from the root) is measured as it was: in a scratch layout, 0 px tall.
TEST_CASE("[HtmlUI][MinSizeWork] a page that reads the height of the view keeps the scratch layout and its numbers") {
	const String css = String(COUNTERS_CSS) + "html,body{height:100%}.p{height:50%}";
	const CounterRun run = run_counters(20, 6, css.utf8().get_data());
	MESSAGE("701: 20 counters in a page of percentage heights, 6 frames: ", run.min_size_layouts, " scratch layouts, minimum ", run.last_min);
	CHECK(run_counters(20, 6, css.utf8().get_data(), true).mismatches == 0);
	CHECK(run.min_size_layouts > 0);
}

TEST_CASE("[HtmlUI][MinSizeWork] the first display of a view that was asked its minimum size measures its width from the boxes, not from a layout") {
	HtmlView *view = memnew(HtmlView);
	view->add_stylesheet_string(COUNTERS_CSS);
	view->load_html_string(counters_page(20));
	const LayoutWorkStats start = layout_work();
	const Size2 min = view->get_combined_minimum_size(); // before any update: the minimum is measured in the scratch tree
	view->set_size(Size2(400, 300));
	view->update_now();
	const int64_t full = layout_work().full_layouts - start.full_layouts;
	const int64_t incremental = layout_work().incremental_layouts - start.incremental_layouts;
	MESSAGE("701: first display: ", full, " full layouts, ", incremental, " incremental, ", layout_work().min_size_layouts - start.min_size_layouts, " scratch layouts, minimum ", min, " then ", view->get_measured_min_size());
	CHECK_MESSAGE(full <= 3, "full layouts for the first display: ", full); // four before: at the view's size and at the minimum width, in the scratch tree, and the same two again
	CHECK_MESSAGE(layout_work().measured_without_layout - start.measured_without_layout == 1, "pages measured from their boxes: ", layout_work().measured_without_layout - start.measured_without_layout);
	CHECK(view->get_measured_min_size() == min);
	CHECK(min.x > 100.0f);
	memdelete(view);
}

} // namespace TestHtmlUIMinSizeWork
