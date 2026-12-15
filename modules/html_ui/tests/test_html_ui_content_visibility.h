/**************************************************************************/
/*  test_html_ui_content_visibility.h                                     */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// content-visibility and contain-intrinsic-size (board task 324): hidden and auto skip the layout of their contents, the box keeps the
// size contain-intrinsic-size gives it, an auto element is laid out while it is relevant to the user (on screen, with the focus,
// the target of a fragment), the geometry of something inside skipped contents is laid out for the query, and a fragment navigation
// opens the <details> around its target.

namespace TestHtmlUIContentVisibility {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300), const String &p_base_path = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html, p_base_path);
	view->update_now();
	return view;
}

static const Box &box_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const BoxId *b = p_view->get_layout_tree().node_to_box.getptr(e->get_node());
	REQUIRE(b);
	return p_view->get_layout_tree().boxes[*b];
}

// A box the layout never reached has the rectangle a new box has.
static bool has_geometry(HtmlView *p_view, const String &p_id) {
	return box_of(p_view, p_id).border_rect.size != Vector2();
}

static int count_text(const DisplayList &p_list) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == PAINT_TEXT ? 1 : 0;
	}
	return n;
}

static String computed(HtmlView *p_view, const String &p_id, const String &p_property) {
	return p_view->get_computed_style(p_view->get_element_by_id(p_id), p_property);
}

TEST_CASE("[HtmlUI][ContentVisibility] contain-intrinsic-size parses, serialises and maps the logical forms") {
	HtmlView *view = make_view(
			"<div id='a' style='contain-intrinsic-size: 10px 20px'></div>"
			"<div id='b' style='contain-intrinsic-width:auto 5px;contain-intrinsic-height:auto none'></div>"
			"<div id='c' style='contain-intrinsic-size:auto 7px'></div>"
			"<div id='d' style='contain-intrinsic-inline-size:11px;contain-intrinsic-block-size:auto 12px'></div>"
			"<div id='e' style='writing-mode:vertical-rl;contain-intrinsic-inline-size:11px;contain-intrinsic-block-size:12px'></div>"
			"<div id='f' style='contain-intrinsic-width:-5px;contain-intrinsic-height:10%'></div>"
			"<div id='g' style='contain-intrinsic-size:auto'></div>"
			"<div id='h' style='contain-intrinsic-size:1em 2em;font-size:10px'></div>");
	CHECK(computed(view, "a", "contain-intrinsic-width") == "10px");
	CHECK(computed(view, "a", "contain-intrinsic-height") == "20px");
	CHECK(computed(view, "a", "contain-intrinsic-size") == "10px 20px");
	CHECK(computed(view, "b", "contain-intrinsic-width") == "auto 5px");
	CHECK(computed(view, "b", "contain-intrinsic-height") == "auto none");
	CHECK(computed(view, "c", "contain-intrinsic-size") == "auto 7px"); // one value is both
	CHECK(computed(view, "d", "contain-intrinsic-width") == "11px");
	CHECK(computed(view, "d", "contain-intrinsic-height") == "auto 12px");
	CHECK(computed(view, "e", "contain-intrinsic-height") == "11px"); // vertical: the inline size is the height
	CHECK(computed(view, "e", "contain-intrinsic-width") == "12px");
	CHECK(computed(view, "f", "contain-intrinsic-size") == "none"); // a negative length and a percentage are not valid
	CHECK(computed(view, "g", "contain-intrinsic-size") == "none"); // auto needs a value
	CHECK(computed(view, "h", "contain-intrinsic-size") == "10px 20px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] content-visibility: hidden does not lay out its contents, and a geometry query lays them out for itself") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style>"
			"<div id='h' style='content-visibility:hidden;padding:5px'><div id='in' style='height:100px'><p id='p' style='margin:0'>text</p></div></div>"
			"<div id='after'>after</div>");
	CHECK(box_of(view, "h").contents_skipped);
	CHECK(box_of(view, "h").border_rect.size == Vector2(400, 10)); // padding only: size containment, and no intrinsic size
	CHECK_FALSE(has_geometry(view, "in")); // nothing below it was laid out
	CHECK_FALSE(has_geometry(view, "p"));
	CHECK(box_of(view, "after").border_rect.position.y == doctest::Approx(10.0f));
	CHECK(count_text(view->get_display_list()) == 1); // "after" only
	// Chrome lays the contents out for getBoundingClientRect(): the box and what follows it do not move.
	const Rect2 in = view->get_element_by_id("in")->get_bounding_rect();
	CHECK(in == Rect2(5, 5, 390, 100));
	CHECK(view->get_element_by_id("p")->get_bounding_rect().position == Vector2(5, 5));
	CHECK(box_of(view, "h").border_rect.size == Vector2(400, 10));
	CHECK(box_of(view, "after").border_rect.position.y == doctest::Approx(10.0f));
	CHECK(box_of(view, "h").contents_forced);
	view->update_now();
	view->set_scroll_offset(Vector2(0, 0));
	CHECK(count_text(view->get_display_list()) == 1); // still not painted
	// Shown: laid out and painted; hidden again: skipped again.
	view->get_element_by_id("h")->set_attribute("style", "padding:5px");
	view->update_now();
	CHECK_FALSE(box_of(view, "h").contents_skipped);
	CHECK(has_geometry(view, "in"));
	CHECK(box_of(view, "h").border_rect.size == Vector2(400, 110));
	CHECK(count_text(view->get_display_list()) == 2);
	view->get_element_by_id("h")->set_attribute("style", "padding:5px;content-visibility:hidden");
	view->update_now();
	CHECK(box_of(view, "h").contents_skipped);
	CHECK(box_of(view, "h").border_rect.size == Vector2(400, 10));
	CHECK_FALSE(has_geometry(view, "in"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] contain-intrinsic-size gives a skipped box its size, auto remembers the one it had") {
	HtmlView *view = make_view(
			"<style>body{margin:0} .c{content-visibility:hidden} body > div > p{margin:0;height:80px}</style>"
			"<div id='b' class='c' style='contain-intrinsic-size:100px 70px'><p>x</p></div>"
			"<div id='ib' class='c' style='display:inline-block;contain-intrinsic-size:120px 40px'><p>x</p></div>"
			"<div id='fl' class='c' style='float:left;contain-intrinsic-width:50px;contain-intrinsic-block-size:30px'><p>x</p></div>"
			"<div id='fx' class='c' style='display:flex;contain-intrinsic-height:44px'><p>x</p></div>"
			"<div id='gr' class='c' style='display:grid;contain-intrinsic-height:36px'><p>x</p></div>"
			"<div id='hh' class='c' style='height:30px;contain-intrinsic-height:90px'><p>x</p></div>"
			"<div id='mh' class='c' style='min-height:50px;contain-intrinsic-height:33px'><p>x</p></div>"
			"<div id='fresh' class='c' style='contain-intrinsic-height:auto 55px'><p>x</p></div>"
			"<div id='seen' style='contain-intrinsic-height:auto 55px'><p>x</p></div>"
			"<div id='ct' style='container-type:size;contain-intrinsic-size:100px 50px;display:inline-block'><p style='width:300px'>x</p></div>"
			"<div id='ci' style='container-type:inline-size;contain-intrinsic-size:100px 50px;display:inline-block'><p style='width:300px'>x</p></div>");
	CHECK(box_of(view, "b").border_rect.size == Vector2(400, 70)); // a block fills its width; the intrinsic width only matters shrink to fit
	CHECK(box_of(view, "ib").border_rect.size == Vector2(120, 40));
	CHECK(box_of(view, "fl").border_rect.size == Vector2(50, 30));
	CHECK(box_of(view, "fx").border_rect.size.y == doctest::Approx(44.0f));
	CHECK(box_of(view, "gr").border_rect.size.y == doctest::Approx(36.0f));
	CHECK(box_of(view, "hh").border_rect.size.y == doctest::Approx(30.0f));
	CHECK(box_of(view, "mh").border_rect.size.y == doctest::Approx(50.0f));
	CHECK(box_of(view, "fresh").border_rect.size.y == doctest::Approx(55.0f)); // never shown: the fallback
	CHECK(box_of(view, "seen").border_rect.size.y == doctest::Approx(80.0f)); // not contained: its contents' size
	// Size containment of any origin takes contain-intrinsic-size: container-type: size contains both axes, inline-size the inline one.
	CHECK(box_of(view, "ct").border_rect.size == Vector2(100, 50));
	CHECK(box_of(view, "ci").border_rect.size == Vector2(100, 80));
	// What was shown is remembered, whatever content-visibility says after.
	view->get_element_by_id("seen")->set_attribute("class", "c");
	view->update_now();
	CHECK(box_of(view, "seen").contents_skipped);
	CHECK(box_of(view, "seen").border_rect.size.y == doctest::Approx(80.0f));
	view->get_element_by_id("seen")->set_attribute("style", "contain-intrinsic-height:55px"); // no auto: the length
	view->update_now();
	CHECK(box_of(view, "seen").border_rect.size.y == doctest::Approx(55.0f));
	memdelete(view);
}

static String sections_html(int p_count, const String &p_style) {
	String h = "<style>body{margin:0} section{height:60px;overflow:hidden} section p{margin:0;height:30px}</style>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<section id='s%d' style='%s'><p id='a%d'>row %d</p><p id='b%d'>second</p></section>", i, p_style, i, i, i);
	}
	return h;
}

// Which sections have their contents laid out.
static String laid_out_rows(HtmlView *p_view, int p_count) {
	String s;
	for (int i = 0; i < p_count; i++) {
		s += has_geometry(p_view, vformat("a%d", i)) ? "1" : "0";
	}
	return s;
}

TEST_CASE("[HtmlUI][ContentVisibility] content-visibility: auto lays out what is within a viewport and a half of the view, and follows the scroll") {
	// 400x300: the margin is 600 px across and 450 px down, so the page from -450 to 750 is relevant at scroll 0 (60 px rows: 0 to 12).
	HtmlView *view = make_view(sections_html(40, "content-visibility:auto;contain-intrinsic-size:auto 60px"));
	CHECK(laid_out_rows(view, 40) == "1111111111111000000000000000000000000000");
	CHECK(box_of(view, "s20").contents_skipped);
	CHECK(box_of(view, "s20").border_rect.position.y == doctest::Approx(1200.0f)); // skipped, and still where its size puts it
	CHECK(box_of(view, "s0").border_rect.size.y == doctest::Approx(60.0f));
	// Painting follows: nothing of a skipped row, and 256 px past the view is all that is painted of the relevant ones.
	CHECK(count_text(view->get_display_list()) <= 22);
	// Scrolled to 1000: the view is 1000 to 1300, relevant 550 to 1750: rows 9 (it ends at 600) to 29.
	view->set_scroll_offset(Vector2(0, 1000));
	view->update_now();
	CHECK(laid_out_rows(view, 40) == "0000000001111111111111111111110000000000");
	// An element that became relevant is laid out for real: the paragraphs have their place.
	CHECK(box_of(view, "a15").border_rect.position.y == doctest::Approx(900.0f));
	// Back at the top the far ones are skipped again, and the page is as long as it was.
	view->set_scroll_offset(Vector2(0, 0));
	view->update_now();
	CHECK(laid_out_rows(view, 40) == "1111111111111000000000000000000000000000");
	CHECK(view->get_layout_tree().document_scroll_size.y == doctest::Approx(2400.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] an auto element that is skipped keeps the size it had when it was shown, and what moves the page is settled in one update") {
	// Rows are 100 px tall with their contents and 20 px (their intrinsic size) without: the ones that open push the rest down.
	String h = "<style>body{margin:0} section{content-visibility:auto;contain-intrinsic-size:auto 20px} section p{margin:0;height:100px}</style>";
	for (int i = 0; i < 30; i++) {
		h += vformat("<section id='s%d'><p id='a%d'>x</p></section>", i, i);
	}
	HtmlView *view = make_view(h);
	// Relevant means starting no lower than 750 px. At first every row is 20 px and in range, so all of them open (and are 100 px tall); the
	// next judgement closes the ones that moved out: rows 0 to 7 stay open, row 8 starts at 800.
	CHECK(laid_out_rows(view, 30).substr(0, 10) == "1111111100");
	CHECK(box_of(view, "s8").border_rect.position.y == doctest::Approx(800.0f));
	CHECK(box_of(view, "s8").contents_skipped);
	CHECK(box_of(view, "s8").border_rect.size.y == doctest::Approx(100.0f)); // all of them opened at first (30 x 20 px is in view), so each remembers 100
	CHECK(box_of(view, "s9").border_rect.position.y == doctest::Approx(900.0f));
	// Scroll to the end: the first rows are skipped but keep their 100 px (auto remembers it), so nothing above jumps.
	view->set_scroll_offset(Vector2(0, 100000));
	view->update_now();
	CHECK(box_of(view, "s0").contents_skipped);
	CHECK(box_of(view, "s0").border_rect.size.y == doctest::Approx(100.0f));
	CHECK(box_of(view, "s1").border_rect.position.y == doctest::Approx(100.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] an auto element with the focus inside it is relevant wherever it is") {
	HtmlView *view = make_view(sections_html(40, "content-visibility:auto;contain-intrinsic-size:60px") + "<input id='far'>");
	// The last section has no input: put one in a far one by script.
	Ref<HtmlElement> s = view->get_element_by_id("s30");
	CHECK(box_of(view, "s30").contents_skipped);
	Ref<HtmlElement> input = view->create_element("input");
	input->set_attribute("id", "deep");
	s->append_child(input);
	view->update_now();
	CHECK(box_of(view, "s30").contents_skipped);
	input->focus();
	view->update_now();
	CHECK(view->get_focused_element() == input);
	CHECK_FALSE(box_of(view, "s30").contents_skipped);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] an auto element in a scroll container is judged by where the container shows it") {
	String h = "<style>body{margin:0} #box{height:200px;overflow:auto} section{content-visibility:auto;contain-intrinsic-size:60px;height:60px} section p{margin:0}</style><div id='box'>";
	for (int i = 0; i < 40; i++) {
		h += vformat("<section><p id='a%d'>row %d</p></section>", i, i);
	}
	h += "</div>";
	HtmlView *view = make_view(h);
	// The scrollport is 200 px tall; the margin is the view's (450 px): rows to 650 px are relevant (0 to 10).
	CHECK(laid_out_rows(view, 40) == "1111111111100000000000000000000000000000");
	Ref<HtmlElement> box = view->get_element_by_id("box");
	box->scroll_to(Vector2(0, 1200), 1);
	view->update_now();
	// Seen from 1200 to 1400, relevant 750 to 1850 (rows 12 to 30).
	CHECK(laid_out_rows(view, 40) == "0000000000001111111111111111111000000000");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] rows of a positioned scroll container, a fixed one and one inside a transform are judged by where their containing block puts them") {
	// The list of the benchmark: an absolutely positioned scroller of rows.
	String rows;
	for (int i = 0; i < 40; i++) {
		rows += vformat("<section><p id='a%d'>row %d</p></section>", i, i);
	}
	const String css = "<style>body{margin:0} #box{position:absolute;left:10px;top:20px;width:300px;height:200px;overflow:auto} section{content-visibility:auto;contain-intrinsic-size:60px;height:60px} section p{margin:0}</style>";
	HtmlView *view = make_view(css + "<div id='box'>" + rows + "</div>");
	// Scrollport from 20 to 220; relevant to 220 + 450 = 670: rows whose top is within 650 px of the scroller's top (0 to 10).
	CHECK(laid_out_rows(view, 40) == "1111111111100000000000000000000000000000");
	view->get_element_by_id("box")->scroll_to(Vector2(0, 1200), 1);
	view->update_now();
	CHECK(laid_out_rows(view, 40) == "0000000000001111111111111111111000000000");
	memdelete(view);
	// Fixed: held by the viewport, so the document's scroll does not move it.
	view = make_view("<style>body{margin:0} #f{position:fixed;left:0;top:0;width:100px} section{content-visibility:auto;contain-intrinsic-size:60px;height:60px} section p{margin:0} #page{height:5000px}</style><div id='page'></div><div id='f'>" + rows + "</div>");
	const String before = laid_out_rows(view, 40);
	view->set_scroll_offset(Vector2(0, 3000));
	view->update_now();
	CHECK(laid_out_rows(view, 40) == before);
	CHECK(before.substr(0, 11) == "11111111111");
	CHECK(before.substr(15) == "0000000000000000000000000");
	memdelete(view);
	// Inside a transform nothing is skipped (where it ends up is not known from its box).
	view = make_view(css + "<div style='transform:translateY(0px)'><div id='box'>" + rows + "</div></div>");
	CHECK(laid_out_rows(view, 40) == "1111111111111111111111111111111111111111");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] a fragment link opens the closed <details> around its target and scrolls to it") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style><a id='lk' href='#deep'>go</a><a id='lk2' href='#plain'>plain</a><a id='lk3' href='#'>top</a><div style='height:1000px'></div>"
			"<details id='d1'><summary>one</summary><div>text<details id='d2'><summary>two</summary><p id='deep'>deep</p></details></div></details>"
			"<details id='d3'><summary>three</summary><p>never</p></details><p id='plain'>plain</p><div style='height:1000px'></div>");
	struct Log : public Object {
		Vector<String> log;
		void on(const Ref<HtmlEvent> &p_event) { log.push_back(p_event->get_target()->get_id()); }
	} log;
	view->get_element_by_id("d1")->add_event_listener("toggle", callable_mp(&log, &Log::on));
	view->get_element_by_id("d2")->add_event_listener("toggle", callable_mp(&log, &Log::on));
	CHECK(box_of(view, "d1").border_rect.size.y < 30.0f); // only its summary
	CHECK_FALSE(view->get_element_by_id("deep")->get_bounding_rect().size.y > 0.0f);
	view->get_element_by_id("lk")->click();
	view->update_now();
	CHECK(view->get_element_by_id("d1")->has_attribute("open"));
	CHECK(view->get_element_by_id("d2")->has_attribute("open"));
	CHECK_FALSE(view->get_element_by_id("d3")->has_attribute("open")); // not around the target
	CHECK(log.log.size() == 2);
	CHECK(view->get_element_by_id("deep")->get_bounding_rect().size.y > 0.0f);
	CHECK(view->get_scroll_offset().y > 900.0f); // scrolled to the target
	CHECK(computed(view, "deep", "display") == "block");
	// A link to what is not inside anything closed opens nothing; "#" alone is the top of the page.
	view->get_element_by_id("lk2")->click();
	CHECK_FALSE(view->get_element_by_id("d3")->has_attribute("open"));
	view->get_element_by_id("lk3")->click();
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(0.0f));
	// The same without a click, and what finds nothing.
	view->get_element_by_id("d1")->remove_attribute("open");
	view->update_now();
	CHECK(view->scroll_to_fragment("#deep"));
	CHECK(view->get_element_by_id("d1")->has_attribute("open"));
	CHECK_FALSE(view->scroll_to_fragment("nothing-here"));
	CHECK(view->scroll_to_fragment("top"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] a #fragment on the base path is navigated to once the document is laid out") {
	HtmlView *view = make_view(
			"<style>body{margin:0} #t:target{color:rgb(255,0,0)}</style><div style='height:1500px'></div><p id='t'>target</p><div style='height:1500px'></div>",
			Size2(400, 300), "res://pages/long.html#t");
	CHECK(view->get_base_path() == "res://pages/long.html");
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(view->get_element_by_id("t")->get_bounding_rect().position.y + view->get_scroll_offset().y)); // the target is at the top
	CHECK(view->get_scroll_offset().y > 1400.0f);
	CHECK(computed(view, "t", "color") == "rgb(255, 0, 0)");
	// Without one nothing moves, and a later load forgets the old one.
	view->load_html_string("<div style='height:1500px'></div><p id='t'>target</p><div style='height:1500px'></div>", "res://pages/long.html");
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(0.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] a fragment target inside content-visibility: auto skipped contents is laid out and scrolled to") {
	HtmlView *view = make_view(sections_html(60, "content-visibility:auto;contain-intrinsic-size:60px"));
	CHECK(box_of(view, "s50").contents_skipped);
	CHECK(view->scroll_to_fragment("a50"));
	view->update_now();
	CHECK(view->get_scroll_offset().y == doctest::Approx(3000.0f));
	CHECK_FALSE(box_of(view, "s50").contents_skipped);
	CHECK(has_geometry(view, "a50"));
	CHECK(box_of(view, "s0").contents_skipped);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContentVisibility] a long page of auto sections is laid out and painted faster than the same page without it") {
	String page = "<style>body{margin:0;font:14px sans-serif} section{padding:8px;border-bottom:1px solid #ccc;%s} section p{margin:0 0 6px}</style>";
	String body;
	for (int i = 0; i < 1500; i++) {
		body += vformat("<section><h3>Section %d</h3>", i);
		for (int j = 0; j < 8; j++) {
			body += vformat("<p>Paragraph %d of section %d with enough words in it to wrap onto a second line in the narrow view the page is shown in.</p>", j, i);
		}
		body += "</section>";
	}
	double usec[2][3];
	int texts[2] = {};
	for (int mode = 0; mode < 2; mode++) {
		const String css = mode == 0 ? "" : "content-visibility:auto;contain-intrinsic-size:auto 400px";
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 600));
		view->set_update_budget_ms(0); // the plain page takes over a second on a busy machine, which is what the budget is for
		view->load_html_string(vformat(page, css) + body);
		uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now(); // style, layout, display list
		uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		usec[mode][0] = (double)(t1 - t0);
		texts[mode] = count_text(view->get_display_list());
		// Scrolling a long way: what comes into view is laid out (auto) and painted.
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int step = 1; step <= 5; step++) {
			view->set_scroll_offset(Vector2(0, 40000.0f * step));
			view->update_now();
		}
		t1 = OS::get_singleton()->get_ticks_usec();
		usec[mode][1] = (double)(t1 - t0) / 5.0;
		// A change in one section while the page is long.
		Ref<HtmlElement> p = view->query_selector("section p");
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 5; i++) {
			view->set_scroll_offset(Vector2(0, 0));
			p->set_text_content(vformat("changed %d", i));
			view->update_now();
		}
		t1 = OS::get_singleton()->get_ticks_usec();
		usec[mode][2] = (double)(t1 - t0) / 5.0;
		memdelete(view);
	}
	print_line(vformat("content-visibility speed (1500 sections, 12000 paragraphs): load %.1f ms plain, %.1f ms auto; scroll 40000 px %.1f ms plain, %.1f ms auto; one change %.1f ms plain, %.1f ms auto; texts painted %d plain, %d auto",
			usec[0][0] / 1000.0, usec[1][0] / 1000.0, usec[0][1] / 1000.0, usec[1][1] / 1000.0, usec[0][2] / 1000.0, usec[1][2] / 1000.0, texts[0], texts[1]));
	CHECK(usec[1][0] < usec[0][0]);
	// (Scrolling is no longer cheaper with auto than without it: a plain page of this size paints only what is near the view too, task 219,
	// while auto lays the sections that come into view out. What it still saves is the load and the layout of the sections below.)
	// (Nor is it as cheap as a plain page's: that one reuses the culling data of its last build, which makes a scroll about a tenth of
	// the cost it was, task 203.)
	CHECK(usec[1][1] < usec[0][1] * 20.0);
	CHECK(texts[1] < texts[0]);
}

TEST_CASE("[HtmlUI][ContentVisibility] a page that asks for none does not look for it, and one that does is found") {
	HtmlView *plain = make_view("<div id='a'>one</div><div id='b' style='contain-intrinsic-size:10px 20px'>two</div>");
	CHECK_FALSE(plain->get_style_result().may_have_content_visibility); // (a contain-intrinsic-size that is not auto remembers nothing)
	CHECK(plain->get_layout_tree().cv_boxes.is_empty());
	// The page starts asking: the next layout looks.
	plain->get_element_by_id("a")->set_style("content-visibility", "hidden");
	plain->update_now();
	CHECK(plain->get_style_result().may_have_content_visibility);
	CHECK(plain->get_layout_tree().cv_boxes.size() == 1);
	memdelete(plain);

	HtmlView *remembers = make_view("<div id='a' style='contain-intrinsic-height:auto 50px'>x</div>");
	CHECK(remembers->get_style_result().may_have_content_visibility);
	CHECK(remembers->get_layout_tree().cv_boxes.size() == 1);
	memdelete(remembers);
}

} // namespace TestHtmlUIContentVisibility
