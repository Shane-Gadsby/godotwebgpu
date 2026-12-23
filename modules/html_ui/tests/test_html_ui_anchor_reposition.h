/**************************************************************************/
/*  test_html_ui_anchor_reposition.h                                      */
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

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 703: an anchored box is placed again only when something its last placement read has moved. A page of fifty tooltips, each against
// an anchor of its own, with one anchor in a list that scrolls: a scroll of the list places one tooltip, not fifty, and a tooltip that
// picks a try-fallback does not leave a style behind for every placement. Counts, never times; every result is also held against a view
// that places every box in full (LayoutTree::anchor_reuse_enabled = false, which is also how the old counts are measured).

namespace TestHtmlUIAnchorReposition {

using namespace HtmlUI;

static const int TIPS = 50;

static String tooltip_page(int p_tips) {
	String h = "<style>body{margin:0;height:1500px} .a{position:absolute;width:40px;height:20px;background:#468}"
			   " .t{position:absolute;inset:auto;margin:0;width:50px;height:30px;position-area:top;position-try-fallbacks:flip-block;background:#a44}"
			   " #sc{position:absolute;left:600px;top:100px;width:150px;height:200px;overflow:auto} #sc .a{position:relative;left:10px;top:0} .pad{height:2000px}</style>";
	// Anchor 0 is inside the list that scrolls; the rest are in the page.
	h += "<div id='sc'><div class='a' id='a0' style='anchor-name:--a0'></div><div class='pad'></div></div>";
	for (int i = 1; i < p_tips; i++) {
		h += vformat("<div class='a' id='a%d' style='left:%dpx;top:%dpx;anchor-name:--a%d'></div>", i, (i % 10) * 55, 60 + (i / 10) * 35, i);
	}
	for (int i = 0; i < p_tips; i++) {
		h += vformat("<div class='t' id='t%d' style='position-anchor:--a%d'></div>", i, i);
	}
	return h;
}

static LayoutTree &mutable_tree(HtmlView *p_view) {
	return const_cast<LayoutTree &>(p_view->get_layout_tree());
}

static HtmlView *make_view(const String &p_html, bool p_reuse) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	mutable_tree(view).anchor_reuse_enabled = p_reuse;
	view->load_html_string(p_html);
	view->update_now();
	view->update_now();
	return view;
}

struct ScrollRun {
	uint32_t placements = 0;
	uint32_t skips = 0;
	uint32_t trials = 0;
	int styles_before = 0;
	int styles_after = 0;
	uint32_t miss[8] = {};
	uint32_t full_layouts = 0;
	uint32_t inc_layouts = 0;
};

// Scrolls the list back and forth (anchor 0 goes near the top of the page and away from it, so its tooltip flips) `p_frames` times.
static ScrollRun scroll_list(HtmlView *p_view, int p_frames) {
	ScrollRun run;
	LayoutTree &tree = mutable_tree(p_view);
	const uint32_t placements = tree.anchor_placements, skips = tree.anchor_skips, trials = tree.anchor_trials;
	const uint32_t full0 = tree.full_layouts, inc0 = tree.incremental_layouts;
	run.styles_before = (int)tree.anonymous_styles.size();
	Ref<HtmlElement> sc = p_view->get_element_by_id("sc");
	for (int i = 0; i < p_frames; i++) {
		sc->scroll_to(Vector2(0, (i % 2 == 0) ? 85 + (i % 7) : 5 + (i % 5)));
		p_view->update_now();
	}
	run.placements = tree.anchor_placements - placements;
	run.skips = tree.anchor_skips - skips;
	run.trials = tree.anchor_trials - trials;
	run.styles_after = (int)tree.anonymous_styles.size();
	for (int k = 0; k < 8; k++) {
		run.miss[k] = tree.anchor_miss[k];
	}
	run.full_layouts = tree.full_layouts - full0;
	run.inc_layouts = tree.incremental_layouts - inc0;
	return run;
}

TEST_CASE("[HtmlUI][Perf][Counts][AnchorReposition] a scroll that moves one anchor places one tooltip of fifty, and keeps no style per scroll") {
	const int frames = 40;
	HtmlView *fast = make_view(tooltip_page(TIPS), true);
	HtmlView *control = make_view(tooltip_page(TIPS), false);
	REQUIRE(mutable_tree(fast).has_anchored);
	const ScrollRun a = scroll_list(fast, frames);
	const ScrollRun b = scroll_list(control, frames);
	MESSAGE(vformat("reuse: %d placements, %d left as they were, %d layouts of an option, styles kept %d -> %d", (int)a.placements, (int)a.skips, (int)a.trials, a.styles_before, a.styles_after));
	MESSAGE(vformat("why placed again (no memo, base, static, viewport, cb, anchor not ready, anchor moved): %d %d %d %d %d %d %d; layouts full %d incremental %d", (int)a.miss[0], (int)a.miss[1], (int)a.miss[2], (int)a.miss[3], (int)a.miss[4], (int)a.miss[5], (int)a.miss[6], (int)a.full_layouts, (int)a.inc_layouts));
	MESSAGE(vformat("every placement in full: %d placements, %d layouts of an option, styles kept %d -> %d", (int)b.placements, (int)b.trials, b.styles_before, b.styles_after));
	// One tooltip is placed for each frame (two while its anchor is where it makes a fallback matter), not all fifty.
	CHECK(a.placements <= (uint32_t)frames * 2);
	CHECK(a.skips >= (uint32_t)frames * (TIPS - 3));
	// A tooltip that picked a fallback left a style behind for every placement; now a few are kept for the whole run.
	CHECK(a.styles_after - a.styles_before <= 4);
	// The control is the old behaviour: every box every time, a style kept for each fallback pick.
	CHECK(b.placements >= (uint32_t)frames * TIPS);
	CHECK(b.styles_after - b.styles_before >= frames / 4);
	CHECK(a.trials * 4 < b.trials);
	memdelete(fast);
	memdelete(control);
}

// A page of boxes that read different things: a tooltip of an anchor in a list, in the page, in a list in a list, a fixed one, one that
// is anchored to a tooltip, and position-visibility that reads the clips; and a document that scrolls.
static String mixed_page() {
	String h = "<style>body{margin:0;height:3000px} .a{position:absolute;width:40px;height:20px}"
			   " .t{position:absolute;inset:auto;margin:0;width:50px;height:30px;position-area:top;position-try-fallbacks:flip-block,flip-inline}"
			   " .l{position:absolute;width:150px;height:200px;overflow:auto} .pad{height:2000px;width:600px} #l1{left:50px;top:80px} #l2{left:300px;top:60px} #inner{position:relative;width:120px;height:120px;overflow:auto;top:30px}"
			   " .fx{position:fixed;width:50px;height:30px;inset:auto;margin:0;position-area:bottom;position-try-fallbacks:flip-block}"
			   " .vis{position-visibility:anchors-visible} .nof{position-visibility:no-overflow}</style>"
			   "<div class='l' id='l1'><div class='a' id='b1' style='position:relative;anchor-name:--b1;left:20px;top:10px'></div><div class='a' id='b2' style='position:relative;anchor-name:--b2;left:40px;top:150px'></div><div class='pad'></div></div>"
			   "<div class='l' id='l2'><div id='inner'><div class='a' id='b3' style='position:relative;anchor-name:--b3;left:10px;top:10px'></div><div class='pad'></div></div><div class='pad'></div></div>"
			   "<div class='a' id='b4' style='left:500px;top:200px;anchor-name:--b4'></div>"
			   "<div class='t' id='x1' style='position-anchor:--b1'></div>"
			   "<div class='t vis' id='x2' style='position-anchor:--b2'></div>"
			   "<div class='t nof' id='x3' style='position-anchor:--b3'></div>"
			   "<div class='t' id='x4' style='position-anchor:--b4'></div>"
			   "<div class='fx' id='x5' style='position-anchor:--b4'></div>"
			   "<div class='t' id='x6' style='position-anchor:--x1;anchor-name:--x6'></div>"
			   "<div class='t' id='x7' style='position-anchor:--x6'></div>";
	return h;
}

static String dump_mixed(HtmlView *p_view) {
	String d;
	const LayoutTree &tree = p_view->get_layout_tree();
	for (int i = 1; i <= 7; i++) {
		Ref<HtmlElement> t = p_view->get_element_by_id(vformat("x%d", i));
		const Rect2 r = t->get_bounding_rect();
		const NodeBoxMap::ConstIterator it = tree.node_to_box.find(t->get_node());
		d += vformat("x%d %s %d\n", i, String(r), it && tree.boxes[it->value].position_hidden ? 1 : 0);
	}
	return d;
}

TEST_CASE("[HtmlUI][Perf][AnchorReposition] a re-placement that leaves boxes alone puts every tooltip where placing them all does") {
	// Each reuse on its own, and all of them: the control makes every placement in full.
	const uint32_t parts[6] = { 1, 2, 4, 8, 16, 31 };
	for (const uint32_t part : parts) {
		HtmlView *fast = make_view(mixed_page(), true);
		HtmlView *control = make_view(mixed_page(), false);
		mutable_tree(fast).anchor_parts = part;
		REQUIRE(dump_mixed(fast) == dump_mixed(control));
		RandomPCG rng(687);
		const char *lists[3] = { "l1", "l2", "inner" };
		for (int step = 0; step < 120; step++) {
			const int pick = rng.rand() % 4;
			const float y = float(rng.rand() % 260);
			for (HtmlView *v : { fast, control }) {
				if (pick < 3) {
					v->get_element_by_id(lists[pick])->scroll_to(Vector2(0, y));
				} else {
					v->scroll_to(Vector2(0, y * 3.0f)); // the document
				}
				v->update_now();
			}
			const String df = dump_mixed(fast), dc = dump_mixed(control);
			CHECK_MESSAGE(df == dc, vformat("reuse %d, step %d, scrolled %d to %.1f: ", (int)part, step, pick, y), df, " against ", dc);
			if (df != dc) {
				break;
			}
		}
		memdelete(fast);
		memdelete(control);
	}
}

} // namespace TestHtmlUIAnchorReposition
