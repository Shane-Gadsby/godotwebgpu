/**************************************************************************/
/*  test_html_ui_anchor_tail.h                                            */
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

#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Tooltip tails (task 235): `container-type: anchored` and `@container anchored(fallback: ...)` / `anchored(-godot-side: ...)` tell a
// positioned box which fallback placed it and on which side of its anchor it is; a ::before or ::after of an anchored box is
// positioned against the same anchor, so `anchor(center)` in its inset aims it at the item. The tail follows the fallback and
// stays on the item when the tooltip is shifted along the edge. (Pixels against Chrome: tests/pixel/fixtures/tooltip_tail_*.)

namespace TestHtmlUIAnchorTail {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_bounding_rect() : Rect2();
}

// The border box of an element's ::before or ::after. Rect2() when it has none.
static Rect2 pseudo_rect(HtmlView *p_view, const String &p_id, PseudoElement p_pseudo) {
	const LayoutTree &tree = p_view->get_layout_tree();
	const NodeId node = p_view->get_element_by_id(p_id)->get_node();
	for (uint32_t i = 1; i < tree.boxes.size(); i++) {
		if (tree.boxes[i].node == node && tree.boxes[i].pseudo == p_pseudo) {
			return tree.boxes[i].border_rect;
		}
	}
	return Rect2();
}

// A tooltip with a 10px square tail on the edge that faces its anchor, which is the 120x30 button #b at (bx, by). The tooltip is
// 100x40, above the button (position-area: top) and flips below it, then to the left, then the right.
static String page(float p_bx, float p_by, const String &p_extra = String(), const String &p_fallbacks = "flip-block, left, right") {
	return String("<style>body{margin:0} #b{position:absolute;left:") + rtos(p_bx) + "px;top:" + rtos(p_by) + "px;width:120px;height:30px;anchor-name:--b}"
																											  " #t{position:absolute;margin:0;padding:0;border:0;width:100px;height:40px;position-anchor:--b;position-area:top;position-try-fallbacks:" +
			p_fallbacks + ";container-type:anchored}"
						  // The tail: centred on the item along the edge (anchor(center) is in the tooltip's own padding box), kept 10px from the ends,
						  // on the top edge by default.
						  " #t::after{content:'';position:absolute;width:10px;height:10px;left:clamp(10px, anchor(center), calc(100% - 10px));top:100%}"
						  " @container anchored(-godot-side: bottom){#t::after{top:auto;bottom:100%}}"
						  " @container anchored(-godot-side: left){#t::after{left:100%;top:clamp(10px, anchor(center), calc(100% - 10px))}}"
						  " @container anchored(-godot-side: right){#t::after{left:auto;right:100%;top:clamp(10px, anchor(center), calc(100% - 10px))}}" +
			p_extra + "</style><div id='b'></div><div id='t'></div>";
}

static float centre_x(const Rect2 &p_r) {
	return p_r.position.x + p_r.size.x * 0.5f;
}

TEST_CASE("[HtmlUI][Anchor] container-type: anchored parses, serialises and combines with a size type") {
	HtmlView *view = make_view("<style>#a{container-type:anchored} #b{container-type:size anchored} #c{container-type:anchored inline-size} #d{container-type:normal anchored} #e{container-type:anchored anchored} #f{container:n / anchored} #g{container-type:size inline-size}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div><div id='e'></div><div id='f'></div><div id='g'></div>");
	auto ct = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_computed_style("container-type"); };
	CHECK(ct("a") == "anchored");
	CHECK(ct("b") == "size anchored");
	CHECK(ct("c") == "inline-size anchored");
	CHECK(ct("d") == "normal"); // `normal` cannot be combined: the declaration is invalid
	CHECK(ct("e") == "normal");
	CHECK(ct("f") == "anchored");
	CHECK(ct("g") == "normal");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a tail follows the side the tooltip ended up on") {
	{
		// Room above: the tooltip is above the item, the tail on its bottom edge, aimed at the item's centre.
		HtmlView *view = make_view(page(340, 200));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip == Rect2(350, 160, 100, 40));
		CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER) == Rect2(400, 200, 10, 10)); // x: the item's centre (400), y: the bottom edge
		memdelete(view);
	}
	{
		// No room above: flip-block puts it below, and the tail goes to the top edge.
		HtmlView *view = make_view(page(340, 10));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip == Rect2(350, 40, 100, 40));
		CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER) == Rect2(400, 30, 10, 10)); // above the tooltip's top edge
		memdelete(view);
	}
	{
		// No room above or below (a 90px high view): the left fallback, and the tail on its right edge, at the item's middle.
		HtmlView *view = make_view(page(300, 30), Size2(800, 90));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x + tip.size.x == 300);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 300); // left: 100% of the tooltip: its right edge
		CHECK(tail.position.y == doctest::Approx(tip.position.y + CLAMP(45.0f - tip.position.y, 10.0f, 30.0f)));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Anchor] a tail stays on the item when the tooltip is shifted along the edge") {
	{
		// The item is at the left edge of the view: the tooltip (centred over it, it would start at x = -30) is kept in view, and the tail
		// is not in the middle of it any more but still under the item's centre (x = 20).
		HtmlView *view = make_view(page(0, 200).replace("120px;height:30px", "40px;height:30px"));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x == 0);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 20); // the centre of the 40px item
		CHECK(tail.position.y == 200);
		memdelete(view);
	}
	{
		// A narrow item at the right edge: the tooltip ends at the view's edge, the tail at the item's centre, kept 10px from the corner.
		HtmlView *view = make_view(page(780, 200).replace("120px;height:30px", "20px;height:30px"), Size2(800, 600));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x + tip.size.x == 800);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 790); // the item's centre (790), the tooltip is 700..800: 90 is the limit, 90 + 700
		memdelete(view);
	}
	{
		// The item is a sliver at the very edge: the tail is clamped away from the tooltip's rounded corner instead of leaving it.
		HtmlView *view = make_view(page(0, 200).replace("120px;height:30px", "4px;height:30px"));
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 10); // clamp(10px, 2px, ...)
		memdelete(view);
	}
	{
		// Shifted and flipped at once (the top left corner): flip-block, and the tail on the top edge still under the item.
		HtmlView *view = make_view(page(0, 10).replace("120px;height:30px", "40px;height:30px"));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position == Vector2(0, 40));
		CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER) == Rect2(20, 30, 10, 10));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Anchor] @container anchored() matches the fallback in use") {
	const String extra = " .probe{width:5px;height:5px;background:red}"
						 " @container anchored(fallback: none){.probe{background:rgb(0,0,1)}}"
						 " @container anchored(fallback: flip-block){.probe{background:rgb(0,0,2)}}"
						 " @container anchored(fallback: left){.probe{background:rgb(0,0,3)}}"
						 " @container anchored(fallback: right){.probe{background:rgb(0,0,4)}}"
						 " @container not anchored(fallback: none){.probe{outline:1px solid rgb(0,9,9)}}";
	auto probe_colour = [&](float p_bx, float p_by, Size2 p_size) {
		HtmlView *view = make_view(page(p_bx, p_by, extra).replace("<div id='t'></div>", "<div id='t'><div class='probe' id='p'></div></div>"), p_size);
		const String c = view->get_element_by_id("p")->get_computed_style("background-color");
		const String o = view->get_element_by_id("p")->get_computed_style("outline-style");
		memdelete(view);
		return c + "/" + o;
	};
	CHECK(probe_colour(340, 200, Size2(800, 600)) == "rgb(0, 0, 1)/none"); // its own place
	CHECK(probe_colour(340, 10, Size2(800, 600)) == "rgb(0, 0, 2)/solid"); // flip-block
	CHECK(probe_colour(300, 30, Size2(800, 90)) == "rgb(0, 0, 3)/solid"); // left
	CHECK(probe_colour(300, 30, Size2(800, 90)) != probe_colour(340, 10, Size2(800, 600)));
}

TEST_CASE("[HtmlUI][Anchor] a tail follows a position-area fallback and an author's @position-try") {
	const String extra = " @position-try --beside{position-area:right}"
						 " .probe{width:5px;height:5px;background:red} @container anchored(fallback: --beside){.probe{background:rgb(0,0,5)}}";
	HtmlView *view = make_view(page(340, 10, extra, "--beside").replace("<div id='t'></div>", "<div id='t'><div class='probe' id='p'></div></div>"));
	const Rect2 tip = rect_of(view, "t");
	CHECK(tip.position.x == 460); // beside the item
	CHECK(view->get_element_by_id("p")->get_computed_style("background-color") == "rgb(0, 0, 5)");
	const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
	CHECK(tail.position.x + tail.size.x == 460); // the right-hand rule: the tail is on its left edge, pointing at the item
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a popover tooltip's tail aims at the invoker, which is its implicit anchor") {
	HtmlView *view = make_view("<style>body{margin:0} button{position:absolute;left:200px;top:300px;width:80px;height:30px;padding:0;border:0;margin:0}"
							   " #t{margin:0;inset:auto;padding:0;border:0;width:100px;height:40px;position-area:top;position-try-fallbacks:flip-block;container-type:anchored}"
							   " #t::after{content:'';position:absolute;width:10px;height:10px;left:clamp(10px, anchor(center), calc(100% - 10px));top:100%}"
							   " @container anchored(-godot-side: bottom){#t::after{top:auto;bottom:100%}}</style><button id='b'></button><div id='t' popover=manual></div>");
	view->get_element_by_id("t")->show_popover(view->get_element_by_id("b"));
	view->update_now();
	const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
	CHECK(rect_of(view, "t") == Rect2(190, 260, 100, 40));
	CHECK(tail == Rect2(240, 300, 10, 10)); // x: the invoker's centre, y: the tooltip's bottom
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a tail changes sides when a scroll flips its tooltip") {
	HtmlView *view = make_view("<style>body{margin:0} #list{position:absolute;left:50px;top:0;width:300px;height:400px;overflow:auto} .row{height:60px;width:120px}"
							   " #r{anchor-name:--r}"
							   " #t{position:absolute;margin:0;padding:0;border:0;width:100px;height:40px;position-anchor:--r;position-area:top;position-try-fallbacks:flip-block;container-type:anchored}"
							   " #t::after{content:'';position:absolute;width:10px;height:10px;left:clamp(10px, anchor(center), calc(100% - 10px));top:100%}"
							   " @container anchored(-godot-side: bottom){#t::after{top:auto;bottom:100%}}</style>"
							   "<div id='list'><div class='row'></div><div class='row'></div><div class='row'></div><div class='row' id='r'></div><div class='row'></div><div class='row'></div><div class='row'></div><div class='row'></div><div class='row'></div><div class='row'></div><div class='row'></div><div class='row'></div></div><div id='t'></div>");
	// The row is at y = 180: the tooltip fits above it, tail on its bottom edge.
	CHECK(rect_of(view, "t").position.y == 140);
	CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER).position.y == 180);
	// Scrolled by 150, the row is at y = 30: no room above, so the tooltip goes below it and the tail to its top edge.
	view->get_element_by_id("list")->scroll_to(Vector2(0, 150));
	view->update_now();
	CHECK(rect_of(view, "t").position.y == 90);
	CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER).position.y == 80);
	// And back.
	view->get_element_by_id("list")->scroll_to(Vector2(0, 0));
	view->update_now();
	CHECK(rect_of(view, "t").position.y == 140);
	CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER).position.y == 180);
	memdelete(view);
}

} // namespace TestHtmlUIAnchorTail
