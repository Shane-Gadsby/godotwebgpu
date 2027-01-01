/**************************************************************************/
/*  test_html_ui_scroll_keep.h                                            */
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
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Scroll anchoring (`overflow-anchor`), following the end of a container (`-godot-scroll-follow: end`) and `insert_adjacent_html()`
// (task 638). The counters of the last test are the [Scale][Guard] kind: they count what an update did, never how long it took.

namespace TestHtmlUIScrollKeep {

using namespace HtmlUI;

static String rows(int p_count, int p_height = 20) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='r' id='r%d' style='height:%dpx'>row %d</div>", i, p_height, i);
	}
	return h;
}

static HtmlView *make_box(const String &p_box_style, int p_rows) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->load_html_string(vformat("<style>body{margin:0} #box{height:200px;overflow-y:auto;%s}</style><div id='box'>%s</div>", p_box_style, rows(p_rows)));
	view->update_now();
	return view;
}

struct Counter : public Object {
	int scrolls = 0;
	void on(const Ref<HtmlEvent> &p_event) { scrolls++; }
};

TEST_CASE("[HtmlUI][ScrollKeep] content inserted above what is being read does not move it (overflow-anchor: auto, as Chrome)") {
	HtmlView *view = make_box("", 100);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	box->scroll_to(Vector2(0, 500));
	view->update_now();
	REQUIRE(box->get_scroll_position().y == doctest::Approx(500.0f));
	const float before = view->get_element_by_id("r27")->get_bounding_rect().position.y;
	view->get_element_by_id("r0")->insert_adjacent_html("beforebegin", "<div class='r' style='height:60px'>new</div>");
	view->update_now();
	CHECK(box->get_scroll_position().y == doctest::Approx(560.0f));
	CHECK(view->get_element_by_id("r27")->get_bounding_rect().position.y == doctest::Approx(before));
	// The same above, taken away: what was read still does not move.
	view->get_element_by_id("r1")->remove();
	view->update_now();
	CHECK(box->get_scroll_position().y == doctest::Approx(540.0f));
	CHECK(view->get_element_by_id("r27")->get_bounding_rect().position.y == doctest::Approx(before));
	// Content below the view moves nothing.
	view->get_element_by_id("r99")->insert_adjacent_html("afterend", "<div class='r' style='height:60px'>tail</div>");
	view->update_now();
	CHECK(box->get_scroll_position().y == doctest::Approx(540.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ScrollKeep] a sheet added to a scrolled page restyles in full and anchoring reads none of the freed styles") {
	HtmlView *view = make_box("", 100);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	box->scroll_to(Vector2(0, 500));
	view->update_now();
	const float before = view->get_element_by_id("r25")->get_bounding_rect().position.y;
	for (int i = 0; i < 4; i++) {
		// Each sheet makes every row taller by 2 px: the 25 rows above the view push it down, and the offset follows.
		view->add_stylesheet_string(vformat(".r{height:%dpx !important;scroll-margin:%dpx}", 22 + i * 2, i + 1));
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(500.0f + 50.0f * (i + 1)));
		CHECK(view->get_element_by_id("r25")->get_bounding_rect().position.y == doctest::Approx(before));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][ScrollKeep] overflow-anchor: none, a container at its start and a box that opted out are left as they were") {
	{
		HtmlView *view = make_box("overflow-anchor:none", 100);
		Ref<HtmlElement> box = view->get_element_by_id("box");
		CHECK(view->get_computed_style(box, "overflow-anchor") == "none");
		box->scroll_to(Vector2(0, 500));
		view->update_now();
		view->get_element_by_id("r0")->insert_adjacent_html("beforebegin", "<div class='r' style='height:60px'>new</div>");
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(500.0f));
		memdelete(view);
	}
	{
		HtmlView *view = make_box("", 100);
		Ref<HtmlElement> box = view->get_element_by_id("box");
		CHECK(view->get_computed_style(box, "overflow-anchor") == "auto");
		view->get_element_by_id("r0")->insert_adjacent_html("beforebegin", "<div class='r' style='height:60px'>new</div>");
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(0.0f)); // (at its start: what is new is what is read)
		memdelete(view);
	}
	{
		// The anchor is the first box in view that has not opted out: the rows in view do, so the next ones below it are held, or none.
		HtmlView *view = make_box("", 100);
		Ref<HtmlElement> box = view->get_element_by_id("box");
		for (int i = 0; i < 100; i++) {
			view->get_element_by_id(vformat("r%d", i))->set_style("overflow-anchor", "none");
		}
		box->scroll_to(Vector2(0, 500));
		view->update_now();
		view->get_element_by_id("r0")->insert_adjacent_html("beforebegin", "<div style='height:60px'>new</div>");
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(500.0f));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][ScrollKeep] the page itself is anchored too, and a scroll event says the offset moved") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->load_html_string(vformat("<style>body{margin:0}</style><div id='all'>%s</div>", rows(100)));
	view->update_now();
	Counter counter;
	view->get_document_element()->add_event_listener("scroll", callable_mp(&counter, &Counter::on)); // (the page's scroll is raised on the root element)
	view->set_scroll_offset(Vector2(0, 700));
	view->update_now();
	const int base = counter.scrolls;
	const float before = view->get_element_by_id("r37")->get_bounding_rect().position.y;
	view->get_element_by_id("r0")->insert_adjacent_html("beforebegin", "<div style='height:100px'>new</div>");
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK(view->get_scroll_offset().y == doctest::Approx(800.0f));
	CHECK(view->get_element_by_id("r37")->get_bounding_rect().position.y == doctest::Approx(before));
	CHECK(counter.scrolls == base + 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ScrollKeep] -godot-scroll-follow: end stays at the end as lines arrive, until the user scrolls away, and pins again at the end") {
	HtmlView *view = make_box("-godot-scroll-follow:end", 30);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	CHECK(view->get_computed_style(box, "-godot-scroll-follow") == "end");
	Counter counter;
	box->add_event_listener("scroll", callable_mp(&counter, &Counter::on));
	view->update_now();
	auto max_scroll = [&]() { return box->get_scroll_size().y - 200.0f; };
	CHECK(box->get_scroll_position().y == doctest::Approx(max_scroll())); // (starts pinned to the end)
	for (int i = 0; i < 10; i++) {
		box->insert_adjacent_html("beforeend", vformat("<div class='r' style='height:20px'>line %d</div>", i));
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(max_scroll()));
	}
	view->process_frame_for_test(0.0);
	CHECK(counter.scrolls >= 1);
	// The user reads something above: new lines do not take the view away.
	box->scroll_to(Vector2(0, 300));
	view->update_now();
	for (int i = 0; i < 5; i++) {
		box->insert_adjacent_html("beforeend", "<div class='r' style='height:20px'>late line</div>");
		view->update_now();
		CHECK(box->get_scroll_position().y == doctest::Approx(300.0f));
	}
	// Back at the end: the container follows again.
	box->scroll_to(Vector2(0, max_scroll()));
	view->update_now();
	box->insert_adjacent_html("beforeend", "<div class='r' style='height:20px'>after the return</div>");
	view->update_now();
	CHECK(box->get_scroll_position().y == doctest::Approx(max_scroll()));
	// The property off: it stays where it is when lines come.
	const float at = box->get_scroll_position().y;
	box->set_style("-godot-scroll-follow", "none");
	view->update_now();
	box->insert_adjacent_html("beforeend", "<div class='r' style='height:20px'>no more</div>");
	view->update_now();
	CHECK(box->get_scroll_position().y == doctest::Approx(at));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ScrollKeep] the page can follow its end too, from the root or the body") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->load_html_string(vformat("<style>body{margin:0;-godot-scroll-follow:end}</style><div id='all'>%s</div>", rows(30)));
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(30 * 20.0f - 300.0f));
	view->get_element_by_id("all")->insert_adjacent_html("beforeend", rows(5));
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(35 * 20.0f - 300.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ScrollKeep] insert_adjacent_html puts a fragment at the four places, text included") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<div id='p'><span id='a'>A</span><span id='b'>B</span></div>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> p = view->get_element_by_id("p");
	a->insert_adjacent_html("beforebegin", "<i>1</i>2");
	CHECK(p->get_inner_html() == "<i>1</i>2<span id=\"a\">A</span><span id=\"b\">B</span>");
	a->insert_adjacent_html("AfterBegin", "<u>3</u>");
	CHECK(p->get_inner_html() == "<i>1</i>2<span id=\"a\"><u>3</u>A</span><span id=\"b\">B</span>");
	b->insert_adjacent_html("beforeend", "!<em>4</em>");
	b->insert_adjacent_html("afterend", "<s>5</s>");
	CHECK(p->get_inner_html() == "<i>1</i>2<span id=\"a\"><u>3</u>A</span><span id=\"b\">B!<em>4</em></span><s>5</s>");
	CHECK(p->query_selector_all("*").size() == 6);
	// Nothing to insert is nothing done; a wrong position and a place with no parent element say so.
	const String before = p->get_inner_html();
	a->insert_adjacent_html("beforeend", "");
	CHECK(p->get_inner_html() == before);
	ERR_PRINT_OFF;
	a->insert_adjacent_html("middle", "<b>x</b>");
	ERR_PRINT_ON;
	CHECK(p->get_inner_html() == before);
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x > 0.0f);
	memdelete(view);
}

// One appended line costs the same on a log of 250 lines and on one of 5,000 (the [HtmlUI][Scale][Guard] style: counts, never time).
struct Work {
	int64_t restyled = 0, relaid = 0, blocks = 0, chunks = 0, ops = 0, walked = 0;
	bool full = false;
	String text() const { return vformat("restyled %d, relaid %d, blocks %d, chunks %d, ops %d, walked %d%s", (int)restyled, (int)relaid, (int)blocks, (int)chunks, (int)ops, (int)walked, full ? ", from nothing" : ""); }
};

static Work append_cost(int p_lines, bool p_follow, bool p_scrolled, bool p_use_insert) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(500, 400));
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->set_update_budget_ms(0);
	String lines;
	for (int i = 0; i < p_lines; i++) {
		lines += vformat("<div class='l' id='l%d'>log line %d</div>", i, i);
	}
	view->load_html_string(vformat("<style>body{margin:0} #log{height:380px;overflow-y:auto;%s} .l{height:20px}</style><div id='log'>%s</div>", p_follow ? "-godot-scroll-follow:end" : "", lines));
	view->update_now();
	Ref<HtmlElement> log = view->get_element_by_id("log");
	view->get_element_by_id("l5"); // (the id index is made by the first lookup)
	if (p_scrolled) {
		log->scroll_to(Vector2(0, 600));
	}
	view->update_now();
	view->update_now();
	Work worst;
	for (int i = 0; i < 4; i++) {
		const int64_t blocks0 = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
		const uint64_t walk0 = view->get_dom().get_page_walk_steps() + view->get_dom().get_id_index_walk_steps();
		if (p_use_insert) {
			log->insert_adjacent_html("beforeend", vformat("<div class='l'>new line %d</div>", i));
		} else {
			Ref<HtmlElement> row = view->create_element("div");
			row->set_attribute("class", "l");
			row->set_text_content(vformat("new line %d", i));
			log->append_child(row);
		}
		view->update_now();
		const Dictionary s = view->get_update_stats();
		const PaintCache &pc = view->get_paint_cache();
		worst.restyled = MAX(worst.restyled, int64_t(s["restyled_elements"]));
		worst.relaid = MAX(worst.relaid, int64_t(s["relaid_boxes"]));
		worst.blocks = MAX(worst.blocks, int64_t(s["blocks_laid_out_total"]) - blocks0);
		worst.chunks = MAX(worst.chunks, (int64_t)pc.chunks_rebuilt);
		worst.ops = MAX(worst.ops, (int64_t)pc.ops_rebuilt);
		worst.walked = MAX(worst.walked, int64_t(view->get_dom().get_page_walk_steps() + view->get_dom().get_id_index_walk_steps() - walk0));
		worst.full = worst.full || bool(s["full_layout"]) || pc.full_rebuild;
	}
	memdelete(view);
	return worst;
}

static bool grew(int64_t p_small, int64_t p_big) {
	return p_big > p_small * 3 / 2 + 16;
}

TEST_CASE("[HtmlUI][Scale][Guard][ScrollKeep] one appended line costs the same on a log of 5,000 lines as on one of 250, followed or read half way down") {
	for (int variant = 0; variant < 3; variant++) {
		const bool follow = variant == 0;
		const bool scrolled = variant == 1;
		const char *name = variant == 0 ? "following the end" : (variant == 1 ? "scrolled down 600 px (anchored)" : "at the top");
		const Work small = append_cost(250, follow, scrolled, true);
		const Work big = append_cost(5000, follow, scrolled, true);
		INFO(name, ": 250 lines: ", small.text(), "; 5,000 lines: ", big.text());
		MESSAGE(name, ": 250 lines: ", small.text(), "; 5,000 lines: ", big.text());
		CHECK_FALSE(grew(small.restyled, big.restyled));
		CHECK_FALSE(grew(small.relaid, big.relaid));
		CHECK_FALSE(grew(small.blocks, big.blocks));
		CHECK_FALSE(grew(small.chunks, big.chunks));
		CHECK_FALSE(grew(small.ops, big.ops));
		CHECK_FALSE(grew(small.walked, big.walked));
		CHECK_FALSE(big.full);
	}
	// What it is compared with: the same line through create_element() and append_child() costs the same (the fragment path adds no work).
	const Work via_insert = append_cost(5000, true, false, true);
	const Work via_append = append_cost(5000, true, false, false);
	MESSAGE("5,000 lines, insert_adjacent_html: ", via_insert.text(), "; append_child: ", via_append.text());
	CHECK_FALSE(grew(via_append.restyled, via_insert.restyled));
	CHECK_FALSE(grew(via_append.relaid, via_insert.relaid));
	CHECK_FALSE(grew(via_append.walked, via_insert.walked));
}

} // namespace TestHtmlUIScrollKeep
