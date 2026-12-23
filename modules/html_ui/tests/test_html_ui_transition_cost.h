/**************************************************************************/
/*  test_html_ui_transition_cost.h                                        */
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
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_transition.h"

// Task 723 (item 46 of the first-principles review): what a view transition costs the page, by counters.
//  - The user agent sheet of the pseudo-elements is handed to the style engine without a rebuild of the view's sheets: no element restyled
//    for it, no sheet collected again (old: two whole-page restyles and two sheet rebuilds per transition).
//  - While a transition runs and the page changes, a snapshot is brought up to date in place: its viewport, canvas and painter stay (old: all
//    three made again for each named element at every display list change). What is kept equals what is made in one go.

namespace TestHtmlUITransitionCost {

using namespace HtmlUI;

struct Mover : public Object {
	HtmlView *view = nullptr;
	bool moved = false;
	void run() {
		moved = !moved;
		view->get_element_by_id("a")->set_attribute("style", moved ? "view-transition-name:card;position:absolute;background:#f00;left:210px;top:120px;width:200px;height:100px" : "view-transition-name:card;position:absolute;background:#f00;left:10px;top:20px;width:100px;height:50px");
	}
};

static String page(int p_boxes, const String &p_extra_css = String(), const String &p_card_style = "left:10px;top:20px;width:100px;height:50px") {
	String html = "<style>html,body{margin:0} .b{width:10px;height:10px;float:left;background:#9ac} " + p_extra_css + "</style><body>";
	for (int i = 0; i < p_boxes; i++) {
		html += "<div class=b></div>";
	}
	return html + "<div id='a' style='view-transition-name:card;position:absolute;background:#f00;" + p_card_style + "'></div><div id='pulse' class='b'></div></body>";
}

static HtmlView *make(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

struct Counts {
	int64_t restyled = 0;
	int64_t sheets = 0;
	int64_t full_layouts = 0;
	int64_t blocks = 0;
	uint32_t made = 0;
	uint32_t updated = 0;
	uint32_t redrawn = 0;
	uint32_t sheets_made = 0;
	static Counts of(HtmlView *p_view) {
		const Dictionary d = p_view->get_update_stats();
		Counts c;
		c.restyled = int64_t(d["restyled_elements_total"]);
		c.sheets = int64_t(d["sheet_rebuilds"]);
		c.full_layouts = int64_t(d["full_layouts"]);
		c.blocks = int64_t(d["blocks_laid_out_total"]);
		const ViewTransitions::Stats &s = p_view->view_transitions_for_test().get_stats();
		c.made = s.snapshots_made;
		c.updated = s.snapshots_updated;
		c.redrawn = s.snapshots_redrawn;
		c.sheets_made = s.sheets_made;
		return c;
	}
};

// Starts a transition and runs frames until it is over.
static int run_transition(HtmlView *p_view, Mover &p_mover, double p_step = 0.05) {
	Ref<HtmlViewTransition> t = p_view->start_view_transition(callable_mp(&p_mover, &Mover::run));
	int frames = 0;
	while (!t->is_finished() && frames < 400) {
		p_view->process_frame_for_test(p_step);
		frames++;
	}
	CHECK(t->is_finished());
	CHECK_FALSE(t->is_skipped());
	return frames;
}

TEST_CASE("[HtmlUI][ViewTransition][TransitionCost] a transition restyles no page and rebuilds no sheet for its own rules") {
	HtmlView *view = make(page(300));
	view->set_manual_clock(true);
	Mover mover;
	mover.view = view;
	for (int round = 0; round < 3; round++) {
		const Counts before = Counts::of(view);
		run_transition(view, mover);
		const Counts after = Counts::of(view);
		const int64_t restyled = after.restyled - before.restyled;
		const int64_t sheets = after.sheets - before.sheets;
		const int64_t full = after.full_layouts - before.full_layouts;
		MESSAGE("round ", round, ": restyled ", restyled, ", sheet rebuilds ", sheets, ", full layouts ", full, ", blocks ", after.blocks - before.blocks);
		// 300 boxes and a few more: the old transition restyled every element twice (600+) and rebuilt the sheets twice.
		CHECK_MESSAGE(sheets == 0, "round ", round, ": ", sheets, " sheet rebuilds (old 2)");
		CHECK_MESSAGE(restyled < 60, "round ", round, ": ", restyled, " elements restyled (old over 600)");
		// The overlay is added to and taken from the document element, which the layout engine lays out in full (no box above it to confine
		// the change to): one at each end, as before. What went is the layout the sheet rebuilds forced on top of them.
		CHECK_MESSAGE(full <= 2, "round ", round, ": ", full, " full layouts (old 2)");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition][TransitionCost] the pseudo-elements still move from where the old element was, on the first page and on one loaded after") {
	HtmlView *view = make(page(20, "::view-transition-group(card) { animation-duration: 1s; animation-timing-function: linear }"));
	view->set_manual_clock(true);
	Mover mover;
	mover.view = view;
	for (int page_number = 0; page_number < 2; page_number++) {
		if (page_number == 1) {
			view->load_html_string(page(30, "::view-transition-group(card) { animation-duration: 1s; animation-timing-function: linear }"));
			view->update_now();
			mover.moved = false;
		}
		const int64_t rebuilds = int64_t(view->get_update_stats()["sheet_rebuilds"]);
		Ref<HtmlViewTransition> t = view->start_view_transition(callable_mp(&mover, &Mover::run));
		view->process_frame_for_test(0.0);
		CHECK(view->query_selector("::view-transition-group(card)")->get_computed_style("left") == "10px"); // where it was
		view->process_frame_for_test(0.5);
		const float left = view->query_selector("::view-transition-group(card)")->get_computed_style("left").trim_suffix("px").to_float();
		CHECK_MESSAGE(left > 100.0f, "page ", page_number, ": left ", left);
		CHECK(left < 150.0f); // half way from 10 to 210, linear
		CHECK(int64_t(view->get_update_stats()["sheet_rebuilds"]) == rebuilds);
		t->skip_transition();
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition][TransitionCost] a live snapshot is brought up to date in place, and what is kept equals what is made at once") {
	// The card grows for a second after the change and a box of the page changes colour all the while: the display list changes at every frame,
	// for the page without its named element (the root's new image) and for the card (its own).
	const String css = "@keyframes grow { from { width: 100px } to { width: 300px } } @keyframes pulse { from { background: #f00 } to { background: #00f } }"
					   "#pulse { animation: pulse 1s linear forwards } "
					   "::view-transition-group(card), ::view-transition-group(root) { animation-duration: 1s; animation-timing-function: linear }"
					   "::view-transition-old(card), ::view-transition-new(card), ::view-transition-old(root), ::view-transition-new(root) { animation-duration: 1s }";
	ViewTransitions::record_digests_for_test = true;
	HtmlView *view = make(page(50, css));
	view->set_manual_clock(true);
	struct Grower : public Object {
		HtmlView *view = nullptr;
		void run() { view->get_element_by_id("a")->set_attribute("style", "view-transition-name:card;position:absolute;background:#f00;left:10px;top:20px;width:100px;height:50px;animation:grow 1s linear forwards"); }
	} grower;
	grower.view = view;
	const Counts before = Counts::of(view);
	Ref<HtmlViewTransition> t = view->start_view_transition(callable_mp(&grower, &Grower::run));
	view->process_frame_for_test(0.0);
	const Counts begun = Counts::of(view);
	int compared = 0;
	for (int i = 0; i < 8; i++) {
		view->process_frame_for_test(0.1);
		for (int entry = 0; entry < 2; entry++) {
			uint64_t kept = 0, fresh = 0;
			if (view->view_transitions_for_test().snapshot_digests_for_test(*view, entry, true, kept, fresh)) {
				CHECK_MESSAGE(kept == fresh, "frame ", i, " entry ", entry, ": the snapshot kept in place differs from one made at once");
				compared++;
			}
		}
	}
	const Counts after = Counts::of(view);
	t->skip_transition();
	ViewTransitions::record_digests_for_test = false;
	MESSAGE("made at the start ", begun.made - before.made, ", made while it ran ", after.made - begun.made, ", updated ", after.updated - begun.updated, ", redrawn ", after.redrawn - begun.redrawn, ", compared ", compared);
	CHECK(compared >= 8);
	CHECK_MESSAGE(after.made == begun.made, (after.made - begun.made), " snapshots made while the transition ran (old: two for each display list change)");
	CHECK(after.updated - begun.updated >= 8);
	CHECK(after.redrawn - begun.redrawn >= 8); // the picture did change
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition][TransitionCost] a snapshot whose picture did not change does not draw again") {
	// Only a box outside the card changes: the card's new image is the same each frame.
	const String css = "@keyframes pulse { from { background: #f00 } to { background: #00f } } #pulse { animation: pulse 1s linear forwards } "
					   "::view-transition-group(card), ::view-transition-group(root) { animation-duration: 1s } ::view-transition-old(card), ::view-transition-new(card), ::view-transition-old(root), ::view-transition-new(root) { animation-duration: 1s }";
	HtmlView *view = make(page(10, css));
	view->set_manual_clock(true);
	Mover mover;
	mover.view = view;
	Ref<HtmlViewTransition> t = view->start_view_transition(callable_mp(&mover, &Mover::run));
	view->process_frame_for_test(0.0);
	const Counts begun = Counts::of(view);
	for (int i = 0; i < 6; i++) {
		view->process_frame_for_test(0.1);
	}
	const Counts after = Counts::of(view);
	MESSAGE("updated ", after.updated - begun.updated, ", redrawn ", after.redrawn - begun.redrawn);
	// root's image and the card's, per refresh: the card's is not drawn again.
	CHECK(after.updated - begun.updated > after.redrawn - begun.redrawn);
	CHECK(after.made == begun.made);
	t->skip_transition();
	memdelete(view);
}

// The timing job of task 723 (bq, machine media). Set HTMLUI_BENCH=1 to run it for real: it prints `BENCH723 {...}`, microseconds, the median of
// the rounds. transition_2000: the whole of one page transition (the frame it starts in, the frames it runs, the frame it ends in) on a page
// of 2,000 boxes. transition_live_2000: the same while the page changes at each frame (a box animates, the card grows).
static double median_of(Vector<double> &p_values) {
	p_values.sort();
	return p_values.is_empty() ? 0.0 : p_values[p_values.size() / 2];
}

static double time_transitions(const String &p_html, int p_rounds) {
	HtmlView *view = make(p_html);
	view->set_manual_clock(true);
	Mover mover;
	mover.view = view;
	Vector<double> times;
	for (int i = 0; i < p_rounds + 2; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		run_transition(view, mover, 0.03);
		if (i >= 2) {
			times.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
	}
	memdelete(view);
	return median_of(times);
}

TEST_CASE("[HtmlUI][ViewTransition][TransitionBench] benchmark: a page transition (task 723)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const int rounds = real ? 25 : 1;
	const int boxes = real ? 2000 : 40;
	const double still = time_transitions(page(boxes), rounds);
	const String live_css = "@keyframes pulse { from { background: #f00 } to { background: #00f } } #pulse { animation: pulse 100s linear forwards }";
	const double live = time_transitions(page(boxes, live_css), rounds);
	if (real) {
		print_line(vformat("BENCH723 {\"transition_2000\":{\"p50\":%d},\"transition_live_2000\":{\"p50\":%d}}", (int64_t)still, (int64_t)live));
	}
	CHECK(still >= 0);
}

} // namespace TestHtmlUITransitionCost
