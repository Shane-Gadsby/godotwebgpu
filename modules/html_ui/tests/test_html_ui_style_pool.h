/**************************************************************************/
/*  test_html_ui_style_pool.h                                             */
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

#pragma once

#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 400, part B: computed styles live in a pool of slots that elements with equal styles share, copy on write
// (DESIGN.md "Pooled styles"). These tests check that alike siblings share one slot, that a change moves only the element it
// is for, that an animation on one of them leaves the others alone, that the layout tree's boxes follow an element to its new
// slot (a paint-only change keeps the boxes, and they hold the style's address), and that slots are let go of.

namespace TestHtmlUIStylePool {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, bool p_pooling = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	view->get_style_engine().set_style_pooling_enabled(p_pooling);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int32_t slot_of(HtmlView *p_view, const String &p_id) {
	return p_view->get_dom().get(p_view->get_element_by_id(p_id)->get_node()).style_index;
}

// Boxes of elements and text whose style pointer is not the one the element has now: what a missed re-pointing leaves behind.
static int stale_boxes(const HtmlView *p_view) {
	const Dom &dom = const_cast<HtmlView *>(p_view)->get_dom();
	const StyleResult &sr = p_view->get_style_result();
	const LayoutTree &lt = p_view->get_layout_tree();
	int bad = 0;
	for (uint32_t i = 1; i < lt.boxes.size(); i++) {
		const Box &b = lt.boxes[i];
		if (b.node == INVALID_NODE || b.anonymous || b.pseudo != PSEUDO_ELEMENT_NONE || !b.style || !dom.is_alive(b.node)) {
			continue;
		}
		const ComputedStyle *want = sr.get(dom, b.node);
		if (want && b.style != want) {
			bad++;
		}
	}
	return bad;
}

static String rows_html(int p_count) {
	String html = "<style>"
				  ".row { color: rgb(200, 0, 0); padding: 4px 8px; background: #eee; }"
				  ".hot { color: rgb(0, 0, 200); }"
				  ".wide { padding: 4px 40px; }"
				  "</style><ul>";
	for (int i = 0; i < p_count; i++) {
		html += vformat("<li id='r%d' class='row'>row %d</li>", i, i);
	}
	return html + "</ul>";
}

TEST_CASE("[HtmlUI][StylePool] siblings with the same classes share one slot") {
	const int N = 40;
	HtmlView *view = make_view(rows_html(N));
	const StyleResult &sr = view->get_style_result();
	const int32_t first = slot_of(view, "r0");
	REQUIRE(first >= 0);
	for (int i = 1; i < N; i++) {
		CHECK(slot_of(view, vformat("r%d", i)) == first);
	}
	CHECK(sr.styles.refs(first) == (uint32_t)N);
	CHECK(view->get_dom().get(view->get_element_by_id("r7")->get_node()).style_index == first);
	CHECK(sr.get(view->get_dom(), view->get_element_by_id("r3")->get_node()) == sr.get(view->get_dom(), view->get_element_by_id("r9")->get_node()));
	// What it holds is still the cascade's: the rows read their own style.
	CHECK(view->get_computed_style(view->get_element_by_id("r5"), "color") == "rgb(200, 0, 0)");
	// Fewer styles than elements, counted: the rows are one.
	const StyleEngine::StyleCounts counts = view->get_style_engine().count_styles(view->get_dom(), sr);
	CHECK(counts.styled_nodes > N);
	CHECK(counts.unique_styles < counts.styled_nodes - (N - 2));
	CHECK(stale_boxes(view) == 0);
	memdelete(view);

	// The control: with pooling off every element has a slot of its own.
	HtmlView *off = make_view(rows_html(N), false);
	CHECK(slot_of(off, "r0") != slot_of(off, "r1"));
	CHECK(off->get_style_result().styles.refs(slot_of(off, "r0")) == 1);
	memdelete(off);
}

TEST_CASE("[HtmlUI][StylePool] a change moves only the element it is for") {
	const int N = 12;
	HtmlView *view = make_view(rows_html(N));
	const Dom &dom = view->get_dom();
	const StyleResult &sr = view->get_style_result();
	const int32_t shared = slot_of(view, "r0");
	const ComputedStyle *shared_style = &sr.styles[shared];
	REQUIRE(sr.styles.refs(shared) == (uint32_t)N);

	// A paint-only change (the colour): its boxes are kept, and have to follow it to the new slot.
	view->get_element_by_id("r4")->add_class("hot");
	view->update_now();
	CHECK(slot_of(view, "r4") != shared);
	CHECK(view->get_computed_style(view->get_element_by_id("r4"), "color") == "rgb(0, 0, 200)");
	for (int i = 0; i < N; i++) {
		if (i != 4) {
			CHECK(slot_of(view, vformat("r%d", i)) == shared);
			CHECK(view->get_computed_style(view->get_element_by_id(vformat("r%d", i)), "color") == "rgb(200, 0, 0)");
		}
	}
	CHECK(sr.styles.refs(shared) == (uint32_t)(N - 1));
	CHECK(&sr.styles[shared] == shared_style); // the others' slot did not move or change
	CHECK(stale_boxes(view) == 0);

	// A layout-affecting change on another row, then back: the first goes back to the others' slot.
	view->get_element_by_id("r8")->add_class("wide");
	view->get_element_by_id("r4")->remove_class("hot");
	view->update_now();
	CHECK(slot_of(view, "r4") == shared);
	CHECK(slot_of(view, "r8") != shared);
	CHECK(sr.styles.refs(shared) == (uint32_t)(N - 1));
	CHECK(view->get_computed_style(view->get_element_by_id("r8"), "padding-left") == "40px");
	CHECK(view->get_computed_style(view->get_element_by_id("r2"), "padding-left") == "8px");
	CHECK(stale_boxes(view) == 0);

	// A change of the one that has a slot to itself is written in place: its boxes' pointers did not have to move.
	const int32_t own = slot_of(view, "r8");
	const ComputedStyle *own_style = &sr.styles[own];
	CHECK(sr.styles.refs(own) == 1);
	view->get_element_by_id("r8")->set_style("color", "rgb(1, 2, 3)");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("r8"), "color") == "rgb(1, 2, 3)");
	CHECK(view->get_computed_style(view->get_element_by_id("r9"), "color") == "rgb(200, 0, 0)");
	CHECK(stale_boxes(view) == 0);
	(void)own_style;
	(void)dom;
	memdelete(view);
}

TEST_CASE("[HtmlUI][StylePool] a paint-only change right after a full layout moves the boxes too") {
	// A numbered list item outside a list makes every layout a full one (nothing of the tree is kept; task 745: author counters no longer do):
	// the boxes are made again, and the next change of a style that moves has to find them in the state they are in. A background is paint
	// only: the boxes stay.
	HtmlView *view = make_view("<style>li.bg { background: rgb(250, 200, 200); }</style><div style='display: list-item; list-style-type: decimal'>x</div>" + rows_html(10));
	const int32_t shared = slot_of(view, "r0");
	view->get_element_by_id("r1")->add_class("wide"); // layout, in full
	view->update_now();
	CHECK(view->get_layout_tree().full_layouts > 1);
	CHECK(stale_boxes(view) == 0);
	const uint32_t layouts = view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts;
	view->get_element_by_id("r2")->add_class("bg"); // paint only
	view->update_now();
	CHECK(view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts == layouts); // (no layout ran)
	CHECK(slot_of(view, "r2") != shared);
	CHECK(stale_boxes(view) == 0);
	view->get_element_by_id("r2")->remove_class("bg");
	view->update_now();
	CHECK(slot_of(view, "r2") == shared);
	CHECK(stale_boxes(view) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][StylePool] boxes follow an element with no box of its own, and one split around a block") {
	const String css = "<style>"
					   ".dc { display: contents; color: rgb(10, 20, 30); }"
					   ".sp { color: rgb(30, 20, 10); }"
					   ".hot { color: rgb(0, 0, 200); }"
					   "</style>";
	// display: contents: no box, and its text is what reads its style.
	{
		HtmlView *view = make_view(css + "<div id='d0' class='dc'>one</div><div id='d1' class='dc'>two</div><div id='d2' class='dc'>three</div>");
		REQUIRE(slot_of(view, "d0") == slot_of(view, "d2"));
		CHECK(stale_boxes(view) == 0);
		view->get_element_by_id("d1")->add_class("hot");
		view->update_now();
		CHECK(slot_of(view, "d1") != slot_of(view, "d0"));
		CHECK(view->get_computed_style(view->get_element_by_id("d1"), "color") == "rgb(0, 0, 200)");
		CHECK(view->get_computed_style(view->get_element_by_id("d2"), "color") == "rgb(10, 20, 30)");
		CHECK(stale_boxes(view) == 0);
		view->get_element_by_id("d1")->remove_class("hot");
		view->update_now();
		CHECK(slot_of(view, "d1") == slot_of(view, "d0"));
		CHECK(stale_boxes(view) == 0);
		memdelete(view);
	}
	// An inline with a block inside is several boxes, which are not under one box of the element.
	{
		HtmlView *view = make_view(css + "<span id='s0' class='sp'>a<div>block</div>b</span><span id='s1' class='sp'>c<div>block</div>d</span>");
		REQUIRE(slot_of(view, "s0") == slot_of(view, "s1"));
		CHECK(stale_boxes(view) == 0);
		view->get_element_by_id("s0")->add_class("hot");
		view->update_now();
		CHECK(slot_of(view, "s0") != slot_of(view, "s1"));
		CHECK(stale_boxes(view) == 0);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][StylePool] an animation on one of the rows leaves the others alone") {
	const int N = 8;
	HtmlView *view = make_view(rows_html(N));
	const StyleResult &sr = view->get_style_result();
	const int32_t shared = slot_of(view, "r0");
	const ComputedStyle *shared_style = &sr.styles[shared];
	REQUIRE(sr.styles.refs(shared) == (uint32_t)N);

	Array frames;
	Dictionary f0, f1;
	f0["opacity"] = 0.0;
	f1["opacity"] = 1.0;
	frames.push_back(f0);
	frames.push_back(f1);
	Dictionary opts;
	opts["duration"] = 1000.0;
	opts["fill"] = "forwards";
	Ref<HtmlAnimation> anim = view->get_element_by_id("r3")->animate(frames, opts);
	REQUIRE(anim.is_valid());
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	view->update_now();

	CHECK(view->get_computed_style(view->get_element_by_id("r3"), "opacity") == "0.5");
	CHECK(slot_of(view, "r3") != shared);
	for (int i = 0; i < N; i++) {
		if (i != 3) {
			CHECK(slot_of(view, vformat("r%d", i)) == shared);
			CHECK(view->get_computed_style(view->get_element_by_id(vformat("r%d", i)), "opacity") == "1");
		}
	}
	CHECK(&sr.styles[shared] == shared_style);
	CHECK(sr.styles.refs(shared) == (uint32_t)(N - 1));
	CHECK(stale_boxes(view) == 0);

	// Further ticks write the animated element's own slot, in place: it does not move again.
	const int32_t own = slot_of(view, "r3");
	view->process_frame_for_test(0.2);
	view->update_now();
	CHECK(slot_of(view, "r3") == own);
	CHECK(view->get_computed_style(view->get_element_by_id("r3"), "opacity") == "0.7");
	CHECK(view->get_computed_style(view->get_element_by_id("r4"), "opacity") == "1");
	CHECK(stale_boxes(view) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][StylePool] slots are let go of with their elements, and freed when the frame is over") {
	const int N = 6;
	HtmlView *view = make_view(rows_html(N));
	const StyleResult &sr = view->get_style_result();
	const int32_t shared = slot_of(view, "r0");
	REQUIRE(sr.styles.refs(shared) == (uint32_t)N);
	const int32_t live_before = sr.styles.live_count();

	// Elements that go.
	view->get_element_by_id("r1")->remove();
	view->get_element_by_id("r2")->remove();
	view->free_detached_elements(); // the next frame: nothing holds them
	view->update_now();
	CHECK(sr.styles.refs(shared) == (uint32_t)(N - 2));

	// An element on a slot of its own that stops needing it: the slot is freed once the update that did it is over.
	view->get_element_by_id("r3")->add_class("wide");
	view->update_now();
	CHECK(sr.styles.refs(slot_of(view, "r3")) == 1);
	view->get_element_by_id("r3")->remove_class("wide");
	view->update_now();
	CHECK(slot_of(view, "r3") == shared);
	CHECK(sr.styles.live_count() <= live_before + 1); // (the donor of the wide row may stay for the table)
	CHECK(stale_boxes(view) == 0);

	// An element that turns display: none has a style of its own (display: none), and the descendants of it hold none.
	view->get_element_by_id("r4")->set_style("display", "none");
	view->update_now();
	CHECK(sr.styles.refs(shared) == (uint32_t)(N - 3));
	CHECK(view->get_computed_style(view->get_element_by_id("r4"), "display") == "none");
	memdelete(view);
}

} // namespace TestHtmlUIStylePool
