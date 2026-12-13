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

[[maybe_unused]] static float centre_x(const Rect2 &p_r) {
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

// ---- Corner placements and vertical writing modes (task 241) ----

// A tooltip beside the 120x30 button #b at (300, 200), placed by p_area (default `top left`: the corner placement), 100x40 with margins
// p_margin. Its tail is the 10px square of page(), on the edge the box is nearer to the anchor on, aimed at the anchor's centre.
static String corner_page(const String &p_area, const String &p_margin = "0", const String &p_extra = String(), const String &p_writing = String()) {
	String css = "body{margin:0} #b{position:absolute;left:300px;top:200px;width:120px;height:30px;anchor-name:--b}";
	css += " #t{position:absolute;inset:auto;margin:" + p_margin + ";padding:0;border:0;width:100px;height:40px;position-anchor:--b;";
	css += "position-area:" + p_area + ";container-type:anchored;" + p_writing + "}";
	css += " #t::after{content:'';position:absolute;width:10px;height:10px;left:clamp(10px, anchor(center), calc(100% - 10px));top:100%}";
	css += " @container anchored(-godot-side: bottom){#t::after{top:auto;bottom:100%}}";
	css += " @container anchored(-godot-side: left){#t::after{left:100%;top:clamp(10px, anchor(center), calc(100% - 10px))}}";
	css += " @container anchored(-godot-side: right){#t::after{left:auto;right:100%;top:clamp(10px, anchor(center), calc(100% - 10px))}}";
	return "<style>" + css + p_extra + "</style><div id='b'></div><div id='t'></div>";
}

TEST_CASE("[HtmlUI][Anchor] a tail at a corner placement sits on the edge the tooltip is nearer to the anchor on") {
	{
		// Top left, the same gap on both axes: the vertical edge wins, so the tail is on the bottom edge, as far along it as the clamp
		// allows (the anchor's centre, 360, is beyond the tooltip, which ends at 300).
		HtmlView *view = make_view(corner_page("top left"));
		CHECK(rect_of(view, "t") == Rect2(200, 160, 100, 40));
		CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER) == Rect2(290, 200, 10, 10));
		memdelete(view);
	}
	{
		// Top left with the horizontal gap smaller (0) than the vertical one (20): the right edge faces the anchor more closely, and the
		// tail goes there, at the bottom end of the edge (the anchor's centre, 215, is below the tooltip, which ends at 180).
		HtmlView *view = make_view(corner_page("top left", "0 0 20px 0"));
		CHECK(rect_of(view, "t") == Rect2(200, 140, 100, 40));
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 300);
		CHECK(tail.position.y == 140 + 30); // the clamp's far end: 100% - 10px of the tooltip's height
		memdelete(view);
	}
	{
		// Bottom right with the vertical gap smaller: the tail on the top edge, at the near end (the anchor's centre, 360, is left of the
		// tooltip, which starts at 420).
		HtmlView *view = make_view(corner_page("bottom right", "0 0 0 20px"));
		CHECK(rect_of(view, "t") == Rect2(440, 230, 100, 40));
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 440 + 10); // the clamp's near end
		CHECK(tail.position.y == 230 - 10); // above the top edge
		memdelete(view);
	}
	{
		// Bottom left, the horizontal gap smaller: the tail on the right edge, at the top end.
		HtmlView *view = make_view(corner_page("bottom left", "0 20px 0 0"));
		CHECK(rect_of(view, "t") == Rect2(180, 230, 100, 40)); // ends at 300 - 20
		// The horizontal gap is the margin (20), the vertical one 0: the box is nearer on the top edge, which faces the anchor.
		CHECK(pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER).position.y == 220);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Anchor] @container anchored(-godot-corner) names the diagonal a box is placed on") {
	const String extra = " .probe{width:5px;height:5px;background:red}"
						 " @container anchored(-godot-corner: top-left){.probe{background:rgb(0,0,1)}}"
						 " @container anchored(-godot-corner: top-right){.probe{background:rgb(0,0,2)}}"
						 " @container anchored(-godot-corner: bottom-left){.probe{background:rgb(0,0,3)}}"
						 " @container anchored(-godot-corner: bottom-right){.probe{background:rgb(0,0,4)}}"
						 " @container anchored(-godot-corner: none){.probe{background:rgb(0,0,5)}}";
	auto probe = [&](const String &p_area) {
		HtmlView *view = make_view(corner_page(p_area, "0", extra).replace("<div id='t'></div>", "<div id='t'><div class='probe' id='p'></div></div>"));
		const String c = view->get_element_by_id("p")->get_computed_style("background-color");
		memdelete(view);
		return c;
	};
	CHECK(probe("top left") == "rgb(0, 0, 1)");
	CHECK(probe("top right") == "rgb(0, 0, 2)");
	CHECK(probe("bottom left") == "rgb(0, 0, 3)");
	CHECK(probe("bottom right") == "rgb(0, 0, 4)");
	CHECK(probe("top") == "rgb(0, 0, 5)"); // beside the anchor on one side only
	CHECK(probe("left") == "rgb(0, 0, 5)");
	CHECK(probe("top span-all") == "rgb(0, 0, 5)");
	// A corner placement still answers -godot-side with its nearer edge, so a recipe that only knows the four sides has a tail.
	HtmlView *view = make_view(corner_page("top right", "0", " .probe{width:5px;height:5px;background:red} @container anchored(-godot-side: bottom){.probe{background:rgb(0,0,7)}}"
															 " @container anchored(-godot-side: top){.probe{background:rgb(0,0,6)}}")
					.replace("<div id='t'></div>", "<div id='t'><div class='probe' id='p'></div></div>"));
	CHECK(view->get_element_by_id("p")->get_computed_style("background-color") == "rgb(0, 0, 6)");
	memdelete(view);
}

// The logical sides: a tooltip beside the anchor on the physical side p_area names, in the writing mode and direction p_writing. The probe
// reads which of block-start, block-end, inline-start, inline-end the flow of the tooltip itself calls that side.
static String logical_side_of(const String &p_area, const String &p_writing) {
	const String extra = " .probe{width:5px;height:5px;background:red}"
						 " @container anchored(-godot-side: block-start){.probe{background:rgb(0,0,1)}}"
						 " @container anchored(-godot-side: block-end){.probe{background:rgb(0,0,2)}}"
						 " @container anchored(-godot-side: inline-start){.probe{background:rgb(0,0,3)}}"
						 " @container anchored(-godot-side: inline-end){.probe{background:rgb(0,0,4)}}";
	HtmlView *view = make_view(corner_page(p_area, "0", extra, p_writing).replace("<div id='t'></div>", "<div id='t'><div class='probe' id='p'></div></div>"));
	const String c = view->get_element_by_id("p")->get_computed_style("background-color");
	memdelete(view);
	if (c == "rgb(0, 0, 1)") {
		return "block-start";
	}
	if (c == "rgb(0, 0, 2)") {
		return "block-end";
	}
	if (c == "rgb(0, 0, 3)") {
		return "inline-start";
	}
	if (c == "rgb(0, 0, 4)") {
		return "inline-end";
	}
	return c;
}

TEST_CASE("[HtmlUI][Anchor] -godot-side answers block-start, block-end, inline-start and inline-end in the tooltip's own writing mode") {
	// Horizontal, left to right: the tooltip above the anchor is on its block-start side, left of it on its inline-start side.
	CHECK(logical_side_of("top", "") == "block-start");
	CHECK(logical_side_of("bottom", "") == "block-end");
	CHECK(logical_side_of("left", "") == "inline-start");
	CHECK(logical_side_of("right", "") == "inline-end");
	// Right to left: the inline axis runs the other way.
	CHECK(logical_side_of("left", "direction:rtl") == "inline-end");
	CHECK(logical_side_of("right", "direction:rtl") == "inline-start");
	CHECK(logical_side_of("top", "direction:rtl") == "block-start");
	// vertical-rl: blocks stack from the right, lines run down.
	CHECK(logical_side_of("right", "writing-mode:vertical-rl") == "block-start");
	CHECK(logical_side_of("left", "writing-mode:vertical-rl") == "block-end");
	CHECK(logical_side_of("top", "writing-mode:vertical-rl") == "inline-start");
	CHECK(logical_side_of("bottom", "writing-mode:vertical-rl") == "inline-end");
	// vertical-lr: blocks stack from the left.
	CHECK(logical_side_of("left", "writing-mode:vertical-lr") == "block-start");
	CHECK(logical_side_of("right", "writing-mode:vertical-lr") == "block-end");
	CHECK(logical_side_of("top", "writing-mode:vertical-lr") == "inline-start");
	// sideways-lr: lines run upwards, so the inline start is at the bottom.
	CHECK(logical_side_of("bottom", "writing-mode:sideways-lr") == "inline-start");
	CHECK(logical_side_of("top", "writing-mode:sideways-lr") == "inline-end");
	CHECK(logical_side_of("left", "writing-mode:sideways-lr") == "block-start");
	// vertical-rl right to left: the lines run up.
	CHECK(logical_side_of("bottom", "writing-mode:vertical-rl;direction:rtl") == "inline-start");
}

TEST_CASE("[HtmlUI][Anchor] a tail follows the placement of a tooltip in a vertical writing mode") {
	// A vertical tooltip (40 wide, 100 high) to the right of the anchor, the block-start side in vertical-rl: its tail is on the edge that
	// faces the anchor (the left one), aimed at the anchor's middle along it, written with logical properties only.
	const String recipe = " #t::after{content:'';position:absolute;width:10px;height:10px;inset-inline-start:clamp(10px, anchor(center), calc(100% - 10px));inset-block-start:100%}"
						  " @container anchored(-godot-side: block-end){#t::after{inset-block-start:auto;inset-block-end:100%}}"
						  " @container anchored(-godot-side: inline-start){#t::after{inset-inline-start:100%;inset-block-start:clamp(10px, anchor(center), calc(100% - 10px))}}"
						  " @container anchored(-godot-side: inline-end){#t::after{inset-inline-start:auto;inset-inline-end:100%;inset-block-start:clamp(10px, anchor(center), calc(100% - 10px))}}";
	const String base = "<style>body{margin:0} #b{position:absolute;left:300px;top:200px;width:120px;height:30px;anchor-name:--b}"
						" #t{position:absolute;inset:auto;margin:0;padding:0;border:0;width:40px;height:100px;writing-mode:vertical-rl;position-anchor:--b;"
						"position-area:right;position-try-fallbacks:flip-block;container-type:anchored}" +
			recipe + "</style><div id='b'></div><div id='t'></div>";
	{
		// Room on the right: the tooltip is right of the anchor (block-start in vertical-rl), the tail on its left edge, at the anchor's
		// middle (215) in the tooltip's coordinates, kept 10px from its ends.
		HtmlView *view = make_view(base);
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x == 420);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x + tail.size.x == 420); // right: 100%: it ends at the tooltip's left edge
		CHECK(tail.position.y == doctest::Approx(tip.position.y + CLAMP(215.0f - tip.position.y, 10.0f, 90.0f)));
		memdelete(view);
	}
	{
		// No room on the right (a 450px wide view): flip-inline flips the tooltip to the other side of the anchor (in a horizontal containing
		// block the inline axis is the horizontal one), and the tail to its right edge.
		HtmlView *view = make_view(String(base).replace("flip-block", "flip-inline"), Size2(450, 600));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x + tip.size.x == 300);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 300); // left: 100%
		CHECK(tail.position.y == doctest::Approx(tip.position.y + CLAMP(215.0f - tip.position.y, 10.0f, 90.0f)));
		memdelete(view);
	}
	{
		// The same in a vertical containing block (the page is vertical-rl): there the block axis is the horizontal one, so flip-block
		// is the flip that moves the tooltip across the anchor, and the tail follows it exactly as in the horizontal page.
		HtmlView *view = make_view(String(base).replace("<style>", "<style>html{writing-mode:vertical-rl}"), Size2(450, 600));
		const Rect2 tip = rect_of(view, "t");
		CHECK(tip.position.x + tip.size.x == 300);
		const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
		CHECK(tail.position.x == 300);
		CHECK(tail.position.y == doctest::Approx(tip.position.y + CLAMP(215.0f - tip.position.y, 10.0f, 90.0f)));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Anchor] a tail follows a corner placement of a tooltip in a vertical writing mode") {
	// A vertical-rl tooltip at the anchor's top right, the horizontal gap the smaller one: its left edge faces the anchor and holds the tail,
	// at the bottom end of the edge (the anchor's middle is below the tooltip).
	HtmlView *view = make_view(corner_page("top right", "0 0 20px 0", String(), "writing-mode:vertical-rl;width:40px;height:100px"));
	CHECK(rect_of(view, "t") == Rect2(420, 80, 40, 100));
	const Rect2 tail = pseudo_rect(view, "t", PSEUDO_ELEMENT_AFTER);
	CHECK(tail.position.x == 410); // right: 100%: it ends at the tooltip's left edge
	CHECK(tail.position.y == 170); // 80 + the clamp's far end (100% - 10px)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a positioned box inside a vertical anchored box is laid out again when a fallback moves it") {
	// A vertical-rl box tries its own placement, then a fallback, and the fallback is laid out again: the boxes it holds must follow.
	// With the second layout skipping them they stayed at a size of 0 at the corner of the box.
	const String page_html = "<style>body{margin:0} #b{position:absolute;left:320px;top:200px;width:60px;height:30px;anchor-name:--b}"
							 " #t{position:absolute;inset:auto;margin:0;padding:0;border:0;width:40px;height:100px;writing-mode:vertical-rl;position-anchor:--b;position-area:right;position-try-fallbacks:flip-inline}"
							 " #k{position:absolute;width:10px;height:10px;top:10px;left:100%}</style><div id='b'></div><div id='t'><div id='k'></div></div>";
	HtmlView *view = make_view(page_html, Size2(400, 600));
	CHECK(rect_of(view, "t") == Rect2(280, 165, 40, 100)); // flipped to the left of the anchor
	CHECK(rect_of(view, "k") == Rect2(320, 175, 10, 10));
	memdelete(view);
	view = make_view(page_html, Size2(800, 600));
	CHECK(rect_of(view, "t") == Rect2(380, 165, 40, 100)); // room on the right: not flipped
	CHECK(rect_of(view, "k") == Rect2(420, 175, 10, 10));
	memdelete(view);
}

} // namespace TestHtmlUIAnchorTail
